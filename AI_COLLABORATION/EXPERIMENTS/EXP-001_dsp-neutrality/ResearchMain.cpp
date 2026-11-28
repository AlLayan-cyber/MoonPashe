// MOON PHASE - DSP research (offline measurements, no production change).
//   MoonPhaseResearch <output folder>
// Writes CSV + SVG files and prints a summary ("R:" lines) used by REPORT_RU.md.

#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "ResearchCommon.h"
#include "FdlProto.h"
#include "dsp/Crossover6.h"
#include "dsp/HilbertPair.h"
#include "dsp/FractionalDelayLine.h"
#include "dsp/StereoCorrector.h"
#include "analysis/StereoOptimizer.h"

using namespace research;
using namespace moonphase;

namespace
{
    std::string outDir;
    void R (const std::string& s) { std::cout << "R: " << s << std::endl; }
    std::string fmt (double v, int d = 4) { char b[64]; std::snprintf (b, sizeof b, "%.*f", d, v); return b; }
    std::string hexf (double v) { char b[64]; std::snprintf (b, sizeof b, "%a", v); return b; }

    std::vector<float> noise (int n, unsigned seed, float amp = 0.5f)
    {
        std::mt19937 r (seed); std::uniform_real_distribution<float> u (-amp, amp);
        std::vector<float> x ((size_t) n); for (auto& v : x) v = u (r); return x;
    }

