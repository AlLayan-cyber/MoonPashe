// EXP-002 measurement bench: signal generators with known answers, reference transforms
// and the metrics of REAL_AUDIO_VALIDATION/PROTOCOL.md.
//
// Independence rules (see BENCH_REPORT.md):
//  * nothing here includes or calls MOON PHASE code: the reference transforms (delay,
//    rotation, all-pass) are written from their textbook definitions in double precision;
//  * estimators receive signals only - never the truth. Truth lives in the test case and is
//    compared after the estimate is returned;
//  * the generators are different from the ones in tests/TestMain.cpp (which the plugin was
//    developed against) and use their own seeds.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <functional>
#include <limits>
#include <numeric>
#include <random>
#include <string>
#include <vector>

namespace vb
{
using Vec = std::vector<double>;
using cd = std::complex<double>;
constexpr double PI = 3.14159265358979323846;
constexpr double NaN = std::numeric_limits<double>::quiet_NaN();

inline double db10 (double p) { return p > 0.0 ? 10.0 * std::log10 (p) : -std::numeric_limits<double>::infinity(); }
inline double db20 (double a) { return db10 (a * a); }

//==============================================================================
// Mutation switch: used ONLY by `MoonPhaseValidate mutants` to check that the self-test
// catches deliberately wrong estimators. Empty string = normal operation.
inline std::string& mutant() { static std::string m; return m; }
inline bool mut (const char* name) { return mutant() == name; }

//==============================================================================
inline uint64_t fnv1a (const Vec& x)
{
    uint64_t h = 1469598103934665603ull;
    for (double v : x)
    {
        const float f = (float) v;
        const auto* b = reinterpret_cast<const unsigned char*> (&f);
        for (int i = 0; i < 4; ++i) { h ^= b[i]; h *= 1099511628211ull; }
    }
    return h;
}

//==============================================================================
// FFT (iterative radix-2, double)
inline size_t nextPow2 (size_t n) { size_t p = 1; while (p < n) p <<= 1; return p; }

inline void fft (std::vector<cd>& a, bool inverse)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = 2.0 * PI / (double) len * (inverse ? 1.0 : -1.0);
        const cd wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            cd w (1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const cd u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    if (inverse)
        for (auto& v : a) v /= (double) n;
}

inline std::vector<cd> spectrum (const Vec& x, size_t N)
{
    std::vector<cd> a (N, cd (0.0, 0.0));
    for (size_t i = 0; i < std::min (N, x.size()); ++i) a[i] = x[i];
    fft (a, false);
    return a;
}

inline Vec realInverse (std::vector<cd> a, size_t n)
{
    fft (a, true);
    Vec y (n);
    for (size_t i = 0; i < n; ++i) y[i] = a[i].real();
    return y;
}

// Applies a real, even-symmetric-in-magnitude frequency response H(f) (given for f >= 0,
// conjugated for negative frequencies) to the whole signal. Padding: 2x + 1 s, so the
// circular wrap of non-causal responses (rotation) lands in silence.
inline Vec applyResponse (const Vec& x, double sr, const std::function<cd (double)>& H)
{
    const size_t N = nextPow2 (2 * x.size() + (size_t) sr);
    auto X = spectrum (x, N);
    for (size_t k = 0; k <= N / 2; ++k)
    {
        const double f = (double) k * sr / (double) N;
        const cd h = H (f);
        X[k] *= h;
        if (k != 0 && k != N / 2) X[N - k] *= std::conj (h);
    }
    return realInverse (std::move (X), x.size());
}

//==============================================================================
// Reference transforms (truth side). Textbook definitions, double precision.
namespace ref
{
    // y(t) = x(t - d), d in samples (any real). Exact for band-limited signals.
    inline Vec delay (const Vec& x, double d, double sr)
    {
        if (d == std::floor (d))
        {
            Vec y (x.size(), 0.0);
            const long di = (long) d;
            for (long i = 0; i < (long) x.size(); ++i)
            {
                const long j = i - di;
                if (j >= 0 && j < (long) x.size()) y[(size_t) i] = x[(size_t) j];
            }
            return y;
        }
        return applyResponse (x, sr, [d, sr] (double f) { return std::polar (1.0, -2.0 * PI * f * d / sr); });
    }

