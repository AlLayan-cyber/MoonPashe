#pragma once

#include <vector>
#include "../Status.h"

namespace moonphase
{
    struct TrackAlignResult
    {
        AnalysisStatus status = AnalysisStatus::Idle;

        // Recommended correction of the main signal. Meaningful for Result;
        // for other statuses it is the best candidate found.
        double delayMs = 0.0;          // negative = main earlier
        bool invert = false;
        double rotationDeg = 0.0;      // A4: LF all-pass phase rotation at rotationHz
        double rotationHz = 60.0;      // dominant Kick/Bass frequency (centre of the rotation)

        double sumGainDb = 0.0;        // LF energy of the Kick+Bass sum vs. no correction
        double spreadMs = 0.0;         // IQR of per-hit best shifts
        double consistency = 0.0;      // share of kick hits improved by the recommendation
        int numOnsets = 0;

        double phatDelayMs = 0.0;      // GCC-PHAT estimate
        double phatSharpness = 0.0;
        double coherence = 0.0;        // weighted magnitude-squared coherence after alignment (0..1)
        bool sameSource = false;       // signals look like the same source (mics/DI)

        double minDelayMs = 0.0, maxDelayMs = 0.0;   // exact ends of the shift grid

        // Measured data for every setting on the grid
        //   rotation r = 0 .. numRotations-1 (rotationStepDeg apart), shift j = 0 .. numShifts-1
        // index = r * numShifts + j.
        int numShifts = 0, numRotations = 0;
        double rotationStepDeg = 15.0;
        std::vector<float> gainNormalDb, gainInvertedDb;   // LF sum gain vs. no correction
        std::vector<float> curves;                         // normalised LF cross-correlation (curvePoints per rotation)
        int curvePoints = 0;
    };

    struct TrackAlignAnalysisSettings
    {
        double sampleRate = 48000.0;
        double minDelayMs = -15.0;
        double maxDelayMs = 30.0;
        bool allowRotation = true;
    };

    // Offline analysis (never on the audio thread). `main` = corrected track
    // (e.g. Bass), `sidechain` = reference (e.g. Kick), both mono.
    TrackAlignResult analyzeTrackAlign (const float* main, const float* sidechain, int numSamples,
                                        const TrackAlignAnalysisSettings& settings);

    // Expected LF sum gain (dB) of any setting, from the last analysis. Returns
    // false if there is no measurement for it (out of range, or a rotation
    // around another centre frequency than the analysed one).
    bool predictTrackAlignGain (const TrackAlignResult& result, double delayMs, bool invert,
                                double rotationDeg, double rotationHz, double& gainDb);

    // The correlation curve for the rotation closest to `rotationDeg`.
    std::vector<float> trackAlignCurve (const TrackAlignResult& result, double rotationDeg);
}
