#include "StereoCorrectEngine.h"
#include "../Config.h"

namespace moonphase
{
    // Not realtime: called from prepareToPlay only (allocates the capture buffers).
    void StereoCorrectEngine::prepare (double sampleRate, int numChannels, int captureSamples)
    {
        channels = numChannels;
        sr = sampleRate;
        detector.prepare (sampleRate, config::powerWindowMs, config::levelSmoothingMs, config::statusHoldMs,
                          config::silenceThresholdDb, config::lowSignalThresholdDb, config::hysteresisDb);

        corrector.prepare (sampleRate, config::switchFadeMs);
        monoDelay.prepare (1, latencySamples, juce::jmax (1, (int) std::lround (config::switchFadeMs * 0.001 * sampleRate)));
        monoDelay.setDelayImmediate (latencySamples);
        scopeL.assign (scopeSize, 0.0f);
        scopeR.assign (scopeSize, 0.0f);
        scopeDecimate = juce::jmax (1, (int) std::lround (sampleRate / 24000.0));
        scopeFifo.reset();

        captureL.assign ((size_t) juce::jmax (1, captureSamples), 0.0f);
        captureR.assign ((size_t) juce::jmax (1, captureSamples), 0.0f);
        captureState.store ((int) CaptureState::Idle);
        capturedShared.store (0);
        capturePos = 0;

        reset();
    }

    void StereoCorrectEngine::reset()
    {
        detector.reset();
        status.store ((int) (channels < 2 ? SignalStatus::NeedsStereo : SignalStatus::WaitingForAudio),
                      std::memory_order_relaxed);
        ll = rr = lr = 0.0;
        metersValid.store (false, std::memory_order_relaxed);
        corrector.reset();
        monoDelay.reset();
        for (auto& m : levelMs) m = 0.0;
        for (auto& l : levelDb) l.store ((float) config::stereoMeterLevelFloorDb, std::memory_order_relaxed);

        if (getCaptureState() == CaptureState::Capturing)
            captureState.store ((int) CaptureState::Idle, std::memory_order_release);
        capturePaused.store (false, std::memory_order_relaxed);
    }

