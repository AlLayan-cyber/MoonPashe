// EXP-002 bench v2 additions:
//  * SHA-256 (signal fingerprints for the reproducibility record);
//  * second, FFT-free reference implementations used to check the FFT-based references
//    (shared-component risk: generator and estimator both use fft());
//  * per-hit change estimator for FOLLOW (local delay and local phase of B' vs B per hit).
#pragma once
#include "Bench.h"
#include <array>
#include <cstring>

namespace vb
{
//==============================================================================
// SHA-256 (FIPS 180-4), over the float32 little-endian bytes of a signal.
inline std::string sha256Bytes (const unsigned char* data, size_t len)
{
    static const uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
        0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
        0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
        0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
    uint32_t h[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    std::vector<unsigned char> m (data, data + len);
    const uint64_t bits = (uint64_t) len * 8;
    m.push_back (0x80);
    while (m.size() % 64 != 56) m.push_back (0);
    for (int i = 7; i >= 0; --i) m.push_back ((unsigned char) (bits >> (i * 8)));
    auto rotr = [] (uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    for (size_t off = 0; off < m.size(); off += 64)
    {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (uint32_t) m[off + 4 * i] << 24 | (uint32_t) m[off + 4 * i + 1] << 16 | (uint32_t) m[off + 4 * i + 2] << 8 | m[off + 4 * i + 3];
        for (int i = 16; i < 64; ++i)
        {
            const uint32_t s0 = rotr (w[i - 15], 7) ^ rotr (w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr (w[i - 2], 17) ^ rotr (w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i)
        {
            const uint32_t S1 = rotr (e, 6) ^ rotr (e, 11) ^ rotr (e, 25), ch = (e & f) ^ (~e & g);
            const uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            const uint32_t S0 = rotr (a, 2) ^ rotr (a, 13) ^ rotr (a, 22), mj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = S0 + mj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (uint32_t v : h) for (int i = 7; i >= 0; --i) out += hex[(v >> (i * 4)) & 15];
    return out;
}
inline std::string sha256Signal (const Vec& x)
{
    std::vector<unsigned char> b (x.size() * 4);
    for (size_t i = 0; i < x.size(); ++i) { const float f = (float) x[i]; std::memcpy (&b[i * 4], &f, 4); }
    return sha256Bytes (b.data(), b.size());
}

//==============================================================================
// FFT-free references (time domain, double) - used only to cross-check the FFT-based ones.
namespace ref2
{
    inline double blackman (double t) { return 0.42 + 0.5 * std::cos (PI * t) + 0.08 * std::cos (2.0 * PI * t); }   // t in [-1, 1]

    // fractional delay by a long windowed sinc (half length H taps each side)
    inline Vec delaySinc (const Vec& x, double d, long H = 2000)
    {
        Vec y (x.size(), 0.0);
        const long di = (long) std::floor (d);
        const double fr = d - (double) di;
        std::vector<double> h ((size_t) (2 * H + 1));
        for (long k = -H; k <= H; ++k)
        {
            const double t = (double) k - fr;
            const double s = t == 0.0 ? 1.0 : std::sin (PI * t) / (PI * t);
            h[(size_t) (k + H)] = s * blackman (t / (double) (H + 1));
        }
        for (long i = 0; i < (long) x.size(); ++i)
        {
            double acc = 0.0;
            for (long k = -H; k <= H; ++k)
            {
                const long j = i - di - k;
                if (j >= 0 && j < (long) x.size()) acc += h[(size_t) (k + H)] * x[(size_t) j];
            }
            y[(size_t) i] = acc;
        }
        return y;
    }

    // Hilbert transform by a long windowed FIR (odd taps 2/(pi k)), rotation y = cos x - sin H{x}
    inline Vec rotateFir (const Vec& x, double theta, long H = 4001)
    {
        Vec hx (x.size(), 0.0);
        for (long i = 0; i < (long) x.size(); ++i)
        {
            double acc = 0.0;
            for (long k = 1; k <= H; k += 2)
            {
                const double c = 2.0 / (PI * (double) k) * blackman ((double) k / (double) (H + 2));
                const double a = (i - k >= 0) ? x[(size_t) (i - k)] : 0.0;
                const double b = (i + k < (long) x.size()) ? x[(size_t) (i + k)] : 0.0;
                acc += c * (a - b);
            }
            hx[(size_t) i] = acc;
        }
        Vec y (x.size());
        for (size_t i = 0; i < x.size(); ++i) y[i] = std::cos (theta) * x[i] - std::sin (theta) * hx[i];
        return y;
    }

    // amplitude and phase of a sine of known frequency by least squares over [a, b)
    inline std::pair<double, double> sineFit (const Vec& x, double f, double sr, long a, long b)
    {
        double ss = 0, sc = 0, cc = 0, xs = 0, xc = 0;
        for (long i = a; i < b; ++i)
        {
            const double s = std::sin (2.0 * PI * f * (double) i / sr), c = std::cos (2.0 * PI * f * (double) i / sr);
            ss += s * s; cc += c * c; sc += s * c; xs += x[(size_t) i] * s; xc += x[(size_t) i] * c;
        }
        const double det = ss * cc - sc * sc;
        const double A = (xs * cc - xc * sc) / det, B = (xc * ss - xs * sc) / det;     // x ~ A sin + B cos
        return { std::hypot (A, B), std::atan2 (B, A) };
    }

    // naive DFT (for checking fft on short vectors)
    inline std::vector<cd> dft (const std::vector<cd>& a)
    {
        const size_t n = a.size();
        std::vector<cd> r (n);
        for (size_t k = 0; k < n; ++k)
        {
            cd s (0.0, 0.0);
            for (size_t t = 0; t < n; ++t) s += a[t] * std::polar (1.0, -2.0 * PI * (double) (k * t % n) / (double) n);
            r[k] = s;
        }
        return r;
    }

    // exact band power of a whole realisation: brickwall band on one full-length DFT (Parseval),
    // no window, no averaging. Normalised as mean square.
    inline double exactBandPower (const Vec& x, double sr, double lo, double hi)
    {
        const size_t N = nextPow2 (x.size());
        auto X = spectrum (x, N);       // zero padding does not change sum |X|^2 / N over all bins; band sum is approximate at edges
        double p = 0.0;
        for (size_t k = 1; k < N / 2; ++k)
        {
            const double f = (double) k * sr / (double) N;
            if (f >= lo && f < hi) p += 2.0 * std::norm (X[k]);
        }
        return p / ((double) N * (double) x.size());
    }
}

//==============================================================================
// FOLLOW: per-hit change of the processed track B2 against B inside each hit window
// [onset - 10 ms, onset + 150 ms], 20-300 Hz:
//   delay  - cross-correlation peak (parabolic), +-maxLagMs, positive = B2 later
//   phase  - arg sum conj(a_B) a_B2 over the window (analytic signals), positive = B2 leads
struct HitChange { long onset; double delayMs, phaseDeg, levelDb; };

inline std::vector<HitChange> perHitChange (const Vec& B, const Vec& B2, const std::vector<Hit>& hits, double sr, double maxLagMs = 3.0)
{
    const auto b = bandpass (B, sr, 20.0, 300.0), b2 = bandpass (B2, sr, 20.0, 300.0);
    // analytic signals
    auto analytic = [&] (const Vec& x)
    {
        const size_t N = nextPow2 (2 * x.size() + (size_t) sr);
        auto X = spectrum (x, N);
        X[0] = 0.0;
        for (size_t k = 1; k < N / 2; ++k) X[k] *= 2.0;
        for (size_t k = N / 2 + 1; k < N; ++k) X[k] = 0.0;
        fft (X, true);
        X.resize (x.size());
        return X;
    };
    const auto a = analytic (b), a2 = analytic (b2);
    std::vector<HitChange> r;
    for (const auto& h : hits)
    {
        const long lo = std::max (0L, h.onset - (long) (0.010 * sr)), hi = std::min ((long) B.size(), h.onset + (long) (0.150 * sr));
        if (hi - lo < (long) (0.02 * sr)) continue;
        double d = localShiftSamples (b, b2, lo, hi, (long) std::ceil (maxLagMs * 0.001 * sr)) / sr * 1000.0;
        if (mut ("follow_delay_sign")) d = -d;
        cd acc (0.0, 0.0); double e1 = 0.0, e2 = 0.0;
        for (long i = lo; i < hi; ++i) { acc += std::conj (a[(size_t) i]) * a2[(size_t) i]; e1 += std::norm (a[(size_t) i]); e2 += std::norm (a2[(size_t) i]); }
        double ph = std::arg (acc) * 180.0 / PI;
        if (mut ("follow_phase_window")) { cd acc2 (0.0, 0.0); for (long i = lo; i < lo + (hi - lo) / 4; ++i) acc2 += std::conj (a[(size_t) i]) * a2[(size_t) i]; ph = std::arg (acc2) * 180.0 / PI; }
        r.push_back ({ h.onset, d, ph, db10 (e2 / std::max (e1, 1e-300)) });
    }
    return r;
}
} // namespace vb
