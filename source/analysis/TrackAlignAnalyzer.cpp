#include "TrackAlignAnalyzer.h"
#include "../Config.h"
#include "../dsp/PhaseRotator.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <complex>

namespace moonphase
{
    namespace
    {
        constexpr double twoPi = 6.283185307179586;

        // Real FFT helper with a measured inverse scale (engine independent).
        struct Fft
        {
            explicit Fft (int order) : fft (order), size (1 << order)
            {
                std::vector<float> t ((size_t) (2 * size), 0.0f);
                t[0] = 1.0f;
                fft.performRealOnlyForwardTransform (t.data());
                fft.performRealOnlyInverseTransform (t.data());
                inverseScale = std::abs (t[0]) > 1.0e-12f ? 1.0f / t[0] : 1.0f;
            }

            void forward (std::vector<float>& d) const { fft.performRealOnlyForwardTransform (d.data()); }

            void inverse (std::vector<float>& d) const
            {
                fft.performRealOnlyInverseTransform (d.data());
                for (int i = 0; i < size; ++i)
                    d[(size_t) i] *= inverseScale;
            }

            juce::dsp::FFT fft;
            int size;
            float inverseScale = 1.0f;
        };

        double toDb (double power) { return 10.0 * std::log10 (std::max (power, 1.0e-30)); }

        double meanSquare (const float* x, int n)
        {
            double s = 0.0;
            for (int i = 0; i < n; ++i)
                s += (double) x[i] * x[i];
            return n > 0 ? s / n : 0.0;
        }