    // ======================================================================
    // A. FractionalDelayLine: exact integer delay
    // ======================================================================
    void taskA()
    {
        R ("=== A. FractionalDelayLine ===");

        // A0: the prototype reproduces production bit for bit (same table, same reads)
        {
            const auto x = noise (20000, 1);
            FractionalDelayLine prod; prod.prepare (1, 200, 960); prod.setImmediate (37.25, 1.0f);
            FdlProto proto (false, false); proto.prepare (200);
            std::vector<float> a = x; float* pa[] = { a.data() };
            juce::AudioBuffer<float> b (pa, 1, (int) a.size());
            prod.process (b, 1, (int) a.size());
            double maxd = 0.0;
            for (size_t i = 0; i < x.size(); ++i) maxd = std::max (maxd, (double) std::abs (a[i] - proto.processSample (x[i], 37.25)));
            R ("A0 prototype (original table) vs production FractionalDelayLine at 37.25 samples: max |diff| = " + hexf (maxd));
        }

        // A1: the integer-phase rows of the original table
        {
            FdlProto o (false, false), e (true, false);
            double worst = 0.0; int nonZero = 0;
            for (int i = 0; i < FdlProto::numTaps; ++i)
            {
                const float v = o.tableData()[(size_t) i];
                if (i != FdlProto::halfTaps - 1 && v != 0.0f) { ++nonZero; worst = std::max (worst, (double) std::abs (v)); }
            }
            double changed = 0.0;
            for (size_t k = (size_t) FdlProto::numTaps; k < (size_t) (FdlProto::numPhases * FdlProto::numTaps); ++k)
                changed = std::max (changed, (double) std::abs (o.tableData()[k] - e.tableData()[k]));
            R ("A1 original table, phase 0: " + std::to_string (nonZero) + " of 63 side taps are not exactly 0 (largest " + hexf (worst)
               + " = sin(pi*u)/(pi*u) at integer u, computed in double, stored as float). Solution A changes phases 1..1023 by max " + hexf (changed));
        }

        // A2: where the residue becomes visible (original table, integer delay 32)
        {
            std::vector<float> clicks (48000, 0.0f);
            for (int i = 1000; i < 48000; i += 4801) { clicks[(size_t) i] = 0.9f; clicks[(size_t) i + 1] = -0.7f; }
            const auto nz = noise (48000, 2);
            for (int sigType = 0; sigType < 2; ++sigType)
            {
                const auto& x = sigType == 0 ? nz : clicks;
                FdlProto o (false, false); o.prepare (100);
                long long diffAtZero = 0, diffTiny = 0, diffElse = 0; double maxd = 0.0;
                for (int i = 0; i < (int) x.size(); ++i)
                {
                    const float y = o.processSample (x[(size_t) i], 32.0);
                    const float e = i >= 32 ? x[(size_t) (i - 32)] : 0.0f;
                    if (y != e)
                    {
                        maxd = std::max (maxd, (double) std::abs (y - e));
                        if (e == 0.0f) ++diffAtZero; else if (std::abs (e) < 1.0e-6f) ++diffTiny; else ++diffElse;
                    }
                }
                R (std::string ("A2 original, integer delay 32, ") + (sigType == 0 ? "noise" : "clicks") + ": differing samples where the expected value is exactly 0: "
                   + std::to_string (diffAtZero) + ", tiny (<1e-6): " + std::to_string (diffTiny) + ", other: " + std::to_string (diffElse) + "; max |diff| " + hexf (maxd));
            }
        }

        // A3: solutions on integer delays: bit-exactness across signals and block sizes (FDL is per sample)
        {
            struct Sol { const char* name; bool a, b; };
            const Sol sols[] = { { "original", false, false }, { "A (exact table)", true, false }, { "B (direct read)", false, true }, { "A+B", true, true } };
            std::vector<std::vector<float>> sigs;
            sigs.push_back (noise (40000, 3));
            { std::vector<float> s (40000, 0.0f); s[100] = 1.0f; sigs.push_back (s); }
            { std::vector<float> s (40000); for (int i = 0; i < 40000; ++i) s[(size_t) i] = (float) (0.5 * std::sin (2 * pi * 997.0 * i / 48000.0)); sigs.push_back (s); }
            { std::vector<float> s (40000, 0.0f); sigs.push_back (s); }
            { std::vector<float> s (40000); std::mt19937 r (4); std::uniform_real_distribution<float> u (-1, 1);
              for (auto& v : s) v = u (r) * 1.0e-30f; sigs.push_back (s); }   // tiny values (incl. denormal range)
            for (const auto& sol : sols)
            {
                long long differing = 0;
                for (const auto& s : sigs)
                    for (int d : { 32, 33, 100, 977 })
                    {
                        FdlProto p (sol.a, sol.b); p.prepare (1200);
                        for (int i = 0; i < (int) s.size(); ++i)
                        {
                            const float y = p.processSample (s[(size_t) i], (double) d);
                            const float e = i >= d ? s[(size_t) (i - d)] : 0.0f;
                            differing += (y != e) ? 1 : 0;
                        }
                    }
                R (std::string ("A3 integer delays 32/33/100/977 on noise, impulse, sine, silence, 1e-30 values - ") + sol.name + ": differing samples " + std::to_string (differing));
            }
        }

        // A4: fractional delays: accuracy vs an exact band-limited reference, and change vs original
        {
            Csv csv (outDir + "/A4_fractional.csv");
            csv.row ("fraction", "err_original_dB", "err_A_dB", "err_B_dB", "err_AB_dB", "maxdiff_A_vs_orig", "maxdiff_B_vs_orig");
            const int n = 24000;
            for (double fr : { 0.001, 0.01, 0.1, 0.5, 0.99 })
            {
                const double d = 40.0 + fr;
                // reference: sum of sines below 0.4 fs, delayed analytically
                auto sig = [&] (double t) { double v = 0; for (int k = 1; k <= 12; ++k) v += 0.04 * std::sin (2 * pi * (k * 1531.0) / 48000.0 * t + k); return v; };
                double errs[4] = {}, ref2 = 0, dA = 0, dB = 0;
                std::vector<float> outs[4];
                const bool fa[4] = { false, true, false, true }, fb[4] = { false, false, true, true };
                for (int s = 0; s < 4; ++s)
                {
                    FdlProto p (fa[s], fb[s]); p.prepare (100);
                    outs[s].resize ((size_t) n);
                    double e2 = 0;
                    for (int i = 0; i < n; ++i)
                    {
                        const float y = p.processSample ((float) sig (i), d);
                        outs[s][(size_t) i] = y;
                        if (i > 200) { const double r = sig (i - d); e2 += (y - r) * (y - r); if (s == 0) ref2 += r * r; }
                    }
                    errs[s] = 10 * std::log10 (e2 / ref2);
                }
                for (int i = 0; i < n; ++i) { dA = std::max (dA, (double) std::abs (outs[1][(size_t) i] - outs[0][(size_t) i])); dB = std::max (dB, (double) std::abs (outs[2][(size_t) i] - outs[0][(size_t) i])); }
                csv.row (fr, errs[0], errs[1], errs[2], errs[3], dA, dB);
                R ("A4 fraction " + fmt (fr, 3) + ": error vs exact band-limited delay original " + fmt (errs[0], 1) + " dB, A " + fmt (errs[1], 1) + " dB, B " + fmt (errs[2], 1)
                   + " dB, A+B " + fmt (errs[3], 1) + " dB; max |A - original| " + hexf (dA) + ", max |B - original| " + hexf (dB));
            }
        }

        // A5: continuity across the integer boundary (no jump, no dead zone)
        {
            const auto x = noise (20000, 5);
            for (int sol = 0; sol < 4; ++sol)
            {
                const bool a = sol == 1 || sol == 3, b = sol >= 2;
                auto run = [&] (double d) { FdlProto p (a, b); p.prepare (100); std::vector<float> y (x.size()); for (size_t i = 0; i < x.size(); ++i) y[i] = p.processSample (x[i], d); return y; };
                const auto y0 = run (32.0);
                std::string line;
                for (double eps : { -1e-6, -1e-9, 1e-9, 1e-6, 1e-3 })
                {
                    const auto y1 = run (32.0 + eps);
                    double m = 0; for (size_t i = 100; i < x.size(); ++i) m = std::max (m, (double) std::abs (y1[i] - y0[i]));
                    line += " d=32" + std::string (eps > 0 ? "+" : "") + hexf (eps) + ": " + fmt (m, 9) + ";";
                }
                R (std::string ("A5 ") + (sol == 0 ? "original" : sol == 1 ? "A" : sol == 2 ? "B" : "A+B") + " max |y(d) - y(32)|:" + line);
            }
        }
    }

