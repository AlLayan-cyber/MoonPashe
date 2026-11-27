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
        followExtra = (int) std::lround (config::followLookaheadMs * 0.001 * sampleRate);
        maxPositive = std::round (config::maxPositiveDelayMs * 0.001 * sampleRate);
        follower.prepare (sampleRate, getLatencySamples() + (int) maxPositive + (int) std::lround (0.25 * sampleRate));
        monoMain.assign (8192, 0.0f);
        monoSc.assign (8192, 0.0f);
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

    void TrackAlignEngine::setCorrection (double shiftSamples, bool invert, double rotationDeg, double rotationHz, bool followOn) noexcept
    {
        shift = juce::jlimit (getMinShiftSamples(), getMaxShiftSamples(), shiftSamples);
        inverted = invert;
        rotation = std::abs (rotationDeg) < 1.0e-3 ? 0.0 : rotationDeg;   // parameter snapping residue = 0
        rotationCentre = rotationHz;
        follow = followOn;
    }

    void TrackAlignEngine::reset()
    {
        // After a restart the line is empty: start directly at the wanted setting.
        delay.setImmediate (getLatencySamples() + shift, inverted ? -1.0f : 1.0f);
        delay.reset();
        rotator.setTarget (rotation, rotationCentre);
        rotator.reset();
        follower.reset();
        followWasOn = false;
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
        // FOLLOW: feed the per-hit analysis with the input (before any delay)
        if (follow)
        {
            if (! followWasOn) { follower.reset(); followWasOn = true; }
            const bool haveSc = sidechain != nullptr && sidechain->getNumChannels() > 0;
            for (int pos = 0; pos < n; pos += (int) monoMain.size())
            {
                const int len = juce::jmin ((int) monoMain.size(), n - pos);
                for (int i = 0; i < len; ++i)
                {
                    float m = 0.0f, s = 0.0f;
                    for (int c = 0; c < numCh; ++c) m += main.getSample (c, pos + i);
                    if (haveSc)
                        for (int c = 0; c < sidechain->getNumChannels(); ++c) s += sidechain->getSample (c, pos + i);
                    follower.push (inPos + pos + i, m / (float) juce::jmax (1, numCh),
                                   haveSc ? s / (float) sidechain->getNumChannels() : 0.0f);
                }
            }
            follower.decide (inPos + n, shift, inverted, rotation, rotationCentre);
        }
        else if (followWasOn)
        {
            followWasOn = false;
            follower.reset();
        }

        // Correction: at shift 0 the delay equals the compensated latency -> net timing unchanged.
        delay.setTarget (getLatencySamples() + shift, inverted ? -1.0f : 1.0f);
        delay.process (main, numCh, n);

        if (! follow)
        {
            rotator.setTarget (rotation, rotationCentre);
            rotator.process (main, numCh, n);
        }
        else
        {
            // per-hit rotations start exactly at their (output) time; the output sample i
            // belongs to kick time inPos + i - latency
            const long long latency = getLatencySamples();
            int i0 = 0;
            while (i0 < n)
            {
                const long long due = follower.nextEventTime() + latency - inPos;
                const int i1 = due > i0 && due < n ? (int) due : (due <= i0 ? i0 : n);
                if (i1 > i0)
                {
                    juce::AudioBuffer<float> part (main.getArrayOfWritePointers(), numCh, i0, i1 - i0);
                    rotator.process (part, numCh, i1 - i0);
                }
                i0 = i1;
                double deg = 0.0;
                if (i0 < n && follower.eventDue (inPos + i0 - latency, deg))
                    rotator.setTarget (deg, rotationCentre, follower.glideSamples());
                else if (i0 < n && due > n)
                    break;
            }
            if (i0 < n)
            {
                juce::AudioBuffer<float> part (main.getArrayOfWritePointers(), numCh, i0, n - i0);
                rotator.process (part, numCh, n - i0);
            }
        }
        inPos += n;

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