    // Frequency-independent phase rotation by theta (radians): positive frequencies * e^{j theta}.
    // y = cos(theta) x - sin(theta) H{x}. DC is not an all-pass point - inputs have no DC.
    inline Vec rotate (const Vec& x, double theta, double sr)
    {
        return applyResponse (x, sr, [theta] (double f) { return f == 0.0 ? cd (std::cos (theta), 0.0) : std::polar (1.0, theta); });
    }

    // First-order all-pass, phase -90 deg at fc: H(z) = (a + z^-1) / (1 + a z^-1).
    inline double allpassCoefficient (double fc, double sr) { const double t = std::tan (PI * fc / sr); return (t - 1.0) / (t + 1.0); }
    inline Vec allpass1 (const Vec& x, double fc, double sr)
    {
        const double a = allpassCoefficient (fc, sr);
        Vec y (x.size());
        double x1 = 0.0, y1 = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            y[i] = a * x[i] + x1 - a * y1;
            x1 = x[i]; y1 = y[i];
        }
        return y;
    }
    inline double allpass1PhaseDeg (double f, double fc, double sr)
    {
        const double a = allpassCoefficient (fc, sr);
        const cd z1 = std::polar (1.0, -2.0 * PI * f / sr);
        return std::arg ((a + z1) / (1.0 + a * z1)) * 180.0 / PI;
    }

    // Peaking bell, magnitude only (zero phase), used to fabricate known timbre changes.
    inline Vec bellZeroPhase (const Vec& x, double sr, double fc, double gainDb, double octaves)
    {
        return applyResponse (x, sr, [=] (double f)
        {
            if (f <= 0.0) return cd (1.0, 0.0);
            const double o = std::log2 (f / fc) / (octaves * 0.5);
            const double g = std::exp (-0.5 * o * o * 4.0);       // Gaussian on log-frequency
            return cd (std::pow (10.0, gainDb * g / 20.0), 0.0);
        });
    }
}

//==============================================================================
// Smooth zero-phase band filter: flat in [lo, hi], raised-cosine skirts of 1/6 octave outside.
inline Vec bandpass (const Vec& x, double sr, double lo, double hi)
{
    const double skirt = std::pow (2.0, 1.0 / 6.0);
    return applyResponse (x, sr, [=] (double f)
    {
        if (f <= 0.0) return cd (0.0, 0.0);
        auto edge = [] (double t) { return 0.5 - 0.5 * std::cos (PI * std::clamp (t, 0.0, 1.0)); };
        double g = 1.0;
        if (lo > 0.0 && f < lo) g *= edge (std::log2 (f / (lo / skirt)) / std::log2 (skirt));
        if (f > hi) g *= edge (std::log2 ((hi * skirt) / f) / std::log2 (skirt));
        return cd (g, 0.0);
    });
}

//==============================================================================
// Third-octave bands (base-2: fc = 1000 * 2^(k/3)), edges fc * 2^(+-1/6).
struct Band { double fc, lo, hi; };
inline std::vector<Band> thirdOctaves (double fMin, double fMax)
{
    std::vector<Band> b;
    for (int k = -17; k <= 13; ++k)
    {
        const double fc = 1000.0 * std::pow (2.0, k / 3.0);
        if (fc < fMin * 0.99 || fc > fMax * 1.01) continue;
        double lo = fc * std::pow (2.0, -1.0 / 6.0), hi = fc * std::pow (2.0, 1.0 / 6.0);
        if (mut ("band_edge")) { lo *= 1.06; hi *= 1.06; }
        b.push_back ({ fc, lo, hi });
    }
    return b;
}

//==============================================================================
// Welch spectra. Frame: power of two with bin width <= 0.75 Hz (65536 at 48 kHz), Hann,
// 50 % overlap. Normalised so that the sum of the one-sided PSD over all bins = mean square.
struct Welch
{
    size_t N = 0; double sr = 0.0; int frames = 0;
    Vec pxx, pyy; std::vector<cd> pxy;     // one-sided, size N/2+1
    double binHz() const { return sr / (double) N; }
};