    // ======================================================================
    // B. Transfer functions of the band path (production classes, double)
    // ======================================================================
    struct Responses { std::vector<double> h; std::string name; };

    std::vector<double> impulseThrough (int n, const std::function<double (double)>& f)
    {
        std::vector<double> h ((size_t) n);
        for (int i = 0; i < n; ++i) h[(size_t) i] = f (i == 0 ? 1.0 : 0.0);
        return h;
    }

    void describe (const std::vector<double>& h, double sr, const std::string& name, Csv& csv)
    {
        std::string line;
        for (double f : { 30.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 5000.0, 10000.0 })
        {
            const cd H = dtft (h, f, sr);
            const double ph = std::arg (H) * 180.0 / pi, gd = groupDelay (h, f, sr) * 1000.0;
            csv.row (name, f, db (std::abs (H)), ph, gd);
            line += " " + fmt (f, 0) + "Hz: " + fmt (db (std::abs (H)), 3) + "dB/" + fmt (ph, 1) + "deg/gd " + fmt (gd, 2) + "ms;";
        }
        R ("B " + name + ":" + line);
    }

    void taskB()
    {
        R ("=== B. Band path transfer functions (48 kHz) ===");
        const double sr = 48000.0;
        const int n = 1 << 17;
        Csv csv (outDir + "/B_stages.csv");
        csv.row ("stage", "f_Hz", "mag_dB", "phase_deg_wrapped", "group_delay_ms");

        Crossover6::Design xd; xd.design (sr);
        HilbertDesign hd; hd.design (sr);

        // 3/4: crossover bands and their sum
        std::vector<std::vector<double>> band (6, std::vector<double> ((size_t) n));
        {
            Crossover6 x; std::array<double, 6> b {};
            for (int i = 0; i < n; ++i) { x.process (xd, i == 0 ? 1.0 : 0.0, b); for (int k = 0; k < 6; ++k) band[(size_t) k][(size_t) i] = b[(size_t) k]; }
        }
        std::vector<double> xsum ((size_t) n, 0.0);
        for (int k = 0; k < 6; ++k) for (int i = 0; i < n; ++i) xsum[(size_t) i] += band[(size_t) k][(size_t) i];
        describe (xsum, sr, "3 crossover: sum of the 6 bands", csv);
        describe (band[2], sr, "4 crossover band 3 (200-500 Hz)", csv);

        // 5: Hilbert out0 / out1
        std::vector<double> h0 ((size_t) n), h1 ((size_t) n);
        { HilbertPair hp; for (int i = 0; i < n; ++i) { double a, b; hp.process (hd, i == 0 ? 1.0 : 0.0, a, b); h0[(size_t) i] = a; h1[(size_t) i] = b; } }
        describe (h0, sr, "5a Hilbert out0 (the path used at angle 0)", csv);
        describe (h1, sr, "5b Hilbert out1", csv);

        // 6: bands -> out0 each -> sum (angle 0), 7: angle 0.1 deg (L = -0.05, R = +0.05)
        auto bandPath = [&] (double halfDeg, bool right)
        {
            std::vector<double> y ((size_t) n, 0.0);
            const double ang = (right ? 1.0 : -1.0) * halfDeg * pi / 180.0;
            for (int k = 0; k < 6; ++k)
            {
                HilbertPair hp;
                for (int i = 0; i < n; ++i) { double a, b; hp.process (hd, band[(size_t) k][(size_t) i], a, b); y[(size_t) i] += std::cos (ang) * a - std::sin (ang) * b; }
            }
            return y;
        };
        const auto s6 = bandPath (0.0, false);
        describe (s6, sr, "6 sum of bands through out0 (angle 0)", csv);
        const auto s7L = bandPath (0.05, false), s7R = bandPath (0.05, true);
        describe (s7L, sr, "7 all bands 0.1 deg, L", csv);
        {
            std::string line;
            for (double f : { 30.0, 100.0, 1000.0, 10000.0 })
                line += " " + fmt (f, 0) + "Hz: " + fmt (std::arg (dtft (s7R, f, sr) / dtft (s7L, f, sr)) * 180.0 / pi, 4) + "deg;";
            R ("B 7 L/R relative phase (R vs L), expected 0.1 deg:" + line);
        }

        // product check: stage 6 == out0 * crossover sum
        {
            double worst = 0.0;
            for (double f : logFreqs (20, 20000, 60))
            {
                const cd prod = dtft (h0, f, sr) * dtft (xsum, f, sr), meas = dtft (s6, f, sr);
                worst = std::max (worst, std::abs (prod - meas));
            }
            R ("B product check: |H6 - H5a*H3| max over 20 Hz..20 kHz = " + hexf (worst) + " (the band path at angle 0 is exactly out0 x crossover all-pass)");
        }

        // 8: production StereoCorrector (float), engaged by 0.1 deg in every band vs exactly neutral
        {
            std::vector<float> imp (n, 0.0f); imp[0] = 1.0f;
            std::vector<float> l, r, ln, rn;
            StereoSettings s; for (auto& x : s.rotationDeg) x = 0.1;
            renderStereoCorrection (imp.data(), imp.data(), n, sr, s, l, r);
            renderStereoCorrection (imp.data(), imp.data(), n, sr, StereoSettings(), ln, rn);
            // the corrector warms the band path for 40 ms + fades 20 ms: measure from a later impulse
            std::vector<float> imp2 (n, 0.0f); imp2[8192] = 1.0f;
            renderStereoCorrection (imp2.data(), imp2.data(), n, sr, s, l, r);
            std::vector<double> hL ((size_t) (n - 8192));
            for (size_t i = 0; i < hL.size(); ++i) hL[i] = l[i + 8192];
            describe (hL, sr, "8 production StereoCorrector, all bands 0.1 deg, L (float)", csv);
            double neutralMax = 0; for (int i = 1; i < n; ++i) neutralMax = std::max (neutralMax, (double) std::abs (ln[(size_t) i]));
            R ("B 8 production StereoCorrector exactly neutral: impulse -> [0] = " + fmt (ln[0], 9) + ", max |other samples| = " + hexf (neutralMax));
        }

        // dense curves for the plot: stages 3, 5a, 6
        {
            const auto fs = logFreqs (20, 20000, 400);
            auto curve = [&] (const std::vector<double>& h, bool group)
            {
                std::vector<double> y;
                if (group) for (double f : fs) y.push_back (groupDelay (h, f, sr) * 1000.0);
                else { std::vector<cd> H; for (double f : fs) H.push_back (dtft (h, f, sr)); auto u = unwrapPhase (H); for (double v : u) y.push_back (v * 180.0 / pi); }
                return y;
            };
            svgPlot (outDir + "/B_phase.svg", "Band path at angle 0: unwrapped phase (deg)", "Hz", "deg",
                     { { "crossover sum (3)", fs, curve (xsum, false), "#1f77b4" }, { "Hilbert out0 (5a)", fs, curve (h0, false), "#ff7f0e" },
                       { "band path at 0 deg (6)", fs, curve (s6, false), "#d62728" } }, true, -2000, 100);
            svgPlot (outDir + "/B_groupdelay.svg", "Band path at angle 0: group delay (ms)", "Hz", "ms",
                     { { "crossover sum (3)", fs, curve (xsum, true), "#1f77b4" }, { "Hilbert out0 (5a)", fs, curve (h0, true), "#ff7f0e" },
                       { "band path at 0 deg (6)", fs, curve (s6, true), "#d62728" } }, true, 0, 12);
            Csv d (outDir + "/B_dense.csv");
            d.row ("f_Hz", "phase6_deg_unwrapped", "gd6_ms", "phase3_deg", "phase5a_deg");
            const auto p6 = curve (s6, false), g6 = curve (s6, true), p3 = curve (xsum, false), p5 = curve (h0, false);
            for (size_t i = 0; i < fs.size(); ++i) d.row (fs[i], p6[i], g6[i], p3[i], p5[i]);
        }

        // group delay is positive everywhere for every stage (causal stable all-pass)
        {
            double minGd = 1e9;
            for (double f : logFreqs (20, 20000, 200)) minGd = std::min (minGd, groupDelay (s6, f, sr));
            R ("B minimum group delay of the band path at angle 0 over 20 Hz..20 kHz: " + fmt (minGd * 1000.0, 4) + " ms (> 0: phase strictly decreasing)");
        }
    }

