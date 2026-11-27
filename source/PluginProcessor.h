#pragma once

#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/DelayLine.h"
#include "dsp/TrackAlignEngine.h"
#include "dsp/StereoCorrectEngine.h"
#include "analysis/TrackAlignAnalyzer.h"
#include "analysis/StereoAnalyzer.h"
#include "analysis/StereoOptimizer.h"
#include "Status.h"

class MoonPhaseAudioProcessor : public juce::AudioProcessor,
                                private juce::Timer
{
public:
    MoonPhaseAudioProcessor();
    ~MoonPhaseAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MOON PHASE"; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override;

    // ---- used by the editor (message thread) and tests
    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }

    moonphase::SignalStatus getTrackAlignMainStatus() const noexcept;
    moonphase::SignalStatus getTrackAlignSidechainStatus() const noexcept;
    moonphase::SignalStatus getStereoStatus() const noexcept;

    bool isAudioFlowing() const noexcept;
    // Latency reported while TRACK ALIGN is on (lookahead + interpolator).
    int getTrackAlignLatencySamples() const noexcept { return latencySamplesShared.load(); }
    double getCurrentSampleRate() const noexcept { return sampleRateShared.load(); }

    // Reports the latency that matches the current TRACK ALIGN state to the
    // host. Called from a message-thread timer; public for tests.
    void syncLatencyWithHost();

    const moonphase::TrackAlignEngine& getTrackAlignEngine() const noexcept { return trackAlign; }
    const moonphase::StereoCorrectEngine& getStereoEngine() const noexcept { return stereoCorrect; }

    // Editor size persisted in the project state.
    juce::Point<int> getSavedEditorSize() const;
    bool hasSavedEditorSize() const { return apvts.state.hasProperty ("uiWidth"); }

    // Processing time / audio time of this instance (smoothed), 0..1+.
    float getCpuLoad() const noexcept { return cpuLoad.load (std::memory_order_relaxed); }
    void setSavedEditorSize (int width, int height);

    // ---- TRACK ALIGN analysis (message thread)
    struct AnalysisView
    {
        moonphase::AnalysisStatus status = moonphase::AnalysisStatus::Idle;
        double capturedSeconds = 0.0, totalSeconds = 0.0;
        bool hasResult = false;
        moonphase::TrackAlignResult result;   // last finished analysis
        juce::uint32 resultSequence = 0;
    };

    void requestTrackAlignAnalysis();

    // Copies the recommended delay/polarity into the parameters (only for a RESULT).
    bool applyTrackAlignResult();
    double getTrackAlignDelayMs() const noexcept;
    bool getTrackAlignInvert() const noexcept;
    double getTrackAlignRotationDeg() const noexcept;
    double getTrackAlignRotationHz() const noexcept;
    AnalysisView getTrackAlignAnalysis() const;

    // Runs a finished capture through the analyzer. Called by the analysis
    // thread; public so tests can run it synchronously. Returns true if it ran.
    bool runPendingAnalysis();

    // ---- STEREO CORRECT analysis and live meters (message thread)
    struct StereoView
    {
        moonphase::StereoAnalysisStatus status = moonphase::StereoAnalysisStatus::Idle;
        double capturedSeconds = 0.0, totalSeconds = 0.0;
        bool hasResult = false;
        moonphase::StereoAnalysisResult result;

        bool metersValid = false;
        float correlation = 0.0f, monoShare = 0.0f, widthPercent = 0.0f, msBalanceDb = 0.0f;

        bool hasSolution = false;
        moonphase::StereoSolution solution;      // last optimizer decision (full strength)
    };

    void requestStereoAnalysis();
    StereoView getStereoAnalysis() const;

    // ---- STEREO CORRECT: AUTO / MANUAL per unit (6 bands + the L/R delay), message thread.
    // AUTO units follow the optimizer; MANUAL units belong to the user and are never
    // overwritten by a new analysis.
    static constexpr int stereoDelayUnit = moonphase::numStereoBands;
    static constexpr int numStereoUnits = moonphase::numStereoBands + 1;
    bool isStereoManual (int unit) const noexcept { return stereoManual[(size_t) unit].load(); }
    void setStereoManual (int unit, bool manual);
    void resetStereoUnitToAuto (int unit);
    void resetAllStereoToAuto();
    // Applies a freshly computed solution to the parameters of the AUTO units.
    // Normally called by the timer; public for tests. Returns true if it applied one.
    bool applyPendingStereoSolution();

    // Settings the audio thread uses right now (parameters x AMOUNT).
    moonphase::StereoSettings getEffectiveStereoSettings() const noexcept;
    int getStereoLatencySamples() const noexcept { return moonphase::StereoCorrectEngine::latencySamples; }
    moonphase::StereoCorrectEngine& getStereoEngineForUi() noexcept { return stereoCorrect; }
    float getStereoLevelDb (int which) const noexcept { return stereoCorrect.getLevelDb (which); }

    // ---- A/B comparison of settings (message thread)
    void toggleAB();
    bool isSlotB() const;