inline Welch welch (const Vec& x, const Vec& y, double sr)
{
    Welch w; w.sr = sr;
    w.N = nextPow2 ((size_t) std::ceil (sr / 0.75));
    while (w.N > 4096 && w.N > x.size()) w.N >>= 1;       // short signals: shorter frames
    const size_t N = w.N, hop = N / 2;
    Vec win (N); double s2 = 0.0;
    for (size_t i = 0; i < N; ++i) { win[i] = mut ("window_rect") ? 1.0 : 0.5 - 0.5 * std::cos (2.0 * PI * (double) i / (double) N); s2 += win[i] * win[i]; }
    w.pxx.assign (N / 2 + 1, 0.0); w.pyy.assign (N / 2 + 1, 0.0); w.pxy.assign (N / 2 + 1, cd (0.0, 0.0));
    for (size_t start = 0; start + N <= x.size(); start += hop)
    {
        std::vector<cd> a (N), b (N);
        for (size_t i = 0; i < N; ++i) { a[i] = x[start + i] * win[i]; b[i] = y[start + i] * win[i]; }
        fft (a, false); fft (b, false);
        for (size_t k = 0; k <= N / 2; ++k)
        {
            const double m = (k == 0 || k == N / 2) ? 1.0 : 2.0;
            w.pxx[k] += m * std::norm (a[k]);
            w.pyy[k] += m * std::norm (b[k]);
            w.pxy[k] += m * std::conj (a[k]) * b[k];
        }
        ++w.frames;
    }
    double norm = w.frames > 0 ? 1.0 / ((double) w.frames * (double) N * s2) : 0.0;
    if (mut ("welch_norm")) norm *= 1.05;
    for (size_t k = 0; k <= N / 2; ++k) { w.pxx[k] *= norm; w.pyy[k] *= norm; w.pxy[k] *= norm; }
    return w;
}

struct BandSums { double xx = 0.0, yy = 0.0; cd xy { 0.0, 0.0 }; int bins = 0; };
inline BandSums bandSums (const Welch& w, double lo, double hi)
{
    BandSums s;
    for (size_t k = 1; k < w.pxx.size(); ++k)
    {
        const double f = (double) k * w.binHz();
        if (f >= lo && f < hi) { s.xx += w.pxx[k]; s.yy += w.pyy[k]; s.xy += w.pxy[k]; ++s.bins; }
    }
    return s;
}

// M1 / per-band phase of y relative to x (deg, positive = y leads), with coherence.
struct BandPhase { double fc, deg, coherence; };
inline std::vector<BandPhase> bandPhases (const Welch& w, const std::vector<Band>& bands)
{
    std::vector<BandPhase> r;
    for (const auto& b : bands)
    {
        const auto s = bandSums (w, b.lo, b.hi);
        double deg = std::arg (s.xy) * 180.0 / PI;
        if (mut ("phase_offset")) deg += 3.0;
        const double coh = (s.xx > 0.0 && s.yy > 0.0) ? std::norm (s.xy) / (s.xx * s.yy) : 0.0;
        r.push_back ({ b.fc, deg, coh });
    }
    return r;
}

// Band levels (dB re mean square) of x from a Welch result.
inline std::vector<double> bandLevelsDb (const Welch& w, const std::vector<Band>& bands, bool ofY = false)
{
    std::vector<double> r;
    for (const auto& b : bands)
    {
        const auto s = bandSums (w, b.lo, b.hi);
        double l = db10 (ofY ? s.yy : s.xx);
        if (mut ("level_bias")) l += 0.1;
        r.push_back (l);
    }
    return r;
}

//==============================================================================
// Delay estimation: GCC-PHAT for the integer lag, then a weighted linear fit of the
// cross-spectrum phase phi(f) = theta - 2 pi f tau over [lo, hi] for the fraction and the
// constant phase theta (polarity / rotation). Convention: y(t) = x(t - d) -> d > 0.
struct DelayEstimate
{
    enum Status { Ok, Silent, Ambiguous, OutOfRange } status = Ok;
    double delaySamples = NaN, thetaDeg = NaN, peakRatio = NaN;
    bool inverted = false;
};

inline const char* statusName (DelayEstimate::Status s)
{
    switch (s) { case DelayEstimate::Ok: return "ok"; case DelayEstimate::Silent: return "silent";
                 case DelayEstimate::Ambiguous: return "ambiguous"; case DelayEstimate::OutOfRange: return "out_of_range"; }
    return "?";
}

