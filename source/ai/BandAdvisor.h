#pragma once

#include <array>
#include <cmath>
#include "../analysis/StereoAnalyzer.h"

namespace moonphase
{
    // AI-1 (spec A9): band advisor. A small neural network (MLP) that reads the
    // measured features of a stereo band and estimates whether it is in phase,
    // intentionally wide, or a phase problem. It is an ADVISOR: it can only stop the
    // optimizer from touching a band it believes is intentionally wide; it never adds
    // a correction and never overrides the hard limits (A7). Trained offline on
    // synthetic stereo material with known labels (tools/TrainAdvisor.cpp).
    struct BandAdvice
    {
        float pInPhase = 0.0f, pWide = 0.0f, pProblem = 0.0f;
        bool valid = false;
    };

    namespace advisor
    {
        inline constexpr int numFeatures = 10;
        inline constexpr int hidden = 16;
        inline constexpr int numClasses = 3;

        // Features of band b (all roughly in 0..1).
        inline std::array<float, numFeatures> features (const StereoAnalysisResult& r, int b)
        {
            const auto& x = r.bands[(size_t) b];
            double maxDb = -300.0;
            for (const auto& o : r.bands) maxDb = std::max (maxDb, o.energyDb);
            return {
                (float) x.coherence,
                (float) (std::abs (x.phaseDiffDeg) / 180.0),
                (float) x.phaseStability,
                (float) std::min (1.0, std::abs (x.levelDiffDb) / 12.0),
                (float) x.monoShare,
                (float) x.problemShare,
                (float) (0.5 + 0.5 * x.correlation),
                (float) std::max (0.0, 1.0 + (x.energyDb - maxDb) / 60.0),
                (float) std::min (1.0, r.interChannelSharpness / 40.0),
                (float) (b / 5.0)
            };
        }
    }

    // Defined in BandAdvisor.cpp (weights in BandAdvisorWeights.h, generated).
    BandAdvice adviseBand (const StereoAnalysisResult& r, int band);
    bool bandAdvisorAvailable();

    // For training: forward pass with explicit weights.
    struct MlpWeights
    {
        std::array<float, advisor::hidden * advisor::numFeatures> w1 {};
        std::array<float, advisor::hidden> b1 {};
        std::array<float, advisor::hidden * advisor::hidden> w2 {};
        std::array<float, advisor::hidden> b2 {};
        std::array<float, advisor::numClasses * advisor::hidden> w3 {};
        std::array<float, advisor::numClasses> b3 {};
    };

    inline std::array<float, advisor::numClasses> mlpForward (const MlpWeights& w, const std::array<float, advisor::numFeatures>& in)
    {
        using namespace advisor;
        std::array<float, hidden> h1 {}, h2 {};
        for (int j = 0; j < hidden; ++j)
        {
            float s = w.b1[(size_t) j];
            for (int i = 0; i < numFeatures; ++i) s += w.w1[(size_t) (j * numFeatures + i)] * in[(size_t) i];
            h1[(size_t) j] = std::tanh (s);
        }
        for (int j = 0; j < hidden; ++j)
        {
            float s = w.b2[(size_t) j];
            for (int i = 0; i < hidden; ++i) s += w.w2[(size_t) (j * hidden + i)] * h1[(size_t) i];
            h2[(size_t) j] = std::tanh (s);
        }
        std::array<float, numClasses> o {};
        float mx = -1.0e30f;
        for (int k = 0; k < numClasses; ++k)
        {
            float s = w.b3[(size_t) k];
            for (int i = 0; i < hidden; ++i) s += w.w3[(size_t) (k * hidden + i)] * h2[(size_t) i];
            o[(size_t) k] = s;
            mx = std::max (mx, s);
        }
        float sum = 0.0f;
        for (auto& v : o) { v = std::exp (v - mx); sum += v; }
        for (auto& v : o) v /= sum;
        return o;
    }
}
