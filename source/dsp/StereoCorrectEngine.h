#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include "SignalDetector.h"
#include "StereoCorrector.h"
#include "DelayLine.h"
#include "../Status.h"

namespace moonphase
{
    // STEREO CORRECT engine.
    //  - input detection (A8) and live stereo meters (real measurements):
    //    correlation, mono compatibility, width, M/S balance
    //  - capture of ~5 s of L/R (the input, before correction) for the 6-band analysis
    //  - correction: StereoCorrector (constant latency StereoCorrector::latencySamples)
    //  - meters, L/M/R levels and the goniometer show the corrected output
    class StereoCorrectEngine
    {
    public:
        enum class CaptureState : int { Idle, Capturing, Ready };

        void prepare (double sampleRate, int numChannels, int captureSamples);
        void reset();
        void process (juce::AudioBuffer<float>& io) noexcept;
        void setSettings (const StereoSettings& s) noexcept { corrector.setSettings (s); }
        static constexpr int latencySamples = StereoCorrector::latencySamples;

        // ---- output levels (dBFS RMS) and goniometer samples (message thread)
        float getLevelDb (int which) const noexcept { return levelDb[(size_t) which].load (std::memory_order_relaxed); } // 0 L, 1 M, 2 R
        // Copies up to maxPairs of the most recent (L, R) output pairs; returns how many.
        int readScope (float* l, float* r, int maxPairs) noexcept;

        SignalStatus getStatus() const noexcept { return (SignalStatus) status.load (std::memory_order_relaxed); }
        std::uint64_t getProcessedSamples() const noexcept { return processedSamples.load (std::memory_order_relaxed); }

        // ---- live meters (valid while getMetersValid())
        bool getMetersValid() const noexcept      { return metersValid.load (std::memory_order_relaxed); }
        float getCorrelation() const noexcept     { return correlation.load (std::memory_order_relaxed); }
        float getMonoShare() const noexcept       { return monoShare.load (std::memory_order_relaxed); }
        float getWidthPercent() const noexcept    { return 200.0f * (1.0f - getMonoShare()); }
        float getMsBalanceDb() const noexcept     { return msBalanceDb.load (std::memory_order_relaxed); }

        // ---- analysis capture
        void requestCapture() noexcept                 { captureRequested.store (true, std::memory_order_release); }
        bool isCaptureRequested() const noexcept       { return captureRequested.load (std::memory_order_acquire); }
        CaptureState getCaptureState() const noexcept  { return (CaptureState) captureState.load (std::memory_order_acquire); }
        bool isCapturePaused() const noexcept          { return capturePaused.load (std::memory_order_relaxed); }
        int getCapturedSamples() const noexcept        { return capturedShared.load (std::memory_order_relaxed); }
        int getCaptureLength() const noexcept          { return (int) captureL.size(); }
        const float* getCapturedLeft() const noexcept  { return captureL.data(); }
        const float* getCapturedRight() const noexcept { return captureR.data(); }
        void releaseCapture() noexcept                 { captureState.store ((int) CaptureState::Idle, std::memory_order_release); }

    private:
        SignalDetector detector;
        int channels = 0;
        double sr = 48000.0;
        std::atomic<int> status { (int) SignalStatus::WaitingForAudio };
        std::atomic<std::uint64_t> processedSamples { 0 };

        double ll = 0.0, rr = 0.0, lr = 0.0;
        std::atomic<bool> metersValid { false };
        std::atomic<float> correlation { 0.0f }, monoShare { 0.0f }, msBalanceDb { 0.0f };

        StereoCorrector corrector;
        DelayLine monoDelay;
        std::array<std::atomic<float>, 3> levelDb {};
        double levelMs[3] {};

        static constexpr int scopeSize = 4096;
        juce::AbstractFifo scopeFifo { scopeSize };
        std::vector<float> scopeL, scopeR;
        int scopeDecimate = 1, scopeCounter = 0;

        std::vector<float> captureL, captureR;
        int capturePos = 0;
        std::atomic<int> captureState { (int) CaptureState::Idle };
        std::atomic<bool> captureRequested { false }, capturePaused { false };
        std::atomic<int> capturedShared { 0 };
    };
}