private:
    class AnalysisThread;

    void timerCallback() override { syncLatencyWithHost(); applyPendingStereoSolution(); }
    void setParamPlain (const juce::String& id, float value);
    void writeAutoToParams (int unit, const moonphase::StereoSolution& sol);
    void saveStereoExtras();
    void loadStereoExtras();
    juce::ValueTree getABTree();
    juce::ValueTree captureABSettings() const;
    void applyABSettings (const juce::ValueTree& slot);
    void processInternal (juce::AudioBuffer<float>& buffer, bool hostBypassed);
    void processChunk (juce::AudioBuffer<float>& chunk, bool hostBypassed);
    double currentShiftSamples (double sampleRate) const noexcept;
    bool isSidechainConnected() const;

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float>* taOnParam = nullptr;
    std::atomic<float>* scOnParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;
    std::atomic<float>* originalParam = nullptr;
    std::atomic<float>* taDelayParam = nullptr;
    std::atomic<float>* taInvertParam = nullptr;
    std::atomic<float>* taRotationParam = nullptr;
    std::atomic<float>* taRotationHzParam = nullptr;
    std::atomic<float>* taFollowParam = nullptr;
    std::atomic<float>* deltaParam = nullptr;
    std::atomic<float>* monoParam = nullptr;
    std::atomic<float>* scAmountParam = nullptr;
    std::atomic<float>* scDelayParam = nullptr;
    std::array<std::atomic<float>*, moonphase::numStereoBands> scRotParam {}, scWidthParam {}, scBalParam {};

    moonphase::TrackAlignEngine trackAlign;
    moonphase::StereoCorrectEngine stereoCorrect;
    moonphase::DelayLine dryDelay, scDelay, taDelay;

    // Crossfade that keeps the level: linear for identical signals, constant power for
    // unrelated ones, in between by their measured correlation (no dips, no bumps).
    struct Crossfader
    {
        juce::SmoothedValue<float> gain;
        double rho = 1.0;
        void mix (juce::AudioBuffer<float>& dst, const juce::AudioBuffer<float>& wet, int numChannels, int start, int num) noexcept;
    };
    Crossfader taFade, scFade, originalFade;
    juce::SmoothedValue<float> deltaGain, monoGain;

    juce::AudioBuffer<float> dryBuffer, wetBuffer;

    bool taActive = false, scActive = false, prepared = false;
    int maxBlockSize = 0, lookaheadSamples = 0, numMainChannels = 0, taWarmup = 0, taLatency = 0, scWarmup = 0;

    std::atomic<int> latencySamplesShared { 0 };
    std::atomic<double> sampleRateShared { 0.0 };
    std::atomic<bool> preparedShared { false };
    std::atomic<juce::uint32> lastProcessMs { 0 };
    std::atomic<float> cpuLoad { 0.0f };
    double cpuSmoothed = 0.0;

    // Analysis: the capture buffers live in the engine; analysisLock keeps
    // prepareToPlay from reallocating them while the analyzer reads them.
    juce::CriticalSection analysisLock, resultLock;
    moonphase::TrackAlignResult latestResult;
    bool hasResult = false;
    moonphase::StereoAnalysisResult latestStereo;
    bool hasStereoResult = false;
    moonphase::StereoSolution latestSolution;
    bool hasSolution = false;

    // smooth correction table for the audio thread (AMOUNT picks the entry)
    void setActiveSmooth (const moonphase::StereoSolution& sol);
    mutable juce::SpinLock smoothLock;
    std::array<moonphase::SmoothCorrection, 11> activeSmooth {};
    mutable moonphase::SmoothCorrection lastSmooth;
    std::atomic<bool> solutionPending { false };
    std::array<std::atomic<bool>, numStereoUnits> stereoManual {};
    juce::uint32 resultSequence = 0;
    std::atomic<bool> analysisPending { false };
    std::unique_ptr<AnalysisThread> analysisThread;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MoonPhaseAudioProcessor)
};