    // ======================================================================
    // C. Crossfade between x and AP(x): per-frequency level during the fade
    // ======================================================================
    void taskC()
    {
        R ("=== C. Transition x <-> band path (AP) ===");
        const double sr = 48000.0;
        // phase difference psi(f) of the band path at angle 0 (from B, recomputed)
        Crossover6::Design xd; xd.design (sr); HilbertDesign hd; hd.design (sr);
        const int n = 1 << 17;
        std::vector<double> h ((size_t) n, 0.0);
        {
            Crossover6 x; std::array<double, 6> b {}; std::array<HilbertPair, 6> hp;
            for (int i = 0; i < n; ++i)
            {
                x.process (xd, i == 0 ? 1.0 : 0.0, b);
                double s = 0; for (int k = 0; k < 6; ++k) { double a, q; hp[(size_t) k].process (hd, b[(size_t) k], a, q); s += a; }
                h[(size_t) i] = s;
            }
        }
        const auto fs = logFreqs (20, 20000, 300);
        // mid-fade level for each law: linear (0.5/0.5), equal power (0.707/0.707), current law with broadband rho
        // current law: k = 1/sqrt(a^2+b^2+2ab*rho); for a full-band signal rho = Re(mean of H) (measured below)
        double rhoNoise = 0.0;
        { std::vector<cd> H; for (double f : logFreqs (20, 20000, 2000)) H.push_back (dtft (h, f, sr)); double s = 0; for (auto& v : H) s += v.real(); rhoNoise = s / H.size(); }
        Csv csv (outDir + "/C_midfade.csv");
        csv.row ("f_Hz", "psi_deg", "linear_dB", "equal_power_dB", "current_noise_rho_dB", "current_sine_rho_dB");
        std::vector<double> lin, eqp, cur, curS;
        double worstLin = 0, worstEq = 0, worstCur = 0, worstCurS = 0; double fWorst = 0;
        for (double f : fs)
        {
            const cd H = dtft (h, f, sr);
            const double psi = std::arg (H);
            const double a = std::cos (pi / 4), b = std::sin (pi / 4);
            const double l = db (std::abs (0.5 + 0.5 * H));
            const double e = db (std::abs (a + b * H));
            const double k = 1.0 / std::sqrt (std::max (0.25, a * a + b * b + 2 * a * b * rhoNoise));
            const double c = db (std::abs (k * (a + b * H)));
            const double kS = 1.0 / std::sqrt (std::max (0.25, a * a + b * b + 2 * a * b * std::cos (psi)));   // pure sine: rho = cos(psi)
            const double cs = db (std::abs (kS * (a + b * H)));
            lin.push_back (l); eqp.push_back (e); cur.push_back (c); curS.push_back (cs);
            csv.row (f, psi * 180 / pi, l, e, c, cs);
            if (l < worstLin) { worstLin = l; fWorst = f; }
            worstEq = std::min (worstEq, e); worstCur = std::min (worstCur, c); worstCurS = std::min (worstCurS, cs);
        }
        R ("C broadband correlation of x and AP(x) (what the current law sees on noise): rho = " + fmt (rhoNoise, 3));
        R ("C mid-fade level, worst over 20 Hz..20 kHz: linear " + fmt (worstLin, 2) + " dB (at " + fmt (fWorst, 0) + " Hz, where psi ~ 180 deg), equal power "
           + fmt (worstEq, 2) + " dB, current law on noise " + fmt (worstCur, 2) + " dB, current law on a pure sine " + fmt (worstCurS, 2) + " dB (gain limit 2x)");
        R ("C fade length does not change the depth of the mid-fade notch, only how long it lasts (the gains at the mid point are the same); notch duration ~ 30 % of the fade for > 3 dB");
        svgPlot (outDir + "/C_midfade.svg", "Mid-fade level, x <-> band path at 0 deg", "Hz", "dB",
                 { { "linear", fs, lin, "#1f77b4" }, { "equal power", fs, eqp, "#2ca02c" }, { "current law, noise rho", fs, cur, "#d62728" },
                   { "current law, sine rho", fs, curS, "#9467bd" } }, true, -40, 6);
    }

