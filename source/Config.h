#pragma once

// Central place for tunable constants. Values marked "to confirm" are starting
// points from the spec addendum and must be validated by tests/listening.
namespace moonphase::config
{
    // A1: lookahead reported to the host while TRACK ALIGN is on, so the main
    // signal can be moved earlier as well as later. To confirm by tests.
    inline constexpr double lookaheadMs = 15.0;

    // A1: maximum positive (later) delay of the main signal. To confirm.
    inline constexpr double maxPositiveDelayMs = 30.0;

    // Click-free switching of blocks, bypass and ORIGINAL/CORRECTED.
    inline constexpr double switchFadeMs = 20.0;

    // A8: signal detection (dBFS, mean-square level).
    inline constexpr float silenceThresholdDb   = -70.0f;
    inline constexpr float lowSignalThresholdDb = -50.0f;
    inline constexpr float hysteresisDb         = 3.0f;
    inline constexpr double powerWindowMs       = 50.0;   // mean-square averaging
    inline constexpr double levelSmoothingMs    = 150.0;  // smoothing of the level in dB
    inline constexpr double statusHoldMs        = 300.0;  // a new status must persist this long

    // A8: if the host stops calling processBlock for this long, the UI treats
    // the inputs as "waiting for audio".
    inline constexpr unsigned int audioFlowTimeoutMs = 500;

    // ---- TRACK ALIGN analysis (A2, A3). All to confirm by tests/listening.
    inline constexpr double analysisSeconds      = 5.0;    // material collected per ANALYZE
    inline constexpr double analysisMinLevelDb   = -60.0;  // below: input too low to analyse
    inline constexpr double analysisBandLowHz    = 30.0;   // LF band for the Kick+Bass sum
    inline constexpr double analysisBandHighHz   = 250.0;

    inline constexpr double onsetHopMs           = 5.0;    // kick onset detector
    inline constexpr double onsetJumpDb          = 9.0;    // level jump within 10 ms
    inline constexpr double onsetFloorBelowMaxDb = 30.0;   // ignore jumps far below the loudest hit
    inline constexpr double onsetMinSpacingMs    = 100.0;
    inline constexpr double windowPreMs          = 10.0;   // analysis window around each kick hit
    inline constexpr double windowPostMs         = 150.0;
    inline constexpr int    minOnsets            = 4;

    inline constexpr double minGainDb              = 0.5;  // smaller LF sum gain is not worth a change
    inline constexpr double preferSimplerWithinDb  = 0.3;  // minimal intervention tolerance
    inline constexpr double minConsistency         = 0.6;  // share of kick hits that must improve
    inline constexpr double alreadyAlignedMs       = 0.05;

    // A4: LF phase rotation (first-order all-pass centred on the dominant Kick/Bass frequency)
    inline constexpr double rotationStepDeg        = 15.0;  // analysis grid 0..180
    inline constexpr double rotationDegPerMs       = 30.0;  // "cost" of rotation vs. shift for minimal intervention

    inline constexpr double phatLowHz            = 30.0;   // GCC-PHAT band
    inline constexpr double phatHighHz           = 8000.0;
    // Same-source signals (two mics, DI + amp) need BOTH: high coherence and a
    // sharp GCC-PHAT peak. Repeated identical patterns (same kick + same bass
    // note every beat) are also coherent, but their PHAT peak is not sharp.
    inline constexpr double sameSourceCoherence  = 0.8;
    inline constexpr double sameSourceSharpness  = 30.0;   // PHAT peak / mean