inline DelayEstimate estimateDelay (const Vec& x, const Vec& y, double sr, double maxLagMs,
                                    double lo = 20.0, double hi = -1.0)
{
    DelayEstimate e;
    if (hi <= 0.0) hi = 0.45 * sr;
    double ex = 0.0, ey = 0.0;
    for (double v : x) ex += v * v;
    for (double v : y) ey += v * v;
    if (ex < 1.0e-20 || ey < 1.0e-20) { e.status = DelayEstimate::Silent; return e; }

    const size_t n = std::max (x.size(), y.size());
    const size_t N = nextPow2 (2 * n);
    auto X = spectrum (x, N), Y = spectrum (y, N);
    std::vector<cd> G (N, cd (0.0, 0.0));
    double gMax = 0.0;
    for (size_t k = 0; k < N; ++k)
    {
        const double f = (double) std::min (k, N - k) * sr / (double) N;
        if (f >= lo && f <= hi) gMax = std::max (gMax, std::abs (Y[k] * std::conj (X[k])));
    }
    for (size_t k = 0; k < N; ++k)
    {
        const double f = (double) std::min (k, N - k) * sr / (double) N;
        if (f < lo || f > hi) continue;
        const cd g = Y[k] * std::conj (X[k]);
        const double m = std::abs (g);
        if (m > 1.0e-6 * gMax) G[k] = g / m;      // v1: bins below -60 dB are not whitened (dev1 whitened numerical noise)
    }
    auto r = G; fft (r, true);

    const long maxLag = (long) std::ceil (maxLagMs * 0.001 * sr);
    const long searchLag = maxLag + (long) std::ceil (0.005 * sr);      // look a bit beyond to detect out-of-range
    long best = 0; double bestV = -1.0;
    auto at = [&] (long lag) { return r[(size_t) ((lag % (long) N + (long) N) % (long) N)].real(); };
    for (long lag = -searchLag; lag <= searchLag; ++lag)
    {
        const double v = std::abs (at (lag));
        if (v > bestV) { bestV = v; best = lag; }
    }
    // ambiguity: strongest peak further than 1 ms away from the best one
    const long guard = (long) std::ceil (0.001 * sr);
    double second = 0.0;
    for (long lag = -searchLag; lag <= searchLag; ++lag)
        if (std::abs (lag - best) > guard) second = std::max (second, std::abs (at (lag)));
    e.peakRatio = second > 0.0 ? bestV / second : 1.0e9;

    // fractional part and constant phase from the cross-spectrum (not PHAT-whitened)
    double sw = 0.0, sf = 0.0, sff = 0.0, sp = 0.0, sfp = 0.0;
    cd mean (0.0, 0.0);
    for (size_t k = 1; k < N / 2; ++k)
    {
        const double f = (double) k * sr / (double) N;
        if (f < lo || f > hi) continue;
        mean += Y[k] * std::conj (X[k]) * std::polar (1.0, 2.0 * PI * f * (double) best / sr);
    }
    const double theta0 = std::arg (mean);
    for (size_t k = 1; k < N / 2; ++k)
    {
        const double f = (double) k * sr / (double) N;
        if (f < lo || f > hi) continue;
        const cd g = Y[k] * std::conj (X[k]) * std::polar (1.0, 2.0 * PI * f * (double) best / sr - theta0);
        const double w = std::abs (g);
        const double p = std::arg (g);
        sw += w; sf += w * f; sff += w * f * f; sp += w * p; sfp += w * f * p;
    }
    const double det = sw * sff - sf * sf;
    double slope = 0.0, icpt = 0.0;
    if (det > 0.0) { slope = (sw * sfp - sf * sp) / det; icpt = (sp - slope * sf) / sw; }
    const double tauFrac = -slope / (2.0 * PI) * sr;          // samples
    double theta = theta0 + icpt;
    theta = std::remainder (theta, 2.0 * PI);

    e.delaySamples = (double) best + tauFrac;
    if (mut ("delay_sign")) e.delaySamples = -e.delaySamples;
    e.thetaDeg = theta * 180.0 / PI;
    e.inverted = std::abs (e.thetaDeg) > 90.0;

    if (std::abs (e.delaySamples) > (double) maxLag + 0.5) e.status = DelayEstimate::OutOfRange;
    else if (e.peakRatio < 1.5) e.status = DelayEstimate::Ambiguous;
    return e;
}

