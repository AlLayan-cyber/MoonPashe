#pragma once

#include <juce_core/juce_core.h>
#include "../Status.h"

namespace moonphase::i18n
{
    enum class Lang { En, Ru };

    // Order must match the table in Localisation.cpp.
    enum class Str
    {
        Subtitle,
        TrackAlignTitle, TrackAlignSub,
        StereoTitle, StereoSub,
        On, Off,
        Bypass, ListenOriginal, ListenCorrected,
        MainInput, SidechainInput, StereoInput, Latency,
        StageNote,

        HintTrackAlignOn, HintStereoOn, HintBypass, HintOriginal, HintLanguage,
        HintMainStatus, HintSidechainStatus, HintStereoStatus, HintLatency,

        Analyze, HintAnalyze,
        AB, HintAB,
        Analysis,
        ResultShift, HintShift, Earlier, Later,
        ResultPolarity, HintPolarity, PolarityNormal, PolarityInvert,
        ResultSumGain, HintSumGain,
        ResultStability, HintStability, Hits, Spread,
        ResultType, HintType, TypeSameSource, TypeDifferent,
        GraphTitle, GraphEmpty, HintGraph,
        Delay, HintDelay, PhaseInvert, HintInvert, Apply, HintApply, CurrentSetting, HintCurrentSetting,
        Rotation, HintRotation, RotationWord,
        HintStereoAnalyze, MeterCorrelation, HintCorrelation, MeterMono, HintMono, MeterWidth, HintWidth,
        MeterMS, HintMS, InterChannel, HintInterChannel, RightLater, LeftLater, MonoWord, CorrWord, HintBand,

        // ---- stage 6-8: stereo correction UI
        Amount, HintAmount, StereoWidth, HintStereoWidth, MsBalance, HintMsBalance, PhaseRotation, HintPhaseRotation,
        BandWord, AutoMark, ManualMark, BackToAuto, HintBackToAuto, ResetAll, HintResetAll, NothingChanged,
        ActNoSignal, ActUntouched, ActWide, ActParts, ActDelayFixed, ActPhase, ActWidth, ActNoSafe,
        LRUnit, LRDelay, HintLRDelay, LRFoundNotUsed,
        WindowSize, HintWindowSize, Motto, Cpu, HintCpu, ResultsTitle, HintBandView, PressAnalyzeStereo, Goniometer, HintGoniometer,
        HintMeters, Version, ActSmooth,
        FollowButton, HintFollow, FollowStatus, ActAiWide, AiAdvice,
        MonoButton, HintMonoButton, DeltaButton, HintDeltaButton, ProofTitle, HintProof, TimbreWord, AtAmount,

        Count
    };

    juce::String get (Str id, Lang lang);
    juce::String statusText (SignalStatus status, Lang lang);
    juce::String statusHint (SignalStatus status, Lang lang);
    juce::String analysisText (AnalysisStatus status, Lang lang);
    juce::String analysisHint (AnalysisStatus status, Lang lang);
    juce::String stereoStatusText (StereoAnalysisStatus status, Lang lang);
    juce::String stereoStatusHint (StereoAnalysisStatus status, Lang lang);
    juce::String bandClassText (int bandClass, Lang lang);
    juce::String bandClassHint (int bandClass, Lang lang);

    // Language of the operating system: Russian if the system is Russian, otherwise English.
    Lang systemDefault();
}