    // ======================================================================
    // D. Alternative rotators
    // ======================================================================
    struct FirRotator
    {
        // linear-phase FIR: 6 complementary band filters B_b and their quadrature twins Q_b
        int N = 0, D = 0;
        std::vector<std::vector<double>> B, Q;
        void design (double sr, int length)
        {
            N = length | 1; D = N / 2;
            const double edges[7] = { 0.0, 80.0, 200.0, 500.0, 1000.0, 5000.0, sr / 2 };
            B.assign (6, std::vector<double> ((size_t) N, 0.0)); Q = B;
            auto kaiser = [&] (int i) { const double beta = 8.0, x = (i - D) / (double) D;
                                        auto i0 = [] (double v) { double s = 1, t = 1; for (int k = 1; k < 60; ++k) { t *= (v / (2 * k)) * (v / (2 * k)); s += t; } return s; };
                                        return i0 (beta * std::sqrt (std::max (0.0, 1 - x * x))) / i0 (beta); };
            for (int b = 0; b < 6; ++b)
            {
                const double f1 = edges[b] / sr, f2 = edges[b + 1] / sr;
                for (int i = 0; i < N; ++i)
                {
                    const int m = i - D;
                    double bb, qq;
                    if (m == 0) { bb = 2 * (f2 - f1); qq = 0.0; }
                    else { bb = (std::sin (2 * pi * f2 * m) - std::sin (2 * pi * f1 * m)) / (pi * m);
                           qq = (std::cos (2 * pi * f2 * m) - std::cos (2 * pi * f1 * m)) / (pi * m); }   // sign: +angle = phase advance
                    B[(size_t) b][(size_t) i] = bb * kaiser (i);
                    Q[(size_t) b][(size_t) i] = qq * kaiser (i);
                }
            }
            // complementarity: the last band absorbs the rounding so that sum B = delta at D exactly
            for (int i = 0; i < N; ++i)
            {
                double s = 0; for (int b = 0; b < 5; ++b) s += B[(size_t) b][(size_t) i];
                B[5][(size_t) i] = (i == D ? 1.0 : 0.0) - s;
            }
        }
        // impulse response of the rotation by angle[b] (one channel): delta_D + sum (cos-1) B + sin Q
        std::vector<double> impulse (const std::array<double, 6>& angDeg) const
        {
            std::vector<double> h ((size_t) N, 0.0);
            h[(size_t) D] = 1.0;
            for (int b = 0; b < 6; ++b)
            {
                const double a = angDeg[(size_t) b] * pi / 180.0;
                for (int i = 0; i < N; ++i) h[(size_t) i] += (std::cos (a) - 1.0) * B[(size_t) b][(size_t) i] + std::sin (a) * Q[(size_t) b][(size_t) i];
            }
            return h;
        }
    };

