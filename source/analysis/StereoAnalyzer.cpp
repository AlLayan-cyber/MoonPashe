#include "StereoAnalyzer.h"
#include "../Config.h"

#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <complex>

namespace moonphase
{
    namespace
    {
        using cd = std::complex<double>;
        constexpr double pi = 3.141592653589793;

        double toDb (double x) { return 10.0 * std::log10 (std::max (x, 1.0e-30)); }

        int nextPow2Order (int n)
        {
            int order = 1;
            while ((1 << order) < n) ++order;
            return order;
        }

        // GCC-PHAT between L and R over the whole capture. Returns lag of R vs L (ms,
        // positive = R later) and the peak sharpness (peak / mean within +-maxMs).
        void interChannelDelay (const float* left, const float* right, int n, double sr, double maxMs,
                                double& delayMs, double& sharpness)
        {
            const int order = nextPow2Order (2 * n);
            juce::dsp::FFT fft (order);
            const int size = 1 << order;
            std::vector<float> A ((size_t) (2 * size), 0.0f), B ((size_t) (2 * size), 0.0f);
            std::copy (left, left + n, A.begin());
            std::copy (right, right + n, B.begin());
            fft.performRealOnlyForwardTransform (A.data());
            fft.performRealOnlyForwardTransform (B.data());

            const double hiHz = std::min (16000.0, 0.45 * sr);
            for (int k = 0; k <= size / 2; ++k)
            {
                const double hz = k * sr / size;
                const cd a (A[(size_t) (2 * k)], A[(size_t) (2 * k + 1)]);
                const cd b (B[(size_t) (2 * k)], B[(size_t) (2 * k + 1)]);
                cd p = std::conj (a) * b;
                const double mag = std::abs (p);
                p = (hz >= 100.0 && hz <= hiHz && mag > 1.0e-20) ? p / mag : cd (0.0, 0.0);
                A[(size_t) (2 * k)] = (float) p.real();
                A[(size_t) (2 * k + 1)] = (float) p.imag();
            }
            for (int k = size / 2 + 1; k < size; ++k)
                A[(size_t) (2 * k)] = A[(size_t) (2 * k + 1)] = 0.0f;
            fft.performRealOnlyInverseTransform (A.data());

            const int maxLag = (int) std::ceil (maxMs * 0.001 * sr);
            double best = 0.0, sum = 0.0;
            int bestLag = 0;
            for (int lag = -maxLag; lag <= maxLag; ++lag)
            {
                const double v = std::abs (A[(size_t) ((lag + size) % size)]);
                sum += v;
                if (v > best) { best = v; bestLag = lag; }
            }

            // parabolic refinement
            double frac = 0.0;
            if (std::abs (bestLag) < maxLag)
            {
                const double y0 = std::abs (A[(size_t) ((bestLag - 1 + size) % size)]);
                const double y1 = best;
                const double y2 = std::abs (A[(size_t) ((bestLag + 1 + size) % size)]);
                const double den = y0 - 2.0 * y1 + y2;
                if (std::abs (den) > 1.0e-30)
                    frac = juce::jlimit (-0.5, 0.5, 0.5 * (y0 - y2) / den);
            }

            delayMs = (bestLag + frac) * 1000.0 / sr;
            sharpness = sum > 0.0 ? best / (sum / (2 * maxLag + 1)) : 0.0;
        }
    }