//==============================================================================
// Frequency where a measured transfer function y/x reaches -90 deg (first-order all-pass
// centre). H(f) = Pxy / Pxx from Welch; linear interpolation between bins; unwrapped phase.
inline double frequencyAtPhase (const Welch& w, double targetDeg, double fMin, double fMax)
{
    double prevF = NaN, prevP = NaN, unwrap = 0.0, last = NaN;
    for (size_t k = 1; k < w.pxx.size(); ++k)
    {
        const double f = (double) k * w.binHz();
        if (f < fMin) continue;
        if (f > fMax) break;
        if (w.pxx[k] <= 0.0) continue;
        double p = std::arg (w.pxy[k] / w.pxx[k]) * 180.0 / PI;
        if (! std::isnan (last)) { while (p + unwrap - last > 180.0) unwrap -= 360.0; while (p + unwrap - last < -180.0) unwrap += 360.0; }
        p += unwrap; last = p;
        if (! std::isnan (prevP) && (prevP - targetDeg) * (p - targetDeg) <= 0.0 && p != prevP)
        {
            double f0 = prevF + (targetDeg - prevP) / (p - prevP) * (f - prevF);
            if (mut ("freq_bias")) f0 *= 1.01;
            return f0;
        }
        prevF = f; prevP = p;
    }
    return NaN;
}

//==============================================================================
// Envelope and onsets (M5). Envelope = |analytic signal| of the 20 Hz - 20 kHz signal.
inline Vec envelope (const Vec& x, double sr)
{
    const size_t N = nextPow2 (2 * x.size() + (size_t) sr);
    auto X = spectrum (x, N);
    X[0] = 0.0;
    for (size_t k = 1; k < N / 2; ++k) X[k] *= 2.0;
    for (size_t k = N / 2 + 1; k < N; ++k) X[k] = 0.0;
    fft (X, true);
    Vec e (x.size());
    for (size_t i = 0; i < x.size(); ++i) e[i] = std::abs (X[i]);
    return e;
}

struct Hit { long onset, peak; double peakEnv; };

// Hits: local envelope maxima (+-50 ms) at least 30 dB above the loudest hit's level that
// rose >= 12 dB from the minimum of the preceding 100 ms; at least 80 ms apart.
// onset = last sample before the peak where the envelope is below 10 % of that peak.
inline std::vector<Hit> detectHits (const Vec& kick, double sr)
{
    const auto e = envelope (kick, sr);
    const long n = (long) e.size();
    const double gmax = *std::max_element (e.begin(), e.end());
    std::vector<Hit> hits;
    if (gmax <= 1.0e-9) return hits;
    const long w50 = (long) (0.05 * sr), w100 = (long) (0.1 * sr), minGap = (long) (0.08 * sr);
    // sliding maximum over [i - w50, i + w50] and minimum over [i - w100, i) (monotonic deques)
    Vec runMax ((size_t) n), runMin ((size_t) n);
    {
        std::vector<long> dq; size_t head = 0;
        long next = 0;
        for (long i = 0; i < n; ++i)
        {
            for (; next < n && next <= i + w50; ++next)
            {
                while (dq.size() > head && e[(size_t) dq.back()] <= e[(size_t) next]) dq.pop_back();
                dq.push_back (next);
            }
            while (dq[head] < i - w50) ++head;
            runMax[(size_t) i] = e[(size_t) dq[head]];
        }
        dq.clear(); head = 0;
        for (long i = 0; i < n; ++i)
        {
            runMin[(size_t) i] = dq.size() > head ? e[(size_t) dq[head]] : e[(size_t) i];
            while (dq.size() > head && e[(size_t) dq.back()] >= e[(size_t) i]) dq.pop_back();
            dq.push_back (i);
            while (dq[head] <= i - w100) ++head;
        }
    }
    for (long i = 0; i < n; ++i)
    {
        if (e[(size_t) i] < gmax * 0.0316) continue;
        if (e[(size_t) i] < runMax[(size_t) i]) continue;
        if (i >= n - (long) (0.001 * sr)) continue;      // v1: a maximum at the file end is the cut, not a hit (dev1 counted it)
        if (i - w100 >= 0 && e[(size_t) i] < runMin[(size_t) i] * 3.98) continue;          // 12 dB rise
        if (! hits.empty() && i - hits.back().peak < minGap) continue;
        // v1: onset = FIRST sample within [peak - 30 ms, peak] at >= 10 % of the peak (dev1 walked back
        // from the peak and stopped inside a click burst at the first envelope dip)
        long on = std::max (0L, i - (long) (0.030 * sr));
        if (! hits.empty()) on = std::max (on, hits.back().peak + 1);
        while (on < i && e[(size_t) on] < 0.1 * e[(size_t) i]) ++on;
        if (! hits.empty() && on <= hits.back().peak) continue;     // v1: the same hit (e.g. envelope artefact of a file cut)
        if (mut ("onset_late")) on += (long) (0.0015 * sr);
        hits.push_back ({ on, i, e[(size_t) i] });
    }
    return hits;
}

