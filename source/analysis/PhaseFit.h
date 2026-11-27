#pragma once

#include <array>
#include "StereoAnalyzer.h"
#include "../dsp/AllpassCascade.h"

namespace moonphase
{
    // How a band takes part in the smooth phase fit.
    enum class FitRole : int
    {
        Align,      // bring L and R into phase (problem bands and in-phase bands)
        Keep,       // must keep its current L/R phase (wide, problem only in parts, MANUAL)
        Ignore      // no signal
    };

    struct SmoothFitResult
    {
        bool valid = false;
        // corrections for AMOUNT 0 %, 10 %, ... 100 % (index = AMOUNT / 10); [0] is empty
        std::array<SmoothCorrection, 11> byAmount {};
        double alignedBefore = 0.0, alignedAfter = 0.0;   // coherent alignment Re(S e^jD) / |S|, 0..1
        int sections = 0;
    };

    // Fits all-pass cascades for L and R (gradient optimisation of a differentiable
    // all-pass model, cf. Bargum et al., DAFx 2023) that maximise the in-phase part of
    // the measured cross-spectrum where roles say Align, and leave Keep bands alone.
    // As few sections as possible (greedy), group delay of every section limited.
    // Deterministic. Offline (analysis thread).
    SmoothFitResult fitSmoothCorrection (const StereoAnalysisResult& analysis, double sampleRate,
                                         const std::array<FitRole, numStereoBands>& roles);
}