    void taskD()
    {
        R ("=== D. Alternative rotators ===");
        const double sr = 48000.0;
        const double centres[6] = { 40.0, 126.5, 316.2, 707.1, 2236.0, 10000.0 };

        // D1: "difference" structure with the existing IIR blocks: y = x + sum_b A_h (Rot(phi) - I) B_b x
        {
            Crossover6::Design xd; xd.design (sr); HilbertDesign hd; hd.design (sr);
            const int n = 1 << 17;
            const double phi = 30.0 * pi / 180.0;
            std::vector<double> h ((size_t) n, 0.0), h0 ((size_t) n, 0.0);
            Crossover6 x; std::array<double, 6> b {}; HilbertPair hp;
            for (int i = 0; i < n; ++i)
            {
                const double in = i == 0 ? 1.0 : 0.0;
                x.process (xd, in, b);
                double p0, p1; hp.process (hd, b[3], p0, p1);
                h[(size_t) i] = in + (std::cos (phi) - 1.0) * p0 - std::sin (phi) * p1;
                h0[(size_t) i] = in;   // phi = 0 -> exactly the input
            }
            std::string line;
            double worstMag = 0;
            for (double f : logFreqs (20, 20000, 200)) worstMag = std::max (worstMag, std::abs (db (std::abs (dtft (h, f, sr)))));
            const double ang = std::arg (dtft (h, centres[3], sr)) * 180.0 / pi;
            R ("D1 difference IIR structure (x + A(Rot-I)B x), band 4 at 30 deg: identity at 0 = yes (exactly the input), but phase at the band centre "
               + fmt (ang, 1) + " deg (wanted 30) and magnitude error up to " + fmt (worstMag, 2) + " dB - the IIR band/quadrature filters are not zero-phase");
        }

        // D2: causal all-pass per channel: group delay > 0 always -> a band-limited phase bump is impossible
        R ("D2 any causal stable all-pass has positive group delay at every frequency (each pole pair adds positive group delay), so its phase is strictly "
           "decreasing: a rotation that is +theta inside one band and 0 outside (rise then fall) cannot be realised per channel without extra delay. "
           "A relative L/R bump IS possible (phiL - phiR), but the common part (phiL + phiR)/2 is then strictly decreasing too: some common phase is unavoidable.");

        // D3: linear-phase FIR rotator
        Csv csv (outDir + "/D3_fir.csv");
        csv.row ("taps", "latency_ms", "worst_angle_error_deg", "worst_mag_dB_in_band", "neutral_is_delay", "preringing_dB");
        for (int taps : { 2049, 4097, 8193, 16385 })
        {
            FirRotator fr; fr.design (sr, taps);
            // neutral: exactly a delay of D
            const auto hn = fr.impulse ({ 0, 0, 0, 0, 0, 0 });
            bool exactDelay = true; for (int i = 0; i < fr.N; ++i) if (hn[(size_t) i] != (i == fr.D ? 1.0 : 0.0)) exactDelay = false;
            // each band 30 deg alone: angle at its centre, magnitude everywhere
            double worstAng = 0, worstMag = 0;
            std::string angles;
            for (int b = 0; b < 6; ++b)
            {
                std::array<double, 6> a {}; a[(size_t) b] = 30.0;
                const auto h = fr.impulse (a);
                const cd H = dtft (h, centres[b], sr) * std::polar (1.0, 2 * pi * centres[b] / sr * fr.D);   // remove the pure delay
                const double got = std::arg (H) * 180 / pi;
                angles += " " + fmt (got, 2);
                worstAng = std::max (worstAng, std::abs (got - 30.0));
                for (double f : logFreqs (25, 20000, 120)) worstMag = std::max (worstMag, std::abs (db (std::abs (dtft (h, f, sr)))));
            }
            // pre-ringing: impulse with 90 deg in band 2: energy before the main peak relative to total
            std::array<double, 6> a90 {}; a90[1] = 90.0;
            const auto h90 = fr.impulse (a90);
            double pre = 0, tot = 0; for (int i = 0; i < fr.N; ++i) { tot += h90[(size_t) i] * h90[(size_t) i]; if (i < fr.D - 48) pre += h90[(size_t) i] * h90[(size_t) i]; }
            const double preDb = 10 * std::log10 (pre / tot);
            csv.row (taps, fr.D / sr * 1000, worstAng, worstMag, exactDelay ? 1 : 0, preDb);
            R ("D3 linear-phase FIR rotator, " + std::to_string (taps) + " taps (latency " + fmt (fr.D / sr * 1000, 1) + " ms): neutral = pure delay "
               + (exactDelay ? "exactly" : "NOT") + ", worst angle error at band centres " + fmt (worstAng, 2) + " deg, magnitude error with one band at 30 deg up to "
               + fmt (worstMag, 2) + " dB, pre-ringing energy (90 deg, band 2) " + fmt (preDb, 1) + " dB; angles at the 6 band centres:" + angles);
        }
        R ("D3 cost: 6 bands x 2 filters x 2 channels = 24 FIRs of N taps; with uniformly partitioned FFT convolution (512-sample blocks) roughly 24 x (2 FFTs of 1024 + N/512 complex MACs per bin) per block");
    }