// Time windows: hit = [onset - 10 ms, onset + 150 ms]; between = the rest.
inline std::vector<char> hitMask (size_t n, const std::vector<Hit>& hits, double sr)
{
    std::vector<char> m (n, 0);
    if (mut ("index_nowindow")) { std::fill (m.begin(), m.end(), 1); return m; }
    for (const auto& h : hits)
        for (long i = h.onset - (long) (0.010 * sr); i < h.onset + (long) ((mut ("hit_window_short") ? 0.100 : 0.150) * sr); ++i)
            if (i >= 0 && i < (long) n) m[(size_t) i] = 1;
    return m;
}

// M2 summation index I = 10 log10( E[(k+b)^2] / (E[k^2] + E[b^2]) ) over the masked samples
// of band-limited signals (bandpass applied by the caller).
inline double summationIndexDb (const Vec& k, const Vec& b, const std::vector<char>& mask, char want)
{
    double ss = 0.0, kk = 0.0, bb = 0.0;
    for (size_t i = 0; i < k.size(); ++i)
        if (mask[i] == want) { const double s = k[i] + b[i]; ss += s * s; kk += k[i] * k[i]; bb += b[i] * b[i]; }
    return (kk + bb) > 0.0 ? db10 (ss / (kk + bb)) : NaN;
}

// Per-hit transient figures of a signal s (M5), with windows from the kick's hits.
struct HitFigures { double peakDb, attackMs, crestDb, preDb; };
inline std::vector<HitFigures> hitFigures (const Vec& s, const std::vector<Hit>& hits, double sr)
{
    const auto e = envelope (s, sr);
    std::vector<HitFigures> r;
    for (const auto& h : hits)
    {
        const long a = std::max (0L, h.onset), b = std::min ((long) s.size(), h.onset + (long) (0.050 * sr));
        double pk = 0.0, ms = 0.0, epk = 0.0; long ipk = a;
        for (long i = a; i < b; ++i)
        {
            pk = std::max (pk, std::abs (s[(size_t) i])); ms += s[(size_t) i] * s[(size_t) i];
            if (e[(size_t) i] > epk) { epk = e[(size_t) i]; ipk = i; }
        }
        ms /= std::max (1L, b - a);
        long t10 = ipk, t90 = ipk;
        while (t10 > a && e[(size_t) t10] > 0.1 * epk) --t10;
        while (t90 > a && e[(size_t) t90] > 0.9 * epk) --t90;
        double pre = 0.0;
        for (long i = std::max (0L, h.onset - (long) (0.020 * sr)); i < std::max (0L, h.onset - (long) (0.001 * sr)); ++i)
            pre += s[(size_t) i] * s[(size_t) i];
        r.push_back ({ db20 (pk), (double) (t90 - t10) / sr * 1000.0, db10 (pk * pk / std::max (ms, 1e-30)), db10 (pre) });
    }
    return r;
}

