#pragma once

#include <array>
#include <cmath>
#include <complex>

namespace moonphase
{
    // Cascade of second-order all-pass sections, one per channel, for the
    // "smooth" STEREO phase correction: the relative phase of L and R is changed
    // continuously over frequency, and every channel keeps an exactly flat
    // magnitude response (no crossover, so no dips between bands).
    //
    // Section:  A(z) = (a2 + a1 z^-1 + z^-2) / (1 + a1 z^-1 + a2 z^-2)
    // Phase:    phi(w) = -2w - 2 arg D(e^jw),  D = 1 + a1 e^-jw + a2 e^-2jw
    struct AllpassSection
    {
        double a1 = 0.0, a2 = 0.0;
        bool operator== (const AllpassSection& o) const noexcept { return a1 == o.a1 && a2 == o.a2; }
    };

    struct AllpassCascade
    {
        static constexpr int maxSections = 4;
        std::array<AllpassSection, maxSections> s {};
        int n = 0;

        bool operator== (const AllpassCascade& o) const noexcept
        {
            if (n != o.n) return false;
            for (int i = 0; i < n; ++i)
                if (! (s[(size_t) i] == o.s[(size_t) i])) return false;
            return true;
        }

        static double sectionPhase (const AllpassSection& sec, double w) noexcept
        {
            const std::complex<double> d = 1.0 + sec.a1 * std::polar (1.0, -w) + sec.a2 * std::polar (1.0, -2.0 * w);
            return -2.0 * w - 2.0 * std::arg (d);
        }

        double phase (double w) const noexcept
        {
            double p = 0.0;
            for (int i = 0; i < n; ++i) p += sectionPhase (s[(size_t) i], w);
            return p;
        }
    };

    // Relative correction: L passes `left`, R passes `right`.
    struct SmoothCorrection
    {
        AllpassCascade left, right;
        bool active() const noexcept { return left.n > 0 || right.n > 0; }
        bool operator== (const SmoothCorrection& o) const noexcept { return left == o.left && right == o.right; }
        // phase(L) - phase(R) added by the correction at angular frequency w
        double relativePhase (double w) const noexcept { return left.phase (w) - right.phase (w); }
    };

    // Realtime state of one cascade (transposed direct form II, double).
    class AllpassCascadeState
    {
    public:
        void reset() noexcept { for (auto& z : st) z = {}; }

        inline double process (const AllpassCascade& c, double x) noexcept
        {
            for (int i = 0; i < c.n; ++i)
            {
                const auto& sec = c.s[(size_t) i];
                auto& z = st[(size_t) i];
                const double y = sec.a2 * x + z.z1;
                z.z1 = sec.a1 * x - sec.a1 * y + z.z2;
                z.z2 = x - sec.a2 * y;
                x = y;
            }
            return x;
        }

    private:
        struct Z { double z1 = 0.0, z2 = 0.0; };
        std::array<Z, AllpassCascade::maxSections> st {};
    };
}