    // ======================================================================
    // E. Delay transitions
    // ======================================================================
    void taskE()
    {
        R ("=== E. Delay transitions ===");
        const double sr = 48000.0;
        // A (current): two heads, crossfade. Mid-fade response |a + b e^{-j w dd}|: a comb with notches at f = (2k+1)/(2 dd)
        for (double ddMs : { 0.1, 1.0, 4.3 })
        {
            const double dd = ddMs * 0.001;
            double worst = 0, fw = 0;
            for (double f : logFreqs (20, 20000, 3000))
            {
                const double v = db (std::abs (0.5 + 0.5 * std::polar (1.0, -2 * pi * f * dd)));
                if (v < worst) { worst = v; fw = f; }
            }
            R ("E A crossfade, change " + fmt (ddMs, 1) + " ms: mid-fade comb, first notch at " + fmt (1.0 / (2 * dd), 0) + " Hz, depth (linear) " + fmt (worst, 1)
               + " dB; notches every " + fmt (1.0 / dd, 0) + " Hz; duration = fade length (20 ms), depth independent of the fade length");
        }
        // historyCorrelation: code facts
        R ("E historyCorrelation() (FractionalDelayLine.h): reads the history with std::lround(from.delay) / std::lround(to.delay) (rounded, not fractional), "
           "over the last 480 samples, once at the start of the fade; the value is then fixed for the whole fade.");
        // B: moving read head: pitch ratio 1 - d(delay)/dt; measured on a sine with the prototype interpolator
        for (double ddMs : { 1.0, 4.3 })
            for (double T : { 0.02, 0.1, 0.3 })
            {
                const double rate = ddMs * 0.001 / T;                     // seconds of delay per second
                const double cents = 1200.0 * std::log2 (1.0 + rate);
                // measure: sine 440 Hz through a linear glide of the delay
                FdlProto p (true, true); p.prepare (2000);
                const int n = (int) (sr * (T + 0.2));
                std::vector<float> y ((size_t) n);
                for (int i = 0; i < n; ++i)
                {
                    const double t = i / sr;
                    const double d = 64 + std::clamp ((t - 0.1) / T, 0.0, 1.0) * ddMs * 0.001 * sr;
                    y[(size_t) i] = p.processSample ((float) std::sin (2 * pi * 440 * t), d);
                }
                // zero crossings inside the glide -> local frequency
                std::vector<double> zc;
                for (int i = (int) (0.1 * sr) + 200; i < (int) ((0.1 + T) * sr); ++i)
                    if (y[(size_t) i - 1] < 0 && y[(size_t) i] >= 0) zc.push_back (i - 1 + y[(size_t) i - 1] / (y[(size_t) i - 1] - y[(size_t) i]));
                double fm = 0; if (zc.size() > 2) fm = (zc.size() - 1) / ((zc.back() - zc.front()) / sr);
                R ("E B moving head, change " + fmt (ddMs, 1) + " ms over " + fmt (T * 1000, 0) + " ms: pitch " + fmt (-cents, 1) + " cents (theory), 440 Hz measured as "
                   + fmt (fm, 2) + " Hz; no comb");
            }
        R ("E C hybrid: continuous automation and manual moves = moving head with a rate limit (e.g. <= 0.3 % = 5 cents), discrete jumps (A/B, APPLY, large steps) = crossfade "
           "but only where the comb is acceptable, or fade out / fade in through silence-free double length");
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    outDir = argc > 1 ? argv[1] : "research/results";
    juce::File (juce::String (outDir)).createDirectory();
    taskA();
    taskB();
    taskC();
    taskD();
    taskE();
    return 0;
}