// Timing shift of y vs x inside [a, b): integer cross-correlation peak within +-maxLag,
// refined by a parabola. Positive = y later.
inline double localShiftSamples (const Vec& x, const Vec& y, long a, long b, long maxLag)
{
    double best = -1e300; long bl = 0;
    std::vector<double> c ((size_t) (2 * maxLag + 1));
    for (long L = -maxLag; L <= maxLag; ++L)
    {
        double s = 0.0;
        for (long i = a; i < b; ++i)
        {
            const long j = i + L;
            if (j >= 0 && j < (long) y.size() && i >= 0 && i < (long) x.size()) s += x[(size_t) i] * y[(size_t) j];
        }
        c[(size_t) (L + maxLag)] = s;
        if (s > best) { best = s; bl = L; }
    }
    double frac = 0.0;
    if (bl > -maxLag && bl < maxLag)
    {
        const double ym = c[(size_t) (bl + maxLag - 1)], y0 = c[(size_t) (bl + maxLag)], yp = c[(size_t) (bl + maxLag + 1)];
        const double den = ym - 2.0 * y0 + yp;
        if (den < 0.0) frac = 0.5 * (ym - yp) / den;
    }
    return (double) bl + frac;
}

//==============================================================================
// M8 clicks: frames of 0.5 ms of the > 5 kHz part; a frame is flagged when it is 20 dB
// above the median of the surrounding 200 ms and above -100 dBFS. "New" clicks of an output
// = flagged frames with no flagged frame in the input within +-2 ms.
inline std::vector<long> flaggedFrames (const Vec& x, double sr)
{
    const auto h = bandpass (x, sr, 5000.0, 0.49 * sr);
    const long fl = std::max (1L, (long) (0.0005 * sr));
    const long nf = (long) h.size() / fl;
    Vec lev ((size_t) nf);
    for (long f = 0; f < nf; ++f)
    {
        double m = 0.0;
        for (long i = f * fl; i < (f + 1) * fl; ++i) m = std::max (m, std::abs (h[(size_t) i]));
        lev[(size_t) f] = m;
    }
    const double thr = mut ("click_thresh") ? 100.0 : 10.0;      // 20 dB (amplitude x10)
    const long half = (long) (0.1 * sr) / fl;
    std::vector<long> out;
    Vec tmp;
    for (long f = 0; f < nf; ++f)
    {
        tmp.assign (lev.begin() + std::max (0L, f - half), lev.begin() + std::min (nf, f + half + 1));
        std::nth_element (tmp.begin(), tmp.begin() + (long) tmp.size() / 2, tmp.end());
        const double med = tmp[tmp.size() / 2];
        if (lev[(size_t) f] > thr * med && lev[(size_t) f] > 1.0e-5)
            out.push_back (f * fl);
    }
    return out;
}

inline std::vector<long> newClicks (const Vec& in, const Vec& out, double sr)
{
    const auto a = flaggedFrames (in, sr), b = flaggedFrames (out, sr);
    const long tol = (long) (0.002 * sr);
    std::vector<long> r;
    for (long p : b)
    {
        bool known = false;
        for (long q : a) if (std::abs (p - q) <= tol) { known = true; break; }
        if (! known && (r.empty() || p - r.back() > tol)) r.push_back (p);
    }
    return r;
}

//==============================================================================
// M7 stereo figures of a band-limited pair.
struct StereoFig { double icc, monoLossDb, widthDb, balanceDb; };
inline StereoFig stereoFigures (const Vec& l, const Vec& r)
{
    double ll = 0.0, rr = 0.0, lr = 0.0;
    for (size_t i = 0; i < l.size(); ++i) { ll += l[i] * l[i]; rr += r[i] * r[i]; lr += l[i] * r[i]; }
    StereoFig f;
    f.icc = (ll > 0.0 && rr > 0.0) ? lr / std::sqrt (ll * rr) : NaN;
    if (mut ("icc_abs")) f.icc = std::abs (f.icc);
    const double mid = ll + rr + 2.0 * lr, side = ll + rr - 2.0 * lr;
    f.monoLossDb = (ll + rr) > 0.0 ? db10 (mid / (2.0 * (ll + rr))) : NaN;
    f.widthDb = db10 (side / std::max (mid, 1e-300));
    f.balanceDb = db10 (rr / std::max (ll, 1e-300));
    return f;
}

//==============================================================================
// Generators (bench-only models; own seeds). All return double signals without DC.
namespace gen
{
    inline Vec white (size_t n, double rms, unsigned seed)
    {
        std::mt19937_64 rng (seed);
        std::normal_distribution<double> d (0.0, rms);
        Vec x (n);
        for (auto& v : x) v = d (rng);
        return x;
    }

