#pragma once

#include <array>
#include <complex>
#include <vector>

namespace moonphase
{
    // Six analysis bands (spec section 4).
    inline constexpr int numStereoBands = 6;
    inline constexpr std::array<double, numStereoBands + 1> stereoBandEdgesHz { 20.0, 80.0, 200.0, 500.0, 1000.0, 5000.0, 20000.0 };

    enum class BandClass : int
    {
        NoSignal = 0,
        Ok,                 // coherent and in phase
        Wide,               // decorrelated on purpose: never "fixed"
        ProblemInParts,     // phase problem only in some time segments
        PhaseProblem,       // coherent, but a stable phase difference loses energy in mono
        Polarity,           // coherent and close to 180 deg: one side inverted
        InterChannelDelay   // one side delayed: comb filtering in mono
    };

    struct TimeSegment { double startSec, endSec; };

    struct StereoBandResult
    {
        BandClass cls = BandClass::NoSignal;
        double energyDb = -120.0;     // band energy (dBFS)
        double coherence = 0.0;       // ICC, 0..1 (within-frame, energy weighted)
        double correlation = 0.0;     // phase-meter correlation, -1..+1
        double phaseDiffDeg = 0.0;    // ICPD, energy weighted
        double phaseStability = 0.0;  // 0..1: how constant ICPD is over time
        double levelDiffDb = 0.0;     // ICLD (L/R)
        double monoShare = 0.0;       // mid energy / (mid + side): mono compatibility, 0..1
        double problemShare = 0.0;    // share of the band's active time with a phase problem
        std::vector<TimeSegment> problemSegments;
    };

    struct StereoAnalysisResult
    {
        bool valid = false;           // false: too little signal / not stereo
        bool silent = false;
        std::array<StereoBandResult, numStereoBands> bands;

        double correlation = 0.0, monoShare = 0.0, widthPercent = 0.0, msBalanceDb = 0.0;

        // Inter-channel delay of the whole signal (GCC-PHAT between L and R).
        double interChannelDelayMs = 0.0;
        double interChannelSharpness = 0.0;
        bool interChannelDelay = false;

        int problemBands = 0;         // bands with PhaseProblem / Polarity / InterChannelDelay / ProblemInParts

        // Third-octave spectrum of each channel (mean square, dB) for the
        // "did the timbre change" check of the optimizer (A7).
        std::vector<double> fineHz, fineLDb, fineRDb;

        // Cross-spectrum L * conj(R) and energy (|L|^2 + |R|^2) on a log grid
        // (20 Hz .. 0.45 fs): the input of the smooth phase-correction fit.
        std::vector<double> crossHz, crossEnergy;
        std::vector<std::complex<double>> cross;
        std::vector<int> crossBand;   // band index of each grid point
    };

    // Offline analysis of a stereo capture (never on the audio thread).
    StereoAnalysisResult analyzeStereo (const float* left, const float* right, int numSamples, double sampleRate);
}
