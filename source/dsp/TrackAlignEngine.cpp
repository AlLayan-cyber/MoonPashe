#include "TrackAlignEngine.h"
#include "../Config.h"

namespace moonphase
{
    namespace
    {
        void prepareDetector (SignalDetector& d, double sr)
        {
            d.prepare (sr, config::powerWindowMs, config::levelSmoothingMs, config::statusHoldMs,
                       config::silenceThresholdDb, config::lowSignalThresholdDb, config::hysteresisDb);
        }

        // Mono sum of all channels of `b` into dst (n samples from offset 0).
        void mixToMono (const juce::AudioBuffer<float>& b, float* dst, int n) noexcept
        {
            const int numCh = b.getNumChannels();
            if (numCh == 0)
            {
                std::fill (dst, dst + n, 0.0f);
                return;
            }

            const float g = 1.0f / (float) numCh;
            for (int i = 0; i < n; ++i)
            {
                float s = 0.0f;
                for (int c = 0; c < numCh; ++c)
                    s += b.getSample (c, i);
                dst[i] = s * g;
            }
        }
    }

    // Not realtime: called from prepareToPlay only (allocates the capture buffers).
    void TrackAlignEngine::prepare (double sampleRate, int numMainChannels, int lookaheadSamples, int fadeSamples, int captureSamples)
    {
        lookahead = juce::jmax (0, lookaheadSamples);
        maxPositive = std::round (config::maxPositiveDelayMs * 0.001 * sampleRate);
        delay.prepare (numMainChannels, getLatencySamples() + (int) maxPositive, fadeSamples);
        rotator.setTarget (rotation, rotationCentre);
        rotator.prepare (sampleRate, fadeSamples);
        delay.setImmediate (getLatencySamples() + shift, inverted ? -1.0f : 1.0f);
        prepareDetector (mainDetector, sampleRate);
        prepareDetector (scDetector, sampleRate);

        captureMain.assign ((size_t) juce::jmax (1, captureSamples), 0.0f);
        captureSc.assign ((size_t) juce::jmax (1, captureSamples), 0.0f);
        captureState.store ((int) CaptureState::Idle);
        capturedShared.store (0);
        capturePos = 0;

        reset();
    }

    void TrackAlignEngine::setCorrection (double shiftSamples, bool invert, double rotationDeg, double rotationHz) noexcept
    {
        shift = juce::jlimit (getMinShiftSamples(), getMaxShiftSamples(), shiftSamples);
        inverted = invert;
        rotation = rotationDeg;
        rotationCentre = rotationHz;
    }

    void TrackAlignEngine::reset()
    {
        // After a restart the line is empty: start directly at the wanted setting.
        delay.setImmediate (getLatencySamples() + shift, inverted ? -1.0f : 1.0f);
        delay.reset();
        rotator.setTarget (rotation, rotationCentre);
        rotator.reset();
        mainDetector.reset();
        scDetector.reset();
        mainStatus.store ((int) SignalStatus::WaitingForAudio, std::memory_order_relaxed);
        scStatus.store ((int) SignalStatus::SidechainNotConnected, std::memory_order_relaxed);

        // A running capture is abandoned; a finished one belongs to the analysis thread.
        if (getCaptureState() == CaptureState::Capturing)
            captureState.store ((int) CaptureState::Idle, std::memory_order_release);
        capturePaused.store (false, std::memory_order_relaxed);
    }

    void TrackAlignEngine::process (juce::AudioBuffer<float>& main, const juce::AudioBuffer<float>* sidechain) noexcept
    {
        const int n = main.getNumSamples();
        const int numCh = main.getNumChannels();

        mainDetector.process (main.getArrayOfReadPointers(), numCh, n);
        switch (mainDetector.getLevel())
        {
            case SignalDetector::Level::Silent: mainStatus.store ((int) SignalStatus::WaitingForAudio, std::memory_order_relaxed); break;
            case SignalDetector::Level::Low:    mainStatus.store ((int) SignalStatus::SignalTooLow, std::memory_order_relaxed); break;
            case SignalDetector::Level::Ok:     mainStatus.store ((int) SignalStatus::SignalOk, std::memory_order_relaxed); break;
        }

        if (sidechain == nullptr || sidechain->getNumChannels() == 0)
        {
            scDetector.reset();
            scStatus.store ((int) SignalStatus::SidechainNotConnected, std::memory_order_relaxed);
        }
        else
        {
            scDetector.process (sidechain->getArrayOfReadPointers(), sidechain->getNumChannels(), n);
            switch (scDetector.getLevel())
            {
                case SignalDetector::Level::Silent: scStatus.store ((int) SignalStatus::SidechainSilent, std::memory_order_relaxed); break;
                case SignalDetector::Level::Low:    scStatus.store ((int) SignalStatus::SignalTooLow, std::memory_order_relaxed); break;
                case SignalDetector::Level::Ok:     scStatus.store ((int) SignalStatus::SignalOk, std::memory_order_relaxed); break;
            }
        }

        // Capture uses the input before any delay: both inputs are on the host timeline.
        capture (main, sidechain);

        // Correction: at shift 0 the delay equals the compensated latency -> net timing unchanged.
        delay.setTarget (getLatencySamples() + shift, inverted ? -1.0f : 1.0f);
        delay.process (main, numCh, n);
        rotator.setTarget (rotation, rotationCentre);
        rotator.process (main, numCh, n);

        processedSamples.fetch_add ((std::uint64_t) n, std::memory_order_relaxed);
    }

    void TrackAlignEngine::capture (const juce::AudioBuffer<float>& main, const juce::AudioBuffer<float>* sidechain) noexcept
    {
        // A request is taken only when no finished capture is waiting for the analyzer.
        // The state changes before the flag clears, so observers never see a gap.
        if (captureRequested.load (std::memory_order_acquire) && getCaptureState() != CaptureState::Ready)
        {
            capturePos = 0;
            capturedShared.store (0, std::memory_order_relaxed);
            captureNoSidechain.store (false, std::memory_order_relaxed);
            captureState.store ((int) CaptureState::Capturing, std::memory_order_release);
            captureRequested.store (false, std::memory_order_release);
        }

        if (getCaptureState() != CaptureState::Capturing)
            return;

        if (sidechain == nullptr || sidechain->getNumChannels() == 0)
        {
            captureNoSidechain.store (true, std::memory_order_relaxed);
            captureState.store ((int) CaptureState::Idle, std::memory_order_release);
            return;
        }

        // A8: the analysis clock only runs while there is audio.
        const bool silent = mainDetector.getLevel() == SignalDetector::Level::Silent
                         && scDetector.getLevel() == SignalDetector::Level::Silent;
        capturePaused.store (silent, std::memory_order_relaxed);
        if (silent)
            return;

        const int total = (int) captureMain.size();
        const int count = juce::jmin (main.getNumSamples(), total - capturePos);
        mixToMono (main, captureMain.data() + capturePos, count);
        mixToMono (*sidechain, captureSc.data() + capturePos, count);
        capturePos += count;
        capturedShared.store (capturePos, std::memory_order_relaxed);

        if (capturePos >= total)
            captureState.store ((int) CaptureState::Ready, std::memory_order_release);
    }
}