    void StereoCorrectEngine::process (juce::AudioBuffer<float>& io) noexcept
    {
        const int n = io.getNumSamples();

        if (io.getNumChannels() < 2)
        {
            monoDelay.process (io, 1, n);
            status.store ((int) SignalStatus::NeedsStereo, std::memory_order_relaxed);
            metersValid.store (false, std::memory_order_relaxed);
            processedSamples.fetch_add ((std::uint64_t) n, std::memory_order_relaxed);
            return;
        }

        detector.process (io.getArrayOfReadPointers(), 2, n);
        const auto level = detector.getLevel();
        switch (level)
        {
            case SignalDetector::Level::Silent: status.store ((int) SignalStatus::WaitingForAudio, std::memory_order_relaxed); break;
            case SignalDetector::Level::Low:    status.store ((int) SignalStatus::SignalTooLow, std::memory_order_relaxed); break;
            case SignalDetector::Level::Ok:     status.store ((int) SignalStatus::SignalOk, std::memory_order_relaxed); break;
        }

        // ---- capture for the analysis
        if (captureRequested.load (std::memory_order_acquire) && getCaptureState() != CaptureState::Ready)
        {
            capturePos = 0;
            capturedShared.store (0, std::memory_order_relaxed);
            captureState.store ((int) CaptureState::Capturing, std::memory_order_release);
            captureRequested.store (false, std::memory_order_release);
        }

        if (getCaptureState() == CaptureState::Capturing)
        {
            const bool silent = level == SignalDetector::Level::Silent;
            capturePaused.store (silent, std::memory_order_relaxed);
            if (! silent)
            {
                const int total = (int) captureL.size();
                const int count = juce::jmin (n, total - capturePos);
                std::copy (io.getReadPointer (0), io.getReadPointer (0) + count, captureL.data() + capturePos);
                std::copy (io.getReadPointer (1), io.getReadPointer (1) + count, captureR.data() + capturePos);
                capturePos += count;
                capturedShared.store (capturePos, std::memory_order_relaxed);
                if (capturePos >= total)
                    captureState.store ((int) CaptureState::Ready, std::memory_order_release);
            }
        }

        // ---- correction
        float* wl = io.getWritePointer (0);
        float* wr = io.getWritePointer (1);
        corrector.process (wl, wr, n);
        const float* l = wl;
        const float* r = wr;

        // ---- live meters: exponentially averaged L^2, R^2, L*R
        double bl = 0.0, br = 0.0, blr = 0.0;
        for (int i = 0; i < n; ++i)
        {
            bl += (double) l[i] * l[i];
            br += (double) r[i] * r[i];
            blr += (double) l[i] * r[i];
        }
        const double a = 1.0 - std::exp (-(double) n / (config::meterTimeMs * 0.001 * sr));
        ll += a * (bl / juce::jmax (1, n) - ll);
        rr += a * (br / juce::jmax (1, n) - rr);
        lr += a * (blr / juce::jmax (1, n) - lr);

        const bool valid = level != SignalDetector::Level::Silent && ll > 1.0e-12 && rr > 1.0e-12;
        metersValid.store (valid, std::memory_order_relaxed);
        if (valid)
        {
            const double e = ll + rr;
            const double share = juce::jlimit (0.0, 1.0, (e + 2.0 * lr) / (2.0 * e));
            correlation.store ((float) (lr / std::sqrt (ll * rr)), std::memory_order_relaxed);
            monoShare.store ((float) share, std::memory_order_relaxed);
            msBalanceDb.store ((float) (10.0 * std::log10 (juce::jmax (share, 1.0e-9) / juce::jmax (1.0 - share, 1.0e-9))),
                               std::memory_order_relaxed);
        }

        // ---- L / M / R output levels
        {
            double sl = 0.0, sm = 0.0, sr2 = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double m = 0.5 * ((double) l[i] + r[i]);
                sl += (double) l[i] * l[i]; sm += m * m; sr2 += (double) r[i] * r[i];
            }
            const double sums[3] = { sl, sm, sr2 };
            for (int c = 0; c < 3; ++c)
            {
                levelMs[c] += a * (sums[c] / juce::jmax (1, n) - levelMs[c]);
                levelDb[(size_t) c].store ((float) juce::jmax (config::stereoMeterLevelFloorDb, 10.0 * std::log10 (levelMs[c] + 1.0e-30)),
                                           std::memory_order_relaxed);
            }
        }

        // ---- goniometer samples (dropped while nobody reads them)
        for (int i = 0; i < n; ++i)
        {
            if (++scopeCounter < scopeDecimate)
                continue;
            scopeCounter = 0;
            if (scopeFifo.getFreeSpace() < 1)
                break;
            const auto w = scopeFifo.write (1);
            const int idx = w.blockSize1 > 0 ? w.startIndex1 : w.startIndex2;
            scopeL[(size_t) idx] = l[i];
            scopeR[(size_t) idx] = r[i];
        }

        processedSamples.fetch_add ((std::uint64_t) n, std::memory_order_relaxed);
    }

    int StereoCorrectEngine::readScope (float* l, float* r, int maxPairs) noexcept
    {
        // keep only the newest maxPairs
        const int ready = scopeFifo.getNumReady();
        if (ready > maxPairs)
            scopeFifo.finishedRead (ready - maxPairs);
        const auto rd = scopeFifo.read (juce::jmin (maxPairs, scopeFifo.getNumReady()));
        int k = 0;
        for (int i = 0; i < rd.blockSize1; ++i, ++k) { l[k] = scopeL[(size_t) (rd.startIndex1 + i)]; r[k] = scopeR[(size_t) (rd.startIndex1 + i)]; }
        for (int i = 0; i < rd.blockSize2; ++i, ++k) { l[k] = scopeL[(size_t) (rd.startIndex2 + i)]; r[k] = scopeR[(size_t) (rd.startIndex2 + i)]; }
        return k;
    }
}
