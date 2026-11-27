#pragma once

#include <array>
#include "StereoAnalyzer.h"
#include "PhaseFit.h"
#include "../dsp/StereoCorrector.h"

namespace moonphase
{
    // What the optimizer did with a band (shown to the user in plain words).
    enum class BandAction : int
    {
        NoSignal = 0,
        Fine,                // nothing to fix
        KeptWide,            // intentionally wide: never "fixed"
        PartsOnly,           // problem only in some time segments: not changed automatically
        DelayFixed,          // fixed by the inter-channel delay correction
        Rotated,             // phase rotation
        NoSafeImprovement,   // a problem, but no candidate passed the limits
        Manual,              // the user owns this band
        SmoothAligned,       // brought into phase by the smooth (all-pass) correction
        AiKeptWide           // DSP saw a problem, the AI advisor judged it intentionally wide: left alone
    };

    enum class StereoSolutionStatus : int
    {
        None = 0,
        NotValid,            // analysis had too little signal
        NothingToFix,
        Applied,
        NoSafeImprovement
    };

    struct StereoSolution
    {
        StereoSolutionStatus status = StereoSolutionStatus::None;
        StereoSettings settings;                       // full strength (AMOUNT 100 %)
        bool delayUsed = false;
        bool smoothUsed = false;                       // the smooth all-pass correction was chosen
        std::array<SmoothCorrection, 11> smoothTable {};   // smooth correction for AMOUNT 0, 10 .. 100 %
        double monoOverallBefore = 0.0, monoOverallAfter = 0.0;     // mono share of the whole signal
        double widthBefore = 0.0, widthAfter = 0.0;
        std::array<BandAction, numStereoBands> action {};
        std::array<double, numStereoBands> monoBefore {}, monoAfter {};   // mono share 0..1
        std::array<double, numStereoBands> monoGainDb {};                 // mono energy change per band
        double spectralDeviationDb = 0.0;              // worst third-octave change of L or R
        double levelDiffChangeDb = 0.0;                // worst change of the L/R level balance
        int candidatesTried = 0;
        bool aiAvailable = false;
        std::array<float, numStereoBands> aiWide {}, aiProblem {};   // advisor probabilities per band
    };

    // Deterministic, offline (analysis thread). Candidates are judged by running the
    // capture through the real StereoCorrector and analysing the result.
    // `manual[b]`: the band belongs to the user and is not touched.
    StereoSolution optimizeStereo (const float* left, const float* right, int numSamples, double sampleRate,
                                   const StereoAnalysisResult& analysis,
                                   const std::array<bool, numStereoBands>& manual = {});

    // Runs a stereo signal through a StereoCorrector with the given settings
    // (output aligned to the input: the constant latency is removed). For tests and the optimizer.
    void renderStereoCorrection (const float* left, const float* right, int numSamples, double sampleRate,
                                 const StereoSettings& settings, std::vector<float>& outL, std::vector<float>& outR);
}
