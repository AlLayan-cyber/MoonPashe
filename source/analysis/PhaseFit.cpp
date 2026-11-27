#include "PhaseFit.h"
#include "../Config.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace moonphase
{
    namespace
    {
        using cd = std::complex<double>;

        struct Param
        {
            double u1 = 0.0, u2 = 0.0;      // unconstrained; k = kmax * tanh (u): always stable
            int channel = 0;                // 0 = L, 1 = R
            double m1 = 0, v1 = 0, m2 = 0, v2 = 0;   // Adam moments
        };

        class Fitter
        {
        public:
            Fitter (const StereoAnalysisResult& a, double sampleRate, const std::array<FitRole, numStereoBands>& roles)
                : sr (sampleRate)
            {
                // the sharpest section allowed: pole radius 1 - c / sr (group delay <= ~8 ms at any rate)
                const double r = 1.0 - config::smoothPoleMargin / sr;
                k1max = r;
                k2max = r * r;

                double sumAlign = 0.0, sumKeep = 0.0;
                for (size_t i = 0; i < a.crossHz.size(); ++i)
                {
                    const auto role = roles[(size_t) a.crossBand[i]];
                    if (role == FitRole::Ignore) continue;
                    Point p;
                    p.w = 2.0 * 3.141592653589793 * a.crossHz[i] / sr;
                    p.c1 = std::polar (1.0, -p.w);
                    p.c2 = std::polar (1.0, -2.0 * p.w);
                    if (role == FitRole::Align)
                    {
                        p.align = std::abs (a.cross[i]);
                        p.crossPhase = std::arg (a.cross[i]);
                        sumAlign += p.align;
                        alignedBeforeSum += a.cross[i].real();
                    }
                    else
                    {
                        p.keep = a.crossEnergy[i];
                        sumKeep += p.keep;
                    }
                    pts.push_back (p);
                }
                alignNorm = sumAlign;
                for (auto& p : pts)
                {
                    p.align = sumAlign > 0.0 ? p.align / sumAlign : 0.0;
                    p.keep = sumKeep > 0.0 ? config::smoothKeepWeight * p.keep / sumKeep : 0.0;
                }
                target.assign (pts.size(), 0.0);
            }

            bool usable() const noexcept { return alignNorm > 0.0 && ! pts.empty(); }
            double alignedBefore() const noexcept { return alignNorm > 0.0 ? alignedBeforeSum / alignNorm : 0.0; }

            // target D(w) = -arg S   (full correction)   or   alpha * D*(w)   (partial)
            void setFullTarget()
            {
                for (size_t i = 0; i < pts.size(); ++i) target[i] = -pts[i].crossPhase;
            }
            void setScaledTarget (const SmoothCorrection& full, double alpha)
            {
                for (size_t i = 0; i < pts.size(); ++i) target[i] = alpha * full.relativePhase (pts[i].w);
            }

            double alignedAfter (const SmoothCorrection& c) const
            {
                double sum = 0.0;
                for (const auto& p : pts)
                    if (p.align > 0.0)
                        sum += p.align * std::cos (c.relativePhase (p.w) + p.crossPhase);
                return sum;
            }

            // ---- optimisation ------------------------------------------------
            SmoothCorrection fitGreedy()
            {
                params.clear();
                rebuildAll();
                double best = loss();

                for (int add = 0; add < 2 * AllpassCascade::maxSections; ++add)
                {
                    const auto saved = params;
                    double bestCand = 1.0e300;
                    Param bestParam;

                    for (int ch = 0; ch < 2; ++ch)
                    {
                        if (countOn (ch) >= AllpassCascade::maxSections) continue;
                        for (double f0 : { 40.0, 70.0, 120.0, 200.0, 350.0, 600.0, 1000.0, 1700.0, 3000.0, 5000.0, 8000.0, 12000.0 })
                        {
                            if (f0 > 0.42 * sr) continue;
                            for (double r : { 0.80, 0.95 })
                            {
                                params = saved;
                                params.push_back (fromPoles (ch, r, 2.0 * 3.141592653589793 * f0 / sr));
                                rebuildAll();
                                optimise ((int) params.size() - 1, 12);
                                const double l = loss();
                                if (l < bestCand) { bestCand = l; bestParam = params.back(); }
                            }
                        }
                    }

                    if (bestCand == 1.0e300) break;
                    params = saved;
                    params.push_back (bestParam);
                    rebuildAll();
                    optimise (-1, 150);
                    const double l = loss();
                    if (best - l < config::smoothMinImprovement)
                    {
                        params = saved;
                        rebuildAll();
                        break;
                    }
                    best = l;
                }
                return correction();
            }

            // refine an existing structure towards the current target (partial AMOUNT)
            SmoothCorrection refine (const SmoothCorrection& start, int iterations)
            {
                params.clear();
                for (int ch = 0; ch < 2; ++ch)
                {
                    const auto& c = ch == 0 ? start.left : start.right;
                    for (int i = 0; i < c.n; ++i)
                        params.push_back (fromCoefs (ch, c.s[(size_t) i]));
                }
                rebuildAll();
                optimise (-1, iterations);
                auto fitted = correction();
                // never worse than doing nothing
                const double lFit = loss();
                params.clear();
                rebuildAll();
                return loss() <= lFit ? SmoothCorrection() : fitted;
            }

        private:
            struct Point
            {
                double w = 0.0, align = 0.0, keep = 0.0, crossPhase = 0.0;
                cd c1, c2;
            };

            Param fromPoles (int ch, double r, double w0) const
            {
                AllpassSection s;
                s.a1 = -2.0 * r * std::cos (w0);
                s.a2 = r * r;
                return fromCoefs (ch, s);
            }

            Param fromCoefs (int ch, const AllpassSection& s) const
            {
                Param p;
                p.channel = ch;
                const double k2 = s.a2;
                const double k1 = s.a1 / (1.0 + k2);
                p.u2 = std::atanh (std::clamp (k2 / k2max, -0.999999, 0.999999));
                p.u1 = std::atanh (std::clamp (k1 / k1max, -0.999999, 0.999999));
                return p;
            }

            AllpassSection coefs (const Param& p) const
            {
                const double k1 = k1max * std::tanh (p.u1), k2 = k2max * std::tanh (p.u2);
                return { k1 * (1.0 + k2), k2 };
            }

            int countOn (int ch) const
            {
                int n = 0;
                for (const auto& p : params) n += p.channel == ch ? 1 : 0;
                return n;
            }

            void sectionPhase (const Param& p, std::vector<double>& out) const
            {
                const auto s = coefs (p);
                out.resize (pts.size());
                for (size_t i = 0; i < pts.size(); ++i)
                {
                    const cd d = 1.0 + s.a1 * pts[i].c1 + s.a2 * pts[i].c2;
                    out[i] = -2.0 * pts[i].w - 2.0 * std::arg (d);
                }
            }

            void rebuildAll()
            {
                phases.resize (params.size());
                delta.assign (pts.size(), 0.0);
                for (size_t k = 0; k < params.size(); ++k)
                {
                    sectionPhase (params[k], phases[k]);
                    const double sign = params[k].channel == 0 ? 1.0 : -1.0;
                    for (size_t i = 0; i < pts.size(); ++i) delta[i] += sign * phases[k][i];
                }
            }

            double lossWith (const std::vector<double>& d) const
            {
                double l = 0.0;
                for (size_t i = 0; i < pts.size(); ++i)
                {
                    const auto& p = pts[i];
                    if (p.align > 0.0) l += p.align * (1.0 - std::cos (d[i] - target[i]));
                    if (p.keep > 0.0)  l += p.keep * (1.0 - std::cos (d[i]));
                }
                return l;
            }

            double loss() const { return lossWith (delta); }

            // Adam on one section (index) or all (-1), numeric gradient per section
            void optimise (int only, int iterations)
            {
                constexpr double lr = 0.05, b1 = 0.9, b2 = 0.999, eps = 1.0e-9, h = 1.0e-4;
                std::vector<double> tmpPhase, trial (pts.size());

                for (int it = 1; it <= iterations; ++it)
                {
                    for (size_t k = 0; k < params.size(); ++k)
                    {
                        if (only >= 0 && (int) k != only) continue;
                        auto& p = params[k];
                        const double sign = p.channel == 0 ? 1.0 : -1.0;

                        auto lossFor = [&] (double du1, double du2)
                        {
                            Param q = p;
                            q.u1 += du1; q.u2 += du2;
                            sectionPhase (q, tmpPhase);
                            for (size_t i = 0; i < pts.size(); ++i)
                                trial[i] = delta[i] + sign * (tmpPhase[i] - phases[k][i]);
                            return lossWith (trial);
                        };

                        const double g1 = (lossFor (h, 0.0) - lossFor (-h, 0.0)) / (2.0 * h);
                        const double g2 = (lossFor (0.0, h) - lossFor (0.0, -h)) / (2.0 * h);

                        p.m1 = b1 * p.m1 + (1 - b1) * g1;  p.v1 = b2 * p.v1 + (1 - b2) * g1 * g1;
                        p.m2 = b1 * p.m2 + (1 - b1) * g2;  p.v2 = b2 * p.v2 + (1 - b2) * g2 * g2;
                        const double c1 = 1.0 - std::pow (b1, it), c2 = 1.0 - std::pow (b2, it);
                        p.u1 -= lr * (p.m1 / c1) / (std::sqrt (p.v1 / c2) + eps);
                        p.u2 -= lr * (p.m2 / c1) / (std::sqrt (p.v2 / c2) + eps);
                        p.u1 = std::clamp (p.u1, -6.0, 6.0);
                        p.u2 = std::clamp (p.u2, -6.0, 6.0);

                        // update the cached phase of this section
                        sectionPhase (p, tmpPhase);
                        for (size_t i = 0; i < pts.size(); ++i)
                            delta[i] += sign * (tmpPhase[i] - phases[k][i]);
                        phases[k] = tmpPhase;
                    }
                }
            }

            SmoothCorrection correction() const
            {
                SmoothCorrection c;
                for (const auto& p : params)
                {
                    auto& cas = p.channel == 0 ? c.left : c.right;
                    if (cas.n < AllpassCascade::maxSections)
                        cas.s[(size_t) cas.n++] = coefs (p);
                }
                return c;
            }

            double sr;
            double k1max = 0.99, k2max = 0.98;
            std::vector<Point> pts;
            std::vector<double> target, delta;
            std::vector<std::vector<double>> phases;
            std::vector<Param> params;
            double alignNorm = 0.0, alignedBeforeSum = 0.0;
        };
    }

    SmoothFitResult fitSmoothCorrection (const StereoAnalysisResult& analysis, double sr,
                                         const std::array<FitRole, numStereoBands>& roles)
    {
        SmoothFitResult result;
        if (! analysis.valid || analysis.cross.empty())
            return result;

        Fitter fitter (analysis, sr, roles);
        if (! fitter.usable())
            return result;

        fitter.setFullTarget();
        const auto full = fitter.fitGreedy();
        result.alignedBefore = fitter.alignedBefore();
        if (! full.active())
            return result;

        result.byAmount[10] = full;
        result.alignedAfter = fitter.alignedAfter (full);
        result.sections = full.left.n + full.right.n;

        // partial corrections for AMOUNT < 100 %: same structure, refitted to a scaled target
        SmoothCorrection previous = full;
        for (int step = 9; step >= 1; --step)
        {
            fitter.setScaledTarget (full, step / 10.0);
            const auto fitted = fitter.refine (previous.active() ? previous : full, 80);
            result.byAmount[(size_t) step] = fitted;
            if (fitted.active()) previous = fitted;
        }
        result.valid = true;
        return result;
    }
}