    namespace
    {
        // Third-octave levels of L and R for the timbre check (A7). Welch average with
        // long frames (~0.7 s): close partials (e.g. two bass notes) are resolved, so the
        // level does not depend on their relative phase (which an all-pass changes).
        void fineSpectrum (const float* left, const float* right, int n, double sr, StereoAnalysisResult& result)
        {
            int order = nextPow2Order ((int) (0.7 * sr));
            while ((1 << order) > n && order > 10) --order;
            const int N = 1 << order, hop = N / 2;
            if (n < N) return;

            std::vector<int> lo, hi;
            for (int i = -16; i <= 12; ++i)
            {
                const double fc = 1000.0 * std::pow (2.0, i / 3.0);
                const double a = fc * std::pow (2.0, -1.0 / 6.0), b = fc * std::pow (2.0, 1.0 / 6.0);
                if (b > 0.45 * sr) break;
                const int kLo = std::max (1, (int) std::ceil (a * N / sr));
                const int kHi = std::min (N / 2, (int) std::floor (b * N / sr));
                if (kHi < kLo) continue;
                result.fineHz.push_back (fc);
                lo.push_back (kLo);
                hi.push_back (kHi);
            }

            juce::dsp::FFT fft (order);
            std::vector<float> window ((size_t) N), A ((size_t) (2 * N)), B ((size_t) (2 * N));
            double sumW2 = 0.0;
            for (int i = 0; i < N; ++i)
            {
                window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * (i + 0.5) / N));
                sumW2 += (double) window[(size_t) i] * window[(size_t) i];
            }
            std::vector<double> el (lo.size(), 0.0), er (lo.size(), 0.0);
            const int frames = (n - N) / hop + 1;
            for (int f = 0; f < frames; ++f)
            {
                std::fill (A.begin(), A.end(), 0.0f);
                std::fill (B.begin(), B.end(), 0.0f);
                for (int i = 0; i < N; ++i)
                {
                    A[(size_t) i] = window[(size_t) i] * left[f * hop + i];
                    B[(size_t) i] = window[(size_t) i] * right[f * hop + i];
                }
                fft.performRealOnlyForwardTransform (A.data(), true);
                fft.performRealOnlyForwardTransform (B.data(), true);
                for (size_t fb = 0; fb < lo.size(); ++fb)
                    for (int k = lo[fb]; k <= hi[fb]; ++k)
                    {
                        el[fb] += (double) A[(size_t) (2 * k)] * A[(size_t) (2 * k)] + (double) A[(size_t) (2 * k + 1)] * A[(size_t) (2 * k + 1)];
                        er[fb] += (double) B[(size_t) (2 * k)] * B[(size_t) (2 * k)] + (double) B[(size_t) (2 * k + 1)] * B[(size_t) (2 * k + 1)];
                    }
            }
            const double scale = 2.0 / (N * sumW2) / frames;
            for (size_t fb = 0; fb < lo.size(); ++fb)
            {
                result.fineLDb.push_back (toDb (scale * el[fb]));
                result.fineRDb.push_back (toDb (scale * er[fb]));
            }
        }
    }

    StereoAnalysisResult analyzeStereo (const float* left, const float* right, int numSamples, double sr)
    {
        StereoAnalysisResult result;

        const int order = nextPow2Order ((int) (config::stereoFrameMs * 0.001 * sr));
        const int N = 1 << order;
        const int hop = N / 2;
        if (numSamples < 2 * N)
            return result;

        juce::dsp::FFT fft (order);
        std::vector<float> window ((size_t) N);
        double sumW2 = 0.0;
        for (int i = 0; i < N; ++i)
        {
            window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * (i + 0.5) / N));
            sumW2 += (double) window[(size_t) i] * window[(size_t) i];
        }
        // |X|^2 summed over the positive bins of a band -> mean square of that band
        const double powerToMs = 2.0 / (N * sumW2);

        int bandLo[numStereoBands], bandHi[numStereoBands];
        for (int b = 0; b < numStereoBands; ++b)
        {
            bandLo[b] = std::max (1, (int) std::ceil (stereoBandEdgesHz[(size_t) b] * N / sr));
            bandHi[b] = std::min (N / 2, (int) std::floor (std::min (stereoBandEdgesHz[(size_t) b + 1], 0.49 * sr) * N / sr));
        }

        // log grid for the cross-spectrum (smooth phase-correction fit)
        constexpr int gridPoints = 160;
        const double gridLo = 20.0, gridHi = std::min (20000.0, 0.45 * sr);
        std::vector<int> gridOf ((size_t) (N / 2 + 1), -1);
        for (int k = 1; k <= N / 2; ++k)
        {
            const double hz = k * sr / N;
            if (hz < gridLo || hz > gridHi) continue;
            gridOf[(size_t) k] = std::min (gridPoints - 1, (int) (gridPoints * std::log (hz / gridLo) / std::log (gridHi / gridLo)));
        }
        std::vector<cd> gridCross ((size_t) gridPoints);
        std::vector<double> gridEnergy ((size_t) gridPoints, 0.0), gridHzSum ((size_t) gridPoints, 0.0), gridCount ((size_t) gridPoints, 0.0);

        struct Frame { double ll, rr; cd lr; };
        const int numFrames = (numSamples - N) / hop + 1;
        std::vector<std::array<Frame, numStereoBands>> frames ((size_t) numFrames);
        std::vector<float> A ((size_t) (2 * N)), B ((size_t) (2 * N));
        double totLL = 0.0, totRR = 0.0;
        cd totLR;

        for (int f = 0; f < numFrames; ++f)
        {
            std::fill (A.begin(), A.end(), 0.0f);
            std::fill (B.begin(), B.end(), 0.0f);
            for (int i = 0; i < N; ++i)
            {
                A[(size_t) i] = window[(size_t) i] * left[f * hop + i];
                B[(size_t) i] = window[(size_t) i] * right[f * hop + i];
            }
            fft.performRealOnlyForwardTransform (A.data(), true);
            fft.performRealOnlyForwardTransform (B.data(), true);

            for (int k = 1; k <= N / 2; ++k)
            {
                const int g = gridOf[(size_t) k];
                if (g < 0) continue;
                const cd l (A[(size_t) (2 * k)], A[(size_t) (2 * k + 1)]);
                const cd r (B[(size_t) (2 * k)], B[(size_t) (2 * k + 1)]);
                gridCross[(size_t) g] += l * std::conj (r);
                gridEnergy[(size_t) g] += std::norm (l) + std::norm (r);
                if (f == 0) { gridHzSum[(size_t) g] += k * sr / N; gridCount[(size_t) g] += 1.0; }
            }

            for (int b = 0; b < numStereoBands; ++b)
            {
                Frame fr { 0.0, 0.0, cd() };
                for (int k = bandLo[b]; k <= bandHi[b]; ++k)
                {
                    const cd l (A[(size_t) (2 * k)], A[(size_t) (2 * k + 1)]);
                    const cd r (B[(size_t) (2 * k)], B[(size_t) (2 * k + 1)]);
                    fr.ll += std::norm (l);
                    fr.rr += std::norm (r);
                    fr.lr += l * std::conj (r);
                }
                frames[(size_t) f][(size_t) b] = fr;
                totLL += fr.ll;
                totRR += fr.rr;
                totLR += fr.lr;
            }
        }

        const double overallMs = powerToMs * (totLL + totRR) * 0.5 / numFrames;
        if (toDb (overallMs) < config::stereoMinLevelDb)
        {
            result.silent = true;
            return result;
        }
        result.valid = true;
        fineSpectrum (left, right, numSamples, sr, result);

        for (int g = 0; g < gridPoints; ++g)
        {
            if (gridCount[(size_t) g] <= 0.0) continue;
            const double hz = gridHzSum[(size_t) g] / gridCount[(size_t) g];
            int band = 0;
            while (band < numStereoBands - 1 && hz >= stereoBandEdgesHz[(size_t) band + 1]) ++band;
            result.crossHz.push_back (hz);
            result.cross.push_back (gridCross[(size_t) g] * (powerToMs / numFrames));
            result.crossEnergy.push_back (gridEnergy[(size_t) g] * (powerToMs / numFrames));
            result.crossBand.push_back (band);
        }

        // ---- overall meters
        const double totE = totLL + totRR;
        result.correlation = totLL > 0.0 && totRR > 0.0 ? totLR.real() / std::sqrt (totLL * totRR) : 0.0;
        result.monoShare = juce::jlimit (0.0, 1.0, (totE + 2.0 * totLR.real()) / (2.0 * totE));
        result.widthPercent = 200.0 * (1.0 - result.monoShare);
        result.msBalanceDb = toDb (result.monoShare / std::max (1.0e-12, 1.0 - result.monoShare));

        // ---- inter-channel delay
        interChannelDelay (left, right, numSamples, sr, config::stereoMaxInterChannelDelayMs,
                           result.interChannelDelayMs, result.interChannelSharpness);
        result.interChannelDelay = result.interChannelSharpness >= config::stereoDelaySharpness
                                && std::abs (result.interChannelDelayMs) >= config::stereoMinInterChannelDelayMs;

        // ---- per band
        const double hopSec = hop / sr, frameSec = N / sr;
        for (int b = 0; b < numStereoBands; ++b)
        {
            auto& out = result.bands[(size_t) b];

            double maxFrameDb = -300.0;
            for (auto& fr : frames)
                maxFrameDb = std::max (maxFrameDb, toDb (powerToMs * 0.5 * (fr[(size_t) b].ll + fr[(size_t) b].rr)));

            double sLL = 0.0, sRR = 0.0, sE = 0.0, sIccE = 0.0, sAbsLR = 0.0, sProblemE = 0.0, sumMs = 0.0;
            cd sLR;
            int active = 0;
            std::vector<bool> problem ((size_t) numFrames, false);
            std::vector<bool> activeFrame ((size_t) numFrames, false);

            // A narrow band has few FFT bins per frame, and a coherence estimate from
            // few bins is biased high (independent noise reads ~0.5 with 5 bins). The
            // per-frame decision therefore uses a centred run of frames holding at
            // least stereoMinCoherenceBins bins in total.
            const int bins = bandHi[b] - bandLo[b] + 1;
            const int span = std::max (1, (int) std::ceil (config::stereoMinCoherenceBins / std::max (1, bins)));
            const int halfSpan = span / 2;

            for (int f = 0; f < numFrames; ++f)
            {
                const auto& fr = frames[(size_t) f][(size_t) b];
                const double e = fr.ll + fr.rr;
                const double db = toDb (powerToMs * 0.5 * e);
                sumMs += powerToMs * 0.5 * e;
                if (db < config::stereoMinLevelDb || db < maxFrameDb - config::stereoFrameRangeDb)
                    continue;

                ++active;
                double wll = 0.0, wrr = 0.0;
                cd wlr;
                for (int g = std::max (0, f - halfSpan); g <= std::min (numFrames - 1, f - halfSpan + span - 1); ++g)
                {
                    const auto& fg = frames[(size_t) g][(size_t) b];
                    wll += fg.ll; wrr += fg.rr; wlr += fg.lr;
                }
                const double icc = (wll > 0.0 && wrr > 0.0) ? std::abs (wlr) / std::sqrt (wll * wrr) : 0.0;
                const double ipd = std::abs (std::arg (wlr)) * 180.0 / pi;
                sLL += fr.ll; sRR += fr.rr; sLR += fr.lr; sE += e; sIccE += icc * e; sAbsLR += std::abs (fr.lr);

                if (icc >= config::stereoCoherentIcc && ipd >= config::stereoProblemPhaseDeg)
                {
                    // the whole run of frames behind this decision carries the problem
                    // (otherwise a multi-frame run would shrink a problem segment at its edges)
                    for (int g = std::max (0, f - halfSpan); g <= std::min (numFrames - 1, f - halfSpan + span - 1); ++g)
                        problem[(size_t) g] = true;
                }
                activeFrame[(size_t) f] = true;
            }

            for (int f = 0; f < numFrames; ++f)
                if (problem[(size_t) f] && activeFrame[(size_t) f])
                    sProblemE += frames[(size_t) f][(size_t) b].ll + frames[(size_t) f][(size_t) b].rr;
                else
                    problem[(size_t) f] = false;

            out.energyDb = toDb (sumMs / numFrames);
            if (active == 0 || out.energyDb < config::stereoMinLevelDb)
            {
                out.cls = BandClass::NoSignal;
                continue;
            }

            out.coherence = sIccE / sE;
            out.correlation = sLL > 0.0 && sRR > 0.0 ? sLR.real() / std::sqrt (sLL * sRR) : 0.0;
            out.phaseDiffDeg = std::arg (sLR) * 180.0 / pi;
            out.phaseStability = sAbsLR > 0.0 ? std::abs (sLR) / sAbsLR : 0.0;
            out.levelDiffDb = toDb (sLL) - toDb (sRR);
            out.monoShare = juce::jlimit (0.0, 1.0, (sE + 2.0 * sLR.real()) / (2.0 * sE));
            out.problemShare = sProblemE / sE;

            // merge problem frames into time segments (A: time localisation)
            for (int f = 0; f < numFrames;)
            {
                if (! problem[(size_t) f]) { ++f; continue; }
                int g = f;
                while (g + 1 < numFrames && problem[(size_t) g + 1]) ++g;
                if (g - f + 1 >= 2 && out.problemSegments.size() < 16)
                    out.problemSegments.push_back ({ f * hopSec, g * hopSec + frameSec });
                f = g + 1;
            }

            const double centreHz = std::sqrt (stereoBandEdgesHz[(size_t) b] * stereoBandEdgesHz[(size_t) b + 1]);
            const double delayPhaseDeg = 360.0 * centreHz * std::abs (result.interChannelDelayMs) * 0.001;

            if (result.interChannelDelay && delayPhaseDeg >= config::stereoProblemPhaseDeg * 0.5
                && (out.monoShare < config::stereoDelayMonoShare || out.problemShare >= config::stereoPartialShare))
                out.cls = BandClass::InterChannelDelay;
            else if (out.problemShare >= config::stereoProblemShare
                     && std::abs (out.phaseDiffDeg) >= config::stereoPolarityDeg)
                out.cls = BandClass::Polarity;
            else if (out.problemShare >= config::stereoProblemShare)
                out.cls = BandClass::PhaseProblem;
            else if (out.problemShare >= config::stereoPartialShare)
                out.cls = BandClass::ProblemInParts;
            else if (out.coherence < config::stereoWideIcc)
                out.cls = BandClass::Wide;
            else
                out.cls = BandClass::Ok;

            if (out.cls == BandClass::InterChannelDelay || out.cls == BandClass::Polarity
                || out.cls == BandClass::PhaseProblem || out.cls == BandClass::ProblemInParts)
                ++result.problemBands;
        }

        return result;
    }
}
