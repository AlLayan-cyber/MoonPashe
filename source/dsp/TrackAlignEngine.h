#pragma once

#include <atomic>
#include <cstdint>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include "FractionalDelayLine.h"
#include "PhaseRotator.h"
#include "FollowAligner.h"
#include "SignalDetector.h"
#include "../Status.h"

namespace moonphase
{
    // TRACK ALIGN engine.
    //  - signal detection on Main and Sidechain (A8)
    //  - correction (stage 4): fractional delay + polarity. Internal delay =
    //    lookahead + interpolator half length + shift, where shift < 0 moves the
    //    main signal earlier (A1). The host compensates lookahead + half length.
    //  - capture of ~5 s of Main/Sidechain for the analysis (A2). The capture
    //    buffers are allocated in prepare(); the audio thread only copies.
    class TrackAlignEngine
    {
    public:
        enum class CaptureState : int { Idle, Capturing, Ready };

        void prepare (double sampleRate, int numMainChannels, int lookaheadSamples, int fadeSamples, int captureSamples);
        void reset();

        // Audio thread, before process(): shift in samples (negative = earlier),
        // polarity and LF phase rotation (A4).
        void setCorrection (double shiftSamples, bool invert, double rotationDeg = 0.0, double rotationHz = 60.0, bool follow = false) noexcept;

        // Latency the engine adds at shift 0 (what the host must compensate).
        int getLatencySamples() const noexcept           { return lookahead + FractionalDelayLine::halfTaps + followExtra; }
        double getMinShiftSamples() const noexcept       { return -(double) lookahead; }
        double getMaxShiftSamples() const noexcept       { return maxPositive; }

        // sidechain == nullptr means the sidechain bus is not connected.
        void process (juce::AudioBuffer<float>& main, const juce::AudioBuffer<float>* sidechain) noexcept;

        SignalStatus getMainStatus() const noexcept      { return (SignalStatus) mainStatus.load (std::memory_order_relaxed); }
        SignalStatus getSidechainStatus() const noexcept { return (SignalStatus) scStatus.load (std::memory_order_relaxed); }
        int getLookaheadSamples() const noexcept         { return lookahead; }

        // ---- analysis capture (any thread -> audio thread handshake)
        void requestCapture() noexcept                   { captureRequested.store (true, std::memory_order_release); }
        CaptureState getCaptureState() const noexcept    { return (CaptureState) captureState.load (std::memory_order_acquire); }
        bool isCapturePaused() const noexcept            { return capturePaused.load (std::memory_order_relaxed); }
        bool isCaptureRequested() const noexcept         { return captureRequested.load (std::memory_order_acquire); }
        bool captureFailedNoSidechain() const noexcept   { return captureNoSidechain.load (std::memory_order_relaxed); }
        int getCapturedSamples() const noexcept          { return capturedShared.load (std::memory_order_relaxed); }
        int getCaptureLength() const noexcept            { return (int) captureMain.size(); }

        // Valid only while getCaptureState() == Ready (owned by the analysis thread).
        const float* getCapturedMain() const noexcept      { return captureMain.data(); }
        const float* getCapturedSidechain() const noexcept { return captureSc.data(); }
        void releaseCapture() noexcept                     { captureState.store ((int) CaptureState::Idle, std::memory_order_release); }

        // For tests: proves that a switched-off block does no work.
        std::uint64_t getProcessedSamples() const noexcept { return processedSamples.load (std::memory_order_relaxed); }

        // FOLLOW status (UI / tests)
        float getFollowLastDeg() const noexcept   { return follower.lastDeg.load (std::memory_order_relaxed); }
        float getFollowLastGainDb() const noexcept { return follower.lastGainDb.load (std::memory_order_relaxed); }
        int getFollowHits() const noexcept        { return follower.hits.load (std::memory_order_relaxed); }

    private:
        void capture (const juce::AudioBuffer<float>& main, const juce::AudioBuffer<float>* sidechain) noexcept;

        FractionalDelayLine delay;
        PhaseRotator rotator;
        FollowAligner follower;
        double rotation = 0.0, rotationCentre = 60.0;
        bool follow = false, followWasOn = false;
        int followExtra = 0;
        long long inPos = 0;
        std::vector<float> monoMain, monoSc;
        SignalDetector mainDetector, scDetector;
        int lookahead = 0;
        double maxPositive = 0.0, shift = 0.0;
        bool inverted = false;
        std::atomic<int> mainStatus { (int) SignalStatus::WaitingForAudio };
        std::atomic<int> scStatus   { (int) SignalStatus::SidechainNotConnected };
        std::atomic<std::uint64_t> processedSamples { 0 };

        std::vector<float> captureMain, captureSc;
        int capturePos = 0;
        std::atomic<int> captureState { (int) CaptureState::Idle };
        std::atomic<bool> captureRequested { false }, capturePaused { false }, captureNoSidechain { false };
        std::atomic<int> capturedShared { 0 };
    };
}