    inline Vec sine (size_t n, double sr, double f, double amp, double phase = 0.0)
    {
        Vec x (n);
        for (size_t i = 0; i < n; ++i) x[i] = amp * std::sin (2.0 * PI * f * (double) i / sr + phase);
        return x;
    }

    // Kick model: sine sweeping f1 -> f0 (time constant tauF), raised-cosine attack Ta,
    // exponential decay tauA, optional 1.5 ms band-limited click. Onsets are exact.
    struct KickSpec { double f1 = 140.0, f0 = 52.0, tauF = 0.025, ta = 0.004, tauA = 0.09, len = 0.35, click = 0.0; };
    inline void addKick (Vec& x, double sr, long onset, double amp, const KickSpec& k, unsigned seed)
    {
        std::mt19937_64 rng (seed);
        std::uniform_real_distribution<double> u (-1.0, 1.0);
        double ph = 0.0;
        const long L = (long) (k.len * sr);
        for (long i = 0; i < L; ++i)
        {
            const long j = onset + i;
            if (j < 0 || j >= (long) x.size()) continue;
            const double t = (double) i / sr;
            const double f = k.f0 + (k.f1 - k.f0) * std::exp (-t / k.tauF);
            ph += 2.0 * PI * f / sr;
            const double att = t < k.ta ? 0.5 - 0.5 * std::cos (PI * t / k.ta) : 1.0;
            const double rel = i > L - (long) (0.02 * sr) ? 0.5 + 0.5 * std::cos (PI * (double) (i - (L - (long) (0.02 * sr))) / (0.02 * sr)) : 1.0;
            double v = amp * att * rel * std::exp (-t / k.tauA) * std::sin (ph);
            if (k.click > 0.0 && t < 0.0015) v += amp * k.click * u (rng) * (1.0 - t / 0.0015);
            x[(size_t) j] += v;
        }
    }

    // Bass model: notes (Hz) with fundamental + 2nd harmonic (-10 dB), 8 ms raised-cosine
    // note edges; notes change at the given sample positions.
    inline Vec bass (size_t n, double sr, const std::vector<std::pair<long, double>>& notes, double amp)
    {
        Vec x (n, 0.0);
        for (size_t k = 0; k < notes.size(); ++k)
        {
            const long a = notes[k].first, b = (k + 1 < notes.size()) ? notes[k + 1].first : (long) n;
            const double f = notes[k].second;
            const long edge = (long) (0.008 * sr);
            for (long i = a; i < b && i < (long) n; ++i)
            {
                if (i < 0) continue;
                const double t = (double) (i - a) / sr;
                double g = 1.0;
                if (i - a < edge) g = 0.5 - 0.5 * std::cos (PI * (double) (i - a) / (double) edge);
                if (b - i < edge) g = std::min (g, 0.5 - 0.5 * std::cos (PI * (double) (b - i) / (double) edge));
                x[(size_t) i] += amp * g * (std::sin (2.0 * PI * f * t) + 0.316 * std::sin (4.0 * PI * f * t + 0.7));
            }
        }
        return x;
    }

    // A pattern of kick onsets: every `beat` seconds with seeded jitter of +-jitterMs.
    inline std::vector<long> onsets (size_t n, double sr, double first, double beat, double jitterMs, unsigned seed)
    {
        std::mt19937_64 rng (seed);
        std::uniform_real_distribution<double> u (-1.0, 1.0);
        std::vector<long> r;
        for (double t = first; t < (double) n / sr - 0.4; t += beat)
            r.push_back ((long) std::llround ((t + u (rng) * jitterMs * 0.001) * sr));
        return r;
    }
}

//==============================================================================
inline Vec add (const Vec& a, const Vec& b) { Vec r (a.size()); for (size_t i = 0; i < a.size(); ++i) r[i] = a[i] + b[i]; return r; }
inline Vec scale (const Vec& a, double g) { Vec r (a); for (auto& v : r) v *= g; return r; }
inline double meanSquare (const Vec& a) { double s = 0.0; for (double v : a) s += v * v; return a.empty() ? 0.0 : s / (double) a.size(); }
inline double median (Vec v) { if (v.empty()) return NaN; std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end()); return v[v.size() / 2]; }
} // namespace vb