    // ---- STEREO CORRECT analysis (A5). All to confirm by tests/listening.
    inline constexpr double stereoAnalysisSeconds        = 5.0;
    inline constexpr double stereoFrameMs                = 85.0;   // STFT frame (rounded up to a power of 2)
    inline constexpr double stereoMinLevelDb             = -70.0;  // band / signal below this: no signal
    inline constexpr double stereoFrameRangeDb           = 40.0;   // frames this far below the band maximum are ignored
    inline constexpr double stereoMinCoherenceBins       = 48.0;   // bins per coherence estimate (narrow bands span several frames)
    inline constexpr double stereoCoherentIcc            = 0.7;    // coherence above: L and R carry the same sound
    inline constexpr double stereoWideIcc                = 0.5;    // coherence below: decorrelated = intentionally wide
    inline constexpr double stereoProblemPhaseDeg        = 60.0;   // coherent + phase difference above: mono loss
    inline constexpr double stereoPolarityDeg            = 150.0;  // ... above: polarity
    inline constexpr double stereoProblemShare           = 0.5;    // share of time with a problem: band problem
    inline constexpr double stereoPartialShare           = 0.15;   // ... above this but below the former: problem in parts
    inline constexpr double stereoMaxInterChannelDelayMs = 5.0;
    inline constexpr double stereoMinInterChannelDelayMs = 0.02;
    inline constexpr double stereoDelaySharpness         = 20.0;   // GCC-PHAT L/R peak / mean
    inline constexpr double stereoDelayMonoShare         = 0.75;   // delay counts as a problem only with real mono loss

    // ---- STEREO CORRECT optimizer (A7): all weights and limits in one place
    inline constexpr double stereoOptimizerSkipSeconds   = 0.3;    // filter settling at the start of an offline render
    inline constexpr double stereoSpectralRangeDb        = 50.0;   // third-octave bands this far below the loudest are ignored
    inline constexpr double stereoMaxSpectralDeviationDb = 1.0;    // hard limit: timbre change of L or R
    inline constexpr double stereoMaxLevelDiffChangeDb   = 1.0;    // hard limit: change of the L/R level balance of a band
    inline constexpr double stereoMaxBandLossDb          = 1.0;    // hard limit: no band may lose more mono energy than this (crossover overlap)
    inline constexpr double stereoMinDelayGainDb         = 1.0;    // inter-channel delay fix must gain at least this (sum of bands)
    inline constexpr double stereoMinMonoGainDb          = 0.5;    // a band rotation must gain at least this in mono
    inline constexpr double stereoNearBestDb             = 0.3;    // smaller rotation preferred if within this of the best
    inline constexpr double stereoMeterLevelFloorDb      = -90.0;

    // ---- AI-1 band advisor
    inline constexpr double aiWideVetoProbability        = 0.8;    // the advisor holds a band back from this confidence on

    // ---- TRACK ALIGN FOLLOW (per-hit rotation)
    inline constexpr double followLookaheadMs            = 67.0;   // extra lookahead (part of the constant latency)
    inline constexpr double followPreMs                  = 10.0;   // window before the kick onset
    inline constexpr double followWindowMs               = 30.0;   // window after the onset that is judged
    inline constexpr double followGlideMs                = 25.0;   // the new rotation glides in this long before the window
    inline constexpr double followRefractoryMs           = 100.0;  // minimum distance between two hits
    inline constexpr double followOnsetRatio             = 4.0;    // fast / slow LF envelope (6 dB jump) = a hit
    inline constexpr double followMinGainDb              = 0.5;    // change the rotation only for at least this LF gain

    // ---- smooth (all-pass) phase correction
    inline constexpr double smoothPoleMargin             = 240.0;  // pole radius <= 1 - this / fs: group delay of a section <= ~8 ms
    inline constexpr double smoothKeepWeight             = 0.5;    // weight of "keep the phase" in wide / partial / MANUAL bands
    inline constexpr double smoothMinImprovement         = 0.004;  // a further all-pass section must improve the fit by this
    inline constexpr double smoothPreferenceDb           = 0.5;    // smooth wins over band rotation unless the latter gains this much more
    inline constexpr double smoothBandAdvantageDb        = 3.0;    // ... or band rotation is this much better in any single band
    inline constexpr double meterTimeMs                  = 300.0;  // live meters integration time
}
