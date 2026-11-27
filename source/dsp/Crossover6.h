#pragma once

#include <array>
#include <cmath>
#include "../analysis/StereoAnalyzer.h"

namespace moonphase
{
    // Six-band Linkwitz-Riley (LR4) crossover without latency (A6), one channel.
    // Bands are split serially from the bottom; each lower band is passed through
    // the all-passes of the crossovers above it, so that every band carries the
    // same phase and the sum of all bands = AP(80) AP(200) AP(500) AP(1k) AP(5k) x:
    // flat magnitude, a known all-pass phase. Identical on L and R, so the
    // inter-channel phase is not touched by the crossover.
    class Crossover6
    {
    public:
        static constexpr int numBands = numStereoBands;
        static constexpr int numSplits = numBands - 1;

        struct Coefs { double b0, b1, b2, a1, a2; };

        struct Design
        {
            std::array<Coefs, numSplits> lp {}, hp {}, ap {};

            void design (double sr)
            {
                for (int i = 0; i < numSplits; ++i)
                {
                    const double fc = stereoBandEdgesHz[(size_t) i + 1];
                    const double w = std::tan (3.141592653589793 * std::min (fc, 0.45 * sr) / sr);
                    const double w2 = w * w, r2 = std::sqrt (2.0) * w;
                    const double n = 1.0 / (1.0 + r2 + w2);
                    const double a1 = 2.0 * (w2 - 1.0) * n, a2 = (1.0 - r2 + w2) * n;
                    lp[(size_t) i] = { w2 * n, 2.0 * w2 * n, w2 * n, a1, a2 };
                    hp[(size_t) i] = { n, -2.0 * n, n, a1, a2 };
                    ap[(size_t) i] = { a2, a1, 1.0, a1, a2 };   // (1 - sqrt2 s + s^2) / (1 + sqrt2 s + s^2)
                }
            }
        };

        void reset() noexcept
        {
            for (auto& s : lpState) s = {};
            for (auto& s : hpState) s = {};
            for (auto& s : apState) s = {};
        }

        inline void process (const Design& d, double x, std::array<double, numBands>& bands) noexcept
        {
            double rest = x;
            for (int i = 0; i < numSplits; ++i)
            {
                double lo = biquad (d.lp[(size_t) i], lpState[(size_t) (2 * i)], rest);
                lo = biquad (d.lp[(size_t) i], lpState[(size_t) (2 * i + 1)], lo);
                double hi = biquad (d.hp[(size_t) i], hpState[(size_t) (2 * i)], rest);
                hi = biquad (d.hp[(size_t) i], hpState[(size_t) (2 * i + 1)], hi);
                bands[(size_t) i] = lo;
                rest = hi;
            }
            bands[numBands - 1] = rest;

            // phase compensation: band b passes the all-passes of splits b+1 .. numSplits-1
            int k = 0;
            for (int b = 0; b < numSplits - 1; ++b)
                for (int s = b + 1; s < numSplits; ++s)
                    bands[(size_t) b] = biquad (d.ap[(size_t) s], apState[(size_t) k++], bands[(size_t) b]);
        }

    private:
        struct State { double z1 = 0, z2 = 0; };

        static inline double biquad (const Coefs& c, State& s, double x) noexcept
        {
            const double y = c.b0 * x + s.z1;
            s.z1 = c.b1 * x - c.a1 * y + s.z2;
            s.z2 = c.b2 * x - c.a2 * y;
            return y;
        }

        std::array<State, 2 * numSplits> lpState {}, hpState {};
        std::array<State, numSplits * (numSplits - 1) / 2> apState {};
    };
}