        // 4th-order band-pass (two 2nd-order HP + two 2nd-order LP sections).
        // The same filter is applied to both signals, so lags are preserved.
        std::vector<float> bandFilter (const float* x, int n, double sr, double lowHz, double highHz)
        {
            std::vector<float> y (x, x + n);
            const double hi = std::min (highHz, sr * 0.45);

            for (int pass = 0; pass < 2; ++pass)
            {
                juce::IIRFilter hp, lp;
                hp.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, lowHz, 0.7071));
                lp.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, hi, 0.7071));
                hp.processSamples (y.data(), n);
                lp.processSamples (y.data(), n);
            }
            return y;
        }

        // Kick onsets: jumps of the short-term level (A2).
        std::vector<int> detectOnsets (const float* sc, int n, double sr, int earliest, int latest)
        {
            std::vector<int> onsets;
            const int hop = std::max (1, (int) std::lround (config::onsetHopMs * 0.001 * sr));
            const int frame = 2 * hop;
            if (n < frame * 3)
                return onsets;

            const int numFrames = (n - frame) / hop + 1;
            std::vector<double> db ((size_t) numFrames);
            double maxDb = -300.0;

            for (int f = 0; f < numFrames; ++f)
            {
                db[(size_t) f] = toDb (meanSquare (sc + f * hop, frame));
                maxDb = std::max (maxDb, db[(size_t) f]);
            }

            const int spacing = (int) std::lround (config::onsetMinSpacingMs * 0.001 * sr);
            int last = -spacing;

            for (int f = 2; f < numFrames; ++f)
            {
                const int pos = f * hop;
                if (db[(size_t) f] - db[(size_t) f - 2] > config::onsetJumpDb
                    && db[(size_t) f] > maxDb - config::onsetFloorBelowMaxDb
                    && pos - last >= spacing)
                {
                    last = pos;
                    if (pos >= earliest && pos <= latest)
                        onsets.push_back (pos);
                }
            }
            return onsets;
        }

        // out[k] = sum_i a[i] * b[i + k], k = 0..numLags-1 (b must be long enough).
        void crossCorrelate (const Fft& fft, const float* a, int aLen, const float* b, int bLen,
                             int numLags, std::vector<float>& out, std::vector<float>& A, std::vector<float>& B)
        {
            const int n = fft.size;
            A.assign ((size_t) (2 * n), 0.0f);
            B.assign ((size_t) (2 * n), 0.0f);
            std::copy (a, a + aLen, A.begin());
            std::copy (b, b + bLen, B.begin());
            fft.forward (A);
            fft.forward (B);

            for (int k = 0; k <= n / 2; ++k)
            {
                const float ar = A[(size_t) (2 * k)], ai = A[(size_t) (2 * k + 1)];
                const float br = B[(size_t) (2 * k)], bi = B[(size_t) (2 * k + 1)];
                A[(size_t) (2 * k)]     = ar * br + ai * bi;   // conj(A) * B
                A[(size_t) (2 * k + 1)] = ar * bi - ai * br;
            }

            fft.inverse (A);
            out.assign (A.begin(), A.begin() + numLags);
        }

        struct Peak { double index; double value; };

        // Parabolic refinement of a peak at integer index k.
        Peak refine (const std::vector<double>& y, int k)
        {
            if (k <= 0 || k >= (int) y.size() - 1)
                return { (double) k, y[(size_t) k] };

            const double a = y[(size_t) k - 1], b = y[(size_t) k], c = y[(size_t) k + 1];
            const double denom = a - 2.0 * b + c;
            if (std::abs (denom) < 1.0e-30)
                return { (double) k, b };

            const double d = juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / denom);
            return { k + d, b - 0.25 * (a - c) * d };
        }


    }

    bool predictTrackAlignGain (const TrackAlignResult& result, double delayMs, bool invert,
                                double rotationDeg, double rotationHz, double& gainDb)
    {
        const auto& g = invert ? result.gainInvertedDb : result.gainNormalDb;
        const int nj = result.numShifts, nr = result.numRotations;
        if (nj < 2 || nr < 1 || (int) g.size() != nj * nr || result.maxDelayMs <= result.minDelayMs
            || delayMs < result.minDelayMs || delayMs > result.maxDelayMs)
            return false;

        // A rotation is only measured around the analysed centre frequency.
        if (rotationDeg > 0.05 && std::abs (rotationHz - result.rotationHz) > 0.5)
            return false;

        const double maxRot = (nr - 1) * result.rotationStepDeg;
        if (rotationDeg > maxRot + 1.0e-6)
            return false;

        auto at = [&] (int r, double posJ)
        {
            const int j = juce::jlimit (0, nj - 2, (int) posJ);
            const double t = posJ - j;
            const float* row = g.data() + (size_t) r * (size_t) nj;
            return row[j] + t * (row[j + 1] - row[j]);
        };

        const double posJ = (delayMs - result.minDelayMs) / (result.maxDelayMs - result.minDelayMs) * (nj - 1);
        const double posR = nr > 1 ? rotationDeg / result.rotationStepDeg : 0.0;
        const int r0 = juce::jlimit (0, juce::jmax (0, nr - 2), (int) posR);
        const int r1 = juce::jmin (r0 + 1, nr - 1);
        const double tr = juce::jlimit (0.0, 1.0, posR - r0);

        gainDb = at (r0, posJ) + tr * (at (r1, posJ) - at (r0, posJ));
        return true;
    }

    std::vector<float> trackAlignCurve (const TrackAlignResult& result, double rotationDeg)
    {
        if (result.curvePoints < 2 || result.numRotations < 1)
            return {};
        const int r = juce::jlimit (0, result.numRotations - 1, (int) std::lround (rotationDeg / result.rotationStepDeg));
        const auto* first = result.curves.data() + (size_t) r * (size_t) result.curvePoints;
        return { first, first + result.curvePoints };
    }

    namespace
    {
        // LF statistics of one main-signal variant (one rotation) over all kick windows.
        struct LfStats
        {
            std::vector<double> C, Em;                    // aggregated over windows, by shift j
            std::vector<std::vector<float>> rW, emW;      // per window, by shift j
        };

        struct Geometry
        {
            int lagNeg, lagPos, K, numLags, pre, post, W, mLen;
        };

        LfStats computeLfStats (const Fft& fft, const Geometry& g, const std::vector<int>& onsets,
                                const std::vector<float>& window, const std::vector<std::vector<float>>& scWindowed,
                                const std::vector<float>& mainLF)
        {
            LfStats st;
            st.C.assign ((size_t) g.numLags, 0.0);
            st.Em.assign ((size_t) g.numLags, 0.0);
            st.rW.resize (onsets.size());
            st.emW.resize (onsets.size());

            std::vector<float> m ((size_t) g.mLen), m2 ((size_t) g.mLen), r, r2, A, B;

            for (size_t w = 0; w < onsets.size(); ++w)
            {
                const int mStart = onsets[w] - g.pre - g.lagPos;
                for (int i = 0; i < g.mLen; ++i)
                {
                    const float y = mainLF[(size_t) (mStart + i)];
                    m[(size_t) i] = y;
                    m2[(size_t) i] = y * y;
                }

                crossCorrelate (fft, scWindowed[w].data(), g.W, m.data(), g.mLen, g.numLags, r, A, B);
                crossCorrelate (fft, window.data(), g.W, m2.data(), g.mLen, g.numLags, r2, A, B);
                st.rW[w].resize ((size_t) g.numLags);
                st.emW[w].resize ((size_t) g.numLags);
                for (int j = 0; j < g.numLags; ++j)
                {
                    st.rW[w][(size_t) j] = r[(size_t) (g.K - j)];
                    st.emW[w][(size_t) j] = r2[(size_t) (g.K - j)];
                    st.C[(size_t) j] += st.rW[w][(size_t) j];
                    st.Em[(size_t) j] += st.emW[w][(size_t) j];
                }
            }
            return st;
        }

        struct Choice { int rot; double index; double value; int sign; };
    }

    TrackAlignResult analyzeTrackAlign (const float* main, const float* sidechain, int numSamples,
                                        const TrackAlignAnalysisSettings& settings)
    {
        TrackAlignResult result;
        const double sr = settings.sampleRate;
        result.minDelayMs = settings.minDelayMs;
        result.maxDelayMs = settings.maxDelayMs;

        // ---- levels
        if (toDb (meanSquare (sidechain, numSamples)) < config::analysisMinLevelDb)
        {
            result.status = AnalysisStatus::SidechainSilent;
            return result;
        }
        if (toDb (meanSquare (main, numSamples)) < config::analysisMinLevelDb)
        {
            result.status = AnalysisStatus::MainTooLow;
            return result;
        }

        // ---- geometry
        // Windows are anchored to the kick hits (sidechain). The main signal is
        // read over an extended range so it can be shifted by D in
        // [-lagNeg, +lagPos]: the sum at time u is sc(u) + main(u - D).
        // Shift index j = D + lagNeg (0 .. K). Correlation index k = K - j.
        Geometry g;
        g.lagNeg = (int) std::ceil (std::max (0.0, -settings.minDelayMs) * 0.001 * sr);
        g.lagPos = (int) std::ceil (std::max (0.0, settings.maxDelayMs) * 0.001 * sr);
        g.K = g.lagNeg + g.lagPos;
        g.numLags = g.K + 1;
        g.pre = (int) std::lround (config::windowPreMs * 0.001 * sr);
        g.post = (int) std::lround (config::windowPostMs * 0.001 * sr);
        g.W = g.pre + g.post;
        g.mLen = g.W + g.K;
        result.minDelayMs = -g.lagNeg * 1000.0 / sr;
        result.maxDelayMs =  g.lagPos * 1000.0 / sr;
        result.numShifts = g.numLags;
        const int lagNeg = g.lagNeg, numLags = g.numLags, W = g.W, pre = g.pre;

        int order = 1;
        while ((1 << order) < g.mLen) ++order;
        const Fft fft (order);
        const int bins = fft.size / 2 + 1;

        const auto onsets = detectOnsets (sidechain, numSamples, sr, g.pre + g.lagPos, numSamples - g.post - g.lagNeg - 1);
        result.numOnsets = (int) onsets.size();
        if (result.numOnsets < config::minOnsets)
        {
            result.status = AnalysisStatus::NoKickTransients;
            return result;
        }

        const auto mainLF = bandFilter (main, numSamples, sr, config::analysisBandLowHz, config::analysisBandHighHz);
        const auto scLF   = bandFilter (sidechain, numSamples, sr, config::analysisBandLowHz, config::analysisBandHighHz);

        std::vector<float> window ((size_t) W);
        for (int i = 0; i < W; ++i)
            window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (twoPi * (i + 0.5) / W));

        const size_t numWin = onsets.size();
        std::vector<std::vector<float>> scWindowed (numWin);
        std::vector<double> esW (numWin, 0.0);
        double Es = 0.0;

        std::vector<std::complex<double>> phatSpectrum ((size_t) bins), lfCross ((size_t) bins);
        std::vector<float> A, B;

        for (size_t w = 0; w < numWin; ++w)
        {
            const int start = onsets[w] - pre;
            const int mStart = start - g.lagPos;

            scWindowed[w].resize ((size_t) W);
            double es = 0.0;
            for (int i = 0; i < W; ++i)
            {
                const float x = scLF[(size_t) (start + i)];
                scWindowed[w][(size_t) i] = window[(size_t) i] * x;
                es += (double) window[(size_t) i] * x * x;
            }
            esW[w] = es;
            Es += es;

            // Full-band cross spectrum (GCC-PHAT) and LF cross spectrum (centre frequency)
            for (int pass = 0; pass < 2; ++pass)
            {
                const float* scSrc = pass == 0 ? sidechain : scLF.data();
                const float* mSrc  = pass == 0 ? main : mainLF.data();
                A.assign ((size_t) (2 * fft.size), 0.0f);
                B.assign ((size_t) (2 * fft.size), 0.0f);
                for (int i = 0; i < W; ++i)
                    A[(size_t) i] = window[(size_t) i] * scSrc[start + i];
                for (int i = 0; i < g.mLen; ++i)
                    B[(size_t) i] = mSrc[mStart + i];
                fft.forward (A);
                fft.forward (B);
                auto& target = pass == 0 ? phatSpectrum : lfCross;
                for (int k = 0; k < bins; ++k)
                {
                    const std::complex<double> a (A[(size_t) (2 * k)], A[(size_t) (2 * k + 1)]);
                    const std::complex<double> b (B[(size_t) (2 * k)], B[(size_t) (2 * k + 1)]);
                    target[(size_t) k] += std::conj (a) * b;
                }
            }
        }

        // ---- GCC-PHAT delay estimate
        int phatJ = lagNeg;
        double phatPeakValue = 0.0;
        {
            std::vector<float> P ((size_t) (2 * fft.size), 0.0f);
            const double hiHz = std::min (config::phatHighHz, sr * 0.45);
            for (int k = 0; k < bins; ++k)
            {
                const double hz = k * sr / fft.size;
                const double mag = std::abs (phatSpectrum[(size_t) k]);
                if (hz >= config::phatLowHz && hz <= hiHz && mag > 1.0e-20)
                {
                    P[(size_t) (2 * k)]     = (float) (phatSpectrum[(size_t) k].real() / mag);
                    P[(size_t) (2 * k + 1)] = (float) (phatSpectrum[(size_t) k].imag() / mag);
                }
            }
            fft.inverse (P);

            std::vector<double> rp ((size_t) numLags), absR ((size_t) numLags);
            double meanAbs = 0.0;
            for (int j = 0; j < numLags; ++j)
            {
                rp[(size_t) j] = P[(size_t) (g.K - j)];
                absR[(size_t) j] = std::abs (rp[(size_t) j]);
                meanAbs += absR[(size_t) j];
                if (absR[(size_t) j] > absR[(size_t) phatJ])
                    phatJ = j;
            }
            meanAbs /= numLags;

            const auto pk = refine (absR, phatJ);
            phatPeakValue = rp[(size_t) phatJ];
            result.phatDelayMs = (pk.index - lagNeg) * 1000.0 / sr;
            result.phatSharpness = meanAbs > 0.0 ? absR[(size_t) phatJ] / meanAbs : 0.0;
        }

        // ---- same source? Magnitude-squared coherence after aligning by the PHAT delay.
        {
            const int D = phatJ - lagNeg;
            std::vector<std::complex<double>> sab ((size_t) bins);
            std::vector<double> saa ((size_t) bins, 0.0), sbb ((size_t) bins, 0.0);

            for (size_t w = 0; w < numWin; ++w)
            {
                const int start = onsets[w] - pre;
                A.assign ((size_t) (2 * fft.size), 0.0f);
                B.assign ((size_t) (2 * fft.size), 0.0f);
                for (int i = 0; i < W; ++i)
                {
                    A[(size_t) i] = window[(size_t) i] * sidechain[start + i];
                    B[(size_t) i] = window[(size_t) i] * main[start + i - D];
                }
                fft.forward (A);
                fft.forward (B);
                for (int k = 0; k < bins; ++k)
                {
                    const std::complex<double> a (A[(size_t) (2 * k)], A[(size_t) (2 * k + 1)]);
                    const std::complex<double> b (B[(size_t) (2 * k)], B[(size_t) (2 * k + 1)]);
                    sab[(size_t) k] += std::conj (a) * b;
                    saa[(size_t) k] += std::norm (a);
                    sbb[(size_t) k] += std::norm (b);
                }
            }

            double num = 0.0, den = 0.0;
            const double hiHz = std::min (config::phatHighHz, sr * 0.45);
            for (int k = 0; k < bins; ++k)
            {
                const double hz = k * sr / fft.size;
                if (hz < config::phatLowHz || hz > hiHz || saa[(size_t) k] <= 0.0 || sbb[(size_t) k] <= 0.0)
                    continue;
                const double weight = std::sqrt (saa[(size_t) k] * sbb[(size_t) k]);
                num += weight * std::norm (sab[(size_t) k]) / (saa[(size_t) k] * sbb[(size_t) k]);
                den += weight;
            }
            result.coherence = den > 0.0 ? num / den : 0.0;
            result.sameSource = result.coherence >= config::sameSourceCoherence
                             && result.phatSharpness >= config::sameSourceSharpness;
        }

        // ---- centre frequency of the rotation: strongest common LF component
        {
            int bestK = -1;
            double bestMag = 0.0;
            std::vector<double> mag ((size_t) bins, 0.0);
            for (int k = 0; k < bins; ++k)
            {
                const double hz = k * sr / fft.size;
                mag[(size_t) k] = std::abs (lfCross[(size_t) k]);
                if (hz >= config::analysisBandLowHz && hz <= config::analysisBandHighHz && mag[(size_t) k] > bestMag)
                {
                    bestMag = mag[(size_t) k];
                    bestK = k;
                }
            }
            if (bestK > 0)
            {
                const auto pk = refine (mag, bestK);
                result.rotationHz = juce::jlimit (config::analysisBandLowHz, config::analysisBandHighHz, pk.index * sr / fft.size);
            }
        }

        // ---- LF statistics for every rotation on the grid
        const int numRot = settings.allowRotation && ! result.sameSource
                               ? (int) std::lround (180.0 / config::rotationStepDeg) + 1 : 1;
        result.numRotations = numRot;
        result.rotationStepDeg = config::rotationStepDeg;

        std::vector<LfStats> stats;
        stats.reserve ((size_t) numRot);
        for (int r = 0; r < numRot; ++r)
        {
            auto rotated = mainLF;
            const double deg = r * config::rotationStepDeg;
            if (deg > 0.0)
                applyAllpass (rotated.data(), numSamples, allpassCoefficient (deg, result.rotationHz, sr));
            stats.push_back (computeLfStats (fft, g, onsets, window, scWindowed, rotated));
        }

        // LF sum energy at the kick hits: T(r, D, sign) = Es + Em(r, D) + 2 sign C(r, D)
        // (the Kick+Bass sum the listener hears, spec section 3).
        auto value = [&] (int r, int j, int sign)
        {
            return Es + stats[(size_t) r].Em[(size_t) j] + 2.0 * sign * stats[(size_t) r].C[(size_t) j];
        };
        const double t0 = value (0, lagNeg, +1);
        if (t0 <= 0.0)
        {
            result.status = AnalysisStatus::NoSafeImprovement;
            return result;
        }

        // ---- gain of every setting (for evaluating manual settings) and curves
        result.gainNormalDb.resize ((size_t) (numRot * numLags));
        result.gainInvertedDb.resize ((size_t) (numRot * numLags));
        result.curvePoints = std::min (256, numLags);
        result.curves.resize ((size_t) (numRot * result.curvePoints));
        for (int r = 0; r < numRot; ++r)
        {
            double maxAbs = 1.0e-30;
            for (double v : stats[(size_t) r].C) maxAbs = std::max (maxAbs, std::abs (v));

            for (int j = 0; j < numLags; ++j)
            {
                result.gainNormalDb[(size_t) (r * numLags + j)]   = (float) toDb (std::max (value (r, j, +1), 1.0e-30) / t0);
                result.gainInvertedDb[(size_t) (r * numLags + j)] = (float) toDb (std::max (value (r, j, -1), 1.0e-30) / t0);
            }
            for (int p = 0; p < result.curvePoints; ++p)
            {
                const int j = (int) std::lround ((double) p * (numLags - 1) / std::max (1, result.curvePoints - 1));
                result.curves[(size_t) (r * result.curvePoints + p)] = (float) (stats[(size_t) r].C[(size_t) j] / maxAbs);
            }
        }

        // ---- choose
        Choice chosen { 0, (double) lagNeg, t0, +1 };

        if (result.sameSource)
        {
            // Same sound on both inputs: the physical delay measured by GCC-PHAT is the answer.
            const int sign = phatPeakValue >= 0.0 ? +1 : -1;
            const double idx = lagNeg + result.phatDelayMs * 0.001 * sr;
            chosen = { 0, idx, value (0, juce::jlimit (0, numLags - 1, (int) std::lround (idx)), sign), sign };
        }
        else
        {
            std::vector<Choice> candidates;
            candidates.push_back (chosen);
            std::vector<double> t ((size_t) numLags);
            for (int r = 0; r < numRot - 1 || (r == 0 && numRot == 1); ++r)    // 180 deg = inversion: not a separate candidate
                for (int sign : { +1, -1 })
                {
                    for (int j = 0; j < numLags; ++j)
                        t[(size_t) j] = value (r, j, sign);
                    for (int j = 1; j < numLags - 1; ++j)    // interior maxima only (edges are not real peaks)
                        if (t[(size_t) j] >= t[(size_t) j - 1] && t[(size_t) j] > t[(size_t) j + 1])
                        {
                            const auto p = refine (t, j);
                            candidates.push_back ({ r, p.index, p.value, sign });
                        }
                }

            double bestValue = 0.0;
            for (auto& c : candidates) bestValue = std::max (bestValue, c.value);
            const double bestGainDb = toDb (bestValue / t0);

            // Minimal intervention: among near-best candidates prefer normal polarity,
            // then the smallest change (shift in ms + rotation, 30 deg ~ 1 ms).
            auto cost = [&] (const Choice& c)
            {
                return std::abs (c.index - lagNeg) * 1000.0 / sr + c.rot * config::rotationStepDeg / config::rotationDegPerMs;
            };
            const Choice* pick = nullptr;
            for (auto& c : candidates)
            {
                if (toDb (c.value / t0) < bestGainDb - config::preferSimplerWithinDb)
                    continue;
                if (pick == nullptr
                    || (c.sign > 0 && pick->sign < 0)
                    || (c.sign == pick->sign && cost (c) < cost (*pick)))
                    pick = &c;
            }
            chosen = *pick;
        }

        result.delayMs = (chosen.index - lagNeg) * 1000.0 / sr;
        result.invert = chosen.sign < 0;
        result.rotationDeg = chosen.rot * config::rotationStepDeg;
        result.sumGainDb = toDb (chosen.value / t0);

        // ---- per-hit statistics (for the chosen rotation)
        const auto& st = stats[(size_t) chosen.rot];
        const auto& st0 = stats[0];
        const int jc = juce::jlimit (0, numLags - 1, (int) std::lround (chosen.index));
        int improved = 0;
        std::vector<double> perHit;
        for (size_t w = 0; w < numWin; ++w)
        {
            auto tw = [&] (const LfStats& s, int j, int sign) { return esW[w] + s.emW[w][(size_t) j] + 2.0 * sign * s.rW[w][(size_t) j]; };
            if (tw (st, jc, chosen.sign) > tw (st0, lagNeg, +1))
                ++improved;

            int bestJ = lagNeg;
            double bestT = tw (st, lagNeg, +1);
            for (int j = 0; j < numLags; ++j)
                for (int sign : { +1, -1 })
                    if (tw (st, j, sign) > bestT) { bestT = tw (st, j, sign); bestJ = j; }
            perHit.push_back ((bestJ - lagNeg) * 1000.0 / sr);
        }
        result.consistency = (double) improved / (double) numWin;
        std::sort (perHit.begin(), perHit.end());
        auto quantile = [&] (double q) { return perHit[(size_t) std::lround (q * (double) (perHit.size() - 1))]; };
        result.spreadMs = quantile (0.75) - quantile (0.25);

        // ---- decision
        const bool isBaseline = ! result.invert && result.rotationDeg == 0.0
                             && std::abs (result.delayMs) < config::alreadyAlignedMs;
        if (isBaseline)
        {
            result.status = AnalysisStatus::AlreadyAligned;
            result.delayMs = 0.0;
            result.sumGainDb = 0.0;
        }
        else if (result.sameSource && result.sumGainDb >= 0.0)
            // A measured physical delay between two pickups of the same sound is
            // worth correcting even when the low-end gain is small (comb filtering).
            result.status = result.consistency >= config::minConsistency ? AnalysisStatus::Result
                                                                         : AnalysisStatus::NoStableSolution;
        else if (result.sumGainDb < config::minGainDb)
            result.status = AnalysisStatus::NoSafeImprovement;
        else if (result.consistency < config::minConsistency)
            result.status = AnalysisStatus::NoStableSolution;
        else
            result.status = AnalysisStatus::Result;

        return result;
    }
}
