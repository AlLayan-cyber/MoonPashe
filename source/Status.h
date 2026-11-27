#pragma once

namespace moonphase
{
    // A8: signal state of an input as shown to the user. No numbers are shown
    // in the UI unless the related input is in the SignalOk state.
    enum class SignalStatus : int
    {
        BlockOff = 0,
        WaitingForAudio,
        SignalTooLow,
        SidechainNotConnected,
        SidechainSilent,
        NeedsStereo,
        SignalOk
    };

    // A8 / A2: state of the TRACK ALIGN analysis.
    enum class AnalysisStatus : int
    {
        BlockOff = 0,
        Idle,                   // press ANALYZE
        WaitingForAudio,        // capture paused: no audio
        Capturing,              // collecting the 5 s of material
        Calculating,            // analysis running off the audio thread
        Result,                 // safe improvement found
        AlreadyAligned,         // the current alignment is already the best
        NoStableSolution,       // estimates disagree between kick hits
        NoSafeImprovement,      // nothing improves enough without risk
        NoKickTransients,       // no kick hits found in the sidechain
        SidechainNotConnected,
        SidechainSilent,
        MainTooLow
    };

    // State of the STEREO CORRECT analysis.
    enum class StereoAnalysisStatus : int
    {
        BlockOff = 0,
        Idle,
        WaitingForAudio,
        Capturing,
        Calculating,
        ProblemsFound,
        NoProblems,
        NeedsStereo,
        SignalTooLow,
        Corrected,           // the optimizer applied a correction
        NoSafeImprovement    // problems found, but no correction passed the limits
    };
}
