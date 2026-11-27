#pragma once

#include <array>
#include <cmath>

namespace moonphase
{
    // 90-degree phase-difference network: two cascades of second-order all-pass
    // sections (in z^-2) whose outputs differ by 90 degrees over 15 Hz .. (fs/2 - 15 Hz).
    // Coefficients: polyphase half-band design (elliptic, Valenzuela-Constantinides)
    // frequency-shifted by fs/4. Both outputs have the same flat magnitude.
    //
    //   path0(x)  = A0(x)
    //   path1(x)  = z^-1 A1(x), lags path0 by 90 degrees
    //
    // Rotation by phi:  y = cos(phi) * path0 - sin(phi) * path1  (phase of path0 + phi).
    struct HilbertDesign
    {
        static constexpr int numCoefs = 16;               // 8 sections per path
        static constexpr int perPath = numCoefs / 2;
        std::array<double, perPath> c0 {}, c1 {};

        void design (double sampleRate, double lowHz = 15.0)
        {
            const double tbw = lowHz / sampleRate;
            const double pi = 3.141592653589793;
            double k = std::tan ((1.0 - tbw * 2.0) * pi / 4.0);
            k *= k;
            const double kk = std::pow (1.0 - k * k, 0.25);
            const double e = 0.5 * (1.0 - kk) / (1.0 + kk);
            const double e4 = e * e * e * e;
            const double q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
            const int order = numCoefs * 2 + 1;

            for (int idx = 0; idx < numCoefs; ++idx)
            {
                const int c = idx + 1;
                double num = 0.0, den = 0.0, t;
                int i = 0, j = 1;
                do { t = std::pow (q, i * (i + 1)) * std::sin ((i * 2 + 1) * c * pi / order) * j; num += t; j = -j; ++i; }
                while (std::abs (t) > 1.0e-100);
                num *= std::pow (q, 0.25);
                i = 1; j = -1;
                do { t = std::pow (q, i * i) * std::cos (i * 2 * c * pi / order) * j; den += t; j = -j; ++i; }
                while (std::abs (t) > 1.0e-100);
                den += 0.5;
                const double ww = num / den, w2 = ww * ww;
                const double x = std::sqrt ((1.0 - w2 * k) * (1.0 - w2 / k)) / (1.0 + w2);
                const double coef = (1.0 - x) / (1.0 + x);
                (idx % 2 == 0 ? c0 : c1)[(size_t) (idx / 2)] = coef;
            }
        }
    };

    // One channel of the network. process() returns both path outputs.
    class HilbertPair
    {
    public:
        void reset() noexcept
        {
            for (auto* s : { &s0, &s1 })
                for (auto& st : *s) st = {};
            prevIn = 0.0;
        }

        inline void process (const HilbertDesign& d, double x, double& out0, double& out1) noexcept
        {
            out0 = run (d.c0, s0, x);
            out1 = run (d.c1, s1, prevIn);     // z^-1 on path 1
            prevIn = x;
        }

    private:
        struct State { double x1 = 0, x2 = 0, y1 = 0, y2 = 0; };
        using Chain = std::array<State, HilbertDesign::perPath>;

        // section: y[n] = c (x[n] + y[n-2]) - x[n-2]
        static inline double run (const std::array<double, HilbertDesign::perPath>& c, Chain& chain, double x) noexcept
        {
            for (size_t i = 0; i < chain.size(); ++i)
            {
                auto& s = chain[i];
                const double y = c[i] * (x + s.y2) - s.x2;
                s.x2 = s.x1; s.x1 = x;
                s.y2 = s.y1; s.y1 = y;
                x = y;
            }
            return x;
        }

        Chain s0 {}, s1 {};
        double prevIn = 0.0;
    };
}
