#include "StereoOptimizer.h"
#include "../Config.h"
#include "../ai/BandAdvisor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace moonphase
{
    void renderStereoCorrection (const float* left, const float* right, int n, double sr,
                                 const StereoSettings& settings, std::vector<float>& outL, std::vector<float>& outR)
    {
        StereoCorrector corrector;
        corrector.setSettings (settings);
        corrector.prepare (sr, config::switchFadeMs);

        const int lat = StereoCorrector::latencySamples;
        std::vector<float> l ((size_t) (n + lat), 0.0f), r ((size_t) (n + lat), 0.0f);
        std::copy (left, left + n, l.begin());
        std::copy (right, right + n, r.begin());

        constexpr int block = 512;
        for (int pos = 0; pos < n + lat; pos += block)
            corrector.process (l.data() + pos, r.data() + pos, std::min (block, n + lat - pos));

        outL.assign (l.begin() + lat, l.end());
        outR.assign (r.begin() + lat, r.end());
    }

    namespace
    {
        bool isFixable (BandClass c)
        {
            return c == BandClass::PhaseProblem || c == BandClass::Polarity || c == BandClass::InterChannelDelay;
        }

        struct Evaluation
        {
            StereoAnalysisResult analysis;
            std::array<double, numStereoBands> gainDb {};
            std::array<double, numStereoBands> bandSpectralDev {};   // timbre change around each band
            double spectralDev = 0.0, levelDiffChange = 0.0;
        };

        class Evaluator
        {
        public:
            Evaluator (const float* l, const float* r, int n, double sampleRate)
                : left (l), right (r), num (n), sr (sampleRate),
                  skip (std::min (n / 4, (int) std::lround (config::stereoOptimizerSkipSeconds * sampleRate)))
            {
                before = analyzeStereo (left + skip, right + skip, num - skip, sr);
            }

            const StereoAnalysisResult& original() const noexcept { return before; }

            Evaluation evaluate (const StereoSettings& s)
            {
                ++runs;
                std::vector<float> ol, orr;
                renderStereoCorrection (left, right, num, sr, s, ol, orr);

                Evaluation e;
                e.analysis = analyzeStereo (ol.data() + skip, orr.data() + skip, num - skip, sr);

                for (int b = 0; b < numStereoBands; ++b)
                {
                    const auto& a = before.bands[(size_t) b];
                    const auto& c = e.analysis.bands[(size_t) b];
                    if (a.cls == BandClass::NoSignal)
                        continue;
                    e.gainDb[(size_t) b] = 10.0 * std::log10 (std::max (c.monoShare, 1.0e-4) / std::max (a.monoShare, 1.0e-4));
                    e.levelDiffChange = std::max (e.levelDiffChange, std::abs (c.levelDiffDb - a.levelDiffDb));
                }

                // timbre: third-octave levels of L and R (bands within 50 dB of the loudest)
                double maxDb = -300.0;
                for (size_t i = 0; i < before.fineLDb.size(); ++i)
                    maxDb = std::max ({ maxDb, before.fineLDb[i], before.fineRDb[i] });
                for (size_t i = 0; i < before.fineLDb.size() && i < e.analysis.fineLDb.size(); ++i)
                {
                    double dev = 0.0;
                    if (before.fineLDb[i] > maxDb - config::stereoSpectralRangeDb)
                        dev = std::max (dev, std::abs (e.analysis.fineLDb[i] - before.fineLDb[i]));
                    if (before.fineRDb[i] > maxDb - config::stereoSpectralRangeDb)
                        dev = std::max (dev, std::abs (e.analysis.fineRDb[i] - before.fineRDb[i]));
                    e.spectralDev = std::max (e.spectralDev, dev);

                    // attribute to every band whose range (widened by a third octave on each
                    // side, where its crossover acts) contains this third octave
                    const double hz = before.fineHz[i];
                    for (int b = 0; b < numStereoBands; ++b)
                        if (hz >= stereoBandEdgesHz[(size_t) b] / 1.26 && hz <= stereoBandEdgesHz[(size_t) b + 1] * 1.26)
                            e.bandSpectralDev[(size_t) b] = std::max (e.bandSpectralDev[(size_t) b], dev);
                }
                return e;
            }

            int runs = 0;

        private:
            const float* left;
            const float* right;
            int num;
            double sr;
            int skip;
            StereoAnalysisResult before;
        };

        bool withinLimits (const Evaluation& e)
        {
            if (e.spectralDev > config::stereoMaxSpectralDeviationDb || e.levelDiffChange > config::stereoMaxLevelDiffChangeDb)
                return false;
            for (double g : e.gainDb)
                if (g < -config::stereoMaxBandLossDb)
                    return false;
            return true;
        }
    }

    StereoSolution optimizeStereo (const float* left, const float* right, int n, double sr,
                                   const StereoAnalysisResult& analysis, const std::array<bool, numStereoBands>& manual)
    {
        StereoSolution sol;

        if (! analysis.valid || n < (int) (sr * 1.0))
        {
            sol.status = StereoSolutionStatus::NotValid;
            return sol;
        }

        for (int b = 0; b < numStereoBands; ++b)
        {
            switch (analysis.bands[(size_t) b].cls)
            {
                case BandClass::NoSignal:       sol.action[(size_t) b] = BandAction::NoSignal; break;
                case BandClass::Ok:             sol.action[(size_t) b] = BandAction::Fine; break;
                case BandClass::Wide:           sol.action[(size_t) b] = BandAction::KeptWide; break;
                case BandClass::ProblemInParts: sol.action[(size_t) b] = BandAction::PartsOnly; break;
                default:                        sol.action[(size_t) b] = BandAction::NoSafeImprovement; break;
            }
            if (manual[(size_t) b])
                sol.action[(size_t) b] = BandAction::Manual;
        }

        // AI-1 advisor (A9): may only hold back a band it judges intentionally wide
        auto held = manual;
        sol.aiAvailable = bandAdvisorAvailable();
        for (int b = 0; b < numStereoBands; ++b)
        {
            const auto advice = adviseBand (analysis, b);
            if (! advice.valid) continue;
            sol.aiWide[(size_t) b] = advice.pWide;
            sol.aiProblem[(size_t) b] = advice.pProblem;
            if (! manual[(size_t) b] && isFixable (analysis.bands[(size_t) b].cls) && advice.pWide >= (float) config::aiWideVetoProbability)
            {
                held[(size_t) b] = true;
                sol.action[(size_t) b] = BandAction::AiKeptWide;
            }
        }

        Evaluator ev (left, right, n, sr);
        for (int b = 0; b < numStereoBands; ++b)
            sol.monoBefore[(size_t) b] = sol.monoAfter[(size_t) b] = ev.original().bands[(size_t) b].monoShare;

        bool anyFixable = false, anyProblemLeftToAuto = false;
        for (int b = 0; b < numStereoBands; ++b)
        {
            const auto c = analysis.bands[(size_t) b].cls;
            anyFixable = anyFixable || (! held[(size_t) b] && isFixable (c));
            anyProblemLeftToAuto = anyProblemLeftToAuto || (! held[(size_t) b] && (isFixable (c) || c == BandClass::ProblemInParts));
        }

        if (analysis.problemBands == 0 || ! anyProblemLeftToAuto)
        {
            sol.status = StereoSolutionStatus::NothingToFix;    // no problem, or the user owns every problem band
            return sol;
        }
        if (! anyFixable)
        {
            sol.status = StereoSolutionStatus::NoSafeImprovement;
            return sol;
        }

        StereoSettings current;
        Evaluation currentEval;
        bool haveCurrentEval = false;

        // ---- 1. inter-channel delay (one global candidate)
        if (analysis.interChannelDelay)
        {
            StereoSettings s;
            s.delayMs = juce::jlimit (-config::stereoMaxInterChannelDelayMs, config::stereoMaxInterChannelDelayMs,
                                      analysis.interChannelDelayMs);
            auto e = ev.evaluate (s);
            double total = 0.0;
            for (double g : e.gainDb) total += std::max (0.0, g);
            if (withinLimits (e) && total >= config::stereoMinDelayGainDb)
            {
                current = s;
                currentEval = e;
                haveCurrentEval = true;
                sol.delayUsed = true;
            }
        }
        if (! haveCurrentEval)
        {
            currentEval = ev.evaluate (current);
            haveCurrentEval = true;
        }

        // ---- 2. per-band rotation: candidates k * ICPD, judged together (bands are independent)
        std::array<double, numStereoBands> target {};
        std::array<bool, numStereoBands> candidateBand {};
        bool anyBand = false;
        for (int b = 0; b < numStereoBands; ++b)
        {
            const auto& cb = currentEval.analysis.bands[(size_t) b];
            if (held[(size_t) b] || ! isFixable (cb.cls))
                continue;
            target[(size_t) b] = cb.phaseDiffDeg;
            candidateBand[(size_t) b] = std::abs (cb.phaseDiffDeg) >= 1.0;
            anyBand = anyBand || candidateBand[(size_t) b];
        }

        std::array<double, numStereoBands> chosen {};
        if (anyBand)
        {
            constexpr std::array<double, 4> factors { 1.0, 0.75, 0.5, 0.35 };
            std::array<std::array<double, numStereoBands>, factors.size()> gains {};
            std::array<std::array<bool, numStereoBands>, factors.size()> okBand {};

            for (size_t f = 0; f < factors.size(); ++f)
            {
                StereoSettings s = current;
                for (int b = 0; b < numStereoBands; ++b)
                    if (candidateBand[(size_t) b])
                        s.rotationDeg[(size_t) b] = factors[f] * target[(size_t) b];
                const auto e = ev.evaluate (s);
                const bool levelOk = e.levelDiffChange <= config::stereoMaxLevelDiffChangeDb;
               #if MOONPHASE_OPT_DEBUG
                std::fprintf (stderr, "  opt f=%.2f level %.2f gains", factors[f], e.levelDiffChange);
                for (int b = 0; b < numStereoBands; ++b) std::fprintf (stderr, " %.2f/%.2f", e.gainDb[(size_t) b], e.bandSpectralDev[(size_t) b]);
                std::fputc ('\n', stderr);
               #endif
                std::array<double, numStereoBands> g {};
                for (int b = 0; b < numStereoBands; ++b)
                    g[(size_t) b] = e.gainDb[(size_t) b] - currentEval.gainDb[(size_t) b];

                // net benefit of rotating band b: its own gain minus what the crossover
                // overlap costs the untouched neighbours
                for (int b = 0; b < numStereoBands; ++b)
                {
                    double net = g[(size_t) b];
                    for (int nb : { b - 1, b + 1 })
                        if (nb >= 0 && nb < numStereoBands && ! candidateBand[(size_t) nb])
                            net += std::min (0.0, g[(size_t) nb]);
                    gains[f][(size_t) b] = net;
                    okBand[f][(size_t) b] = levelOk && e.bandSpectralDev[(size_t) b] <= config::stereoMaxSpectralDeviationDb;
                }
            }

            for (int b = 0; b < numStereoBands; ++b)
            {
                if (! candidateBand[(size_t) b])
                    continue;
                double best = -1.0e9;
                for (size_t f = 0; f < factors.size(); ++f)
                    if (okBand[f][(size_t) b]) best = std::max (best, gains[f][(size_t) b]);
                if (best < config::stereoMinMonoGainDb)
                    continue;
                // minimal intervention: the smallest rotation that gets (almost) the best result
                for (size_t f = factors.size(); f-- > 0;)
                    if (okBand[f][(size_t) b] && gains[f][(size_t) b] >= best - config::stereoNearBestDb)
                    {
                        chosen[(size_t) b] = factors[f] * target[(size_t) b];
                        break;
                    }
            }
        }

        // ---- 3. final verification; drop the weakest rotations until all limits hold
        StereoSettings finalSettings = current;
        for (int b = 0; b < numStereoBands; ++b)
            finalSettings.rotationDeg[(size_t) b] = chosen[(size_t) b];

        Evaluation finalEval = finalSettings == current ? currentEval : ev.evaluate (finalSettings);
        while (! withinLimits (finalEval) && ! finalSettings.bandsNeutral())
        {
            // drop the rotation that hurts the timbre most (or, if none does, the weakest one)
            int weakest = -1;
            for (int b = 0; b < numStereoBands; ++b)
            {
                if (finalSettings.rotationDeg[(size_t) b] == 0.0)
                    continue;
                if (weakest < 0)
                    weakest = b;
                else if (finalEval.spectralDev > config::stereoMaxSpectralDeviationDb
                             ? finalEval.bandSpectralDev[(size_t) b] > finalEval.bandSpectralDev[(size_t) weakest]
                             : finalEval.gainDb[(size_t) b] < finalEval.gainDb[(size_t) weakest])
                    weakest = b;
            }
            finalSettings.rotationDeg[(size_t) weakest] = 0.0;
            finalEval = ev.evaluate (finalSettings);
        }
        if (! withinLimits (finalEval))
        {
            finalSettings = StereoSettings();
            sol.delayUsed = false;
            finalEval = Evaluation();
        }

        // ---- 4. smooth all-pass correction: flat magnitude in every channel (no crossover
        //         dips). Preferred over band rotation when it does about as well.
        {
            std::array<FitRole, numStereoBands> roles {};
            bool anyAlign = false;
            for (int b = 0; b < numStereoBands; ++b)
            {
                const auto c = currentEval.analysis.bands[(size_t) b].cls;
                roles[(size_t) b] = c == BandClass::NoSignal ? FitRole::Ignore
                                  : (held[(size_t) b] || c == BandClass::Wide || c == BandClass::ProblemInParts) ? FitRole::Keep
                                                                                                                  : FitRole::Align;
                anyAlign = anyAlign || (roles[(size_t) b] == FitRole::Align && isFixable (c));
            }

            if (anyAlign)
            {
                const auto fit = fitSmoothCorrection (currentEval.analysis, sr, roles);
                if (fit.valid)
                {
                    StereoSettings s = current;
                    s.smooth = fit.byAmount[10];
                    const auto e = ev.evaluate (s);
                    const double before = std::max (ev.original().monoShare, 1.0e-4);
                    auto overall = [before] (const Evaluation& x) { return 10.0 * std::log10 (std::max (x.analysis.monoShare, 1.0e-4) / before); };
                    const bool bandChanged = ! finalSettings.bandsNeutral();
                    const double gainSmooth = overall (e);
                    const double gainBand = bandChanged ? overall (finalEval) : 0.0;
                    // band rotation stays if it is clearly better in any single band (an all-pass
                    // needs about an octave to turn the phase, e.g. next to a MANUAL band)
                    bool bandClearlyBetter = false;
                    if (bandChanged)
                        for (int b = 0; b < numStereoBands; ++b)
                            bandClearlyBetter = bandClearlyBetter
                                || finalEval.gainDb[(size_t) b] > e.gainDb[(size_t) b] + config::smoothBandAdvantageDb;
                    if (withinLimits (e) && gainSmooth >= config::stereoMinMonoGainDb
                        && (! bandChanged || (gainSmooth >= gainBand - config::smoothPreferenceDb && ! bandClearlyBetter)))
                    {
                        finalSettings = s;
                        finalEval = e;
                        sol.smoothUsed = true;
                        sol.smoothTable = fit.byAmount;
                        sol.delayUsed = s.delayMs != 0.0;
                    }
                }
            }
        }

        sol.settings = finalSettings;
        sol.candidatesTried = ev.runs;
        const bool changed = sol.delayUsed || ! finalSettings.bandsNeutral() || sol.smoothUsed;
        sol.monoOverallBefore = ev.original().monoShare;
        sol.widthBefore = ev.original().widthPercent;
        sol.monoOverallAfter = changed ? finalEval.analysis.monoShare : sol.monoOverallBefore;
        sol.widthAfter = changed ? finalEval.analysis.widthPercent : sol.widthBefore;
        sol.spectralDeviationDb = finalEval.spectralDev;
        sol.levelDiffChangeDb = finalEval.levelDiffChange;

        for (int b = 0; b < numStereoBands; ++b)
        {
            if (changed)
            {
                sol.monoGainDb[(size_t) b] = finalEval.gainDb[(size_t) b];
                sol.monoAfter[(size_t) b] = finalEval.analysis.bands[(size_t) b].monoShare;
            }
            if (held[(size_t) b])
                continue;
            if (finalSettings.rotationDeg[(size_t) b] != 0.0)
                sol.action[(size_t) b] = BandAction::Rotated;
            else if (sol.smoothUsed && sol.monoGainDb[(size_t) b] >= config::stereoMinMonoGainDb)
                sol.action[(size_t) b] = BandAction::SmoothAligned;
            else if (sol.delayUsed && sol.monoGainDb[(size_t) b] >= config::stereoMinMonoGainDb)
                sol.action[(size_t) b] = BandAction::DelayFixed;
        }

        sol.status = changed ? StereoSolutionStatus::Applied : StereoSolutionStatus::NoSafeImprovement;
        return sol;
    }
}
