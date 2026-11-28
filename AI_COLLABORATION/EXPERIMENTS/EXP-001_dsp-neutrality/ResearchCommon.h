#pragma once
// MOON PHASE DSP research - shared helpers (double precision, offline only).

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>
#include <random>
#include <string>
#include <vector>

namespace research
{
    using cd = std::complex<double>;
    constexpr double pi = 3.14159265358979323846;

    // ---- iterative radix-2 FFT (double)
    inline void fft (std::vector<cd>& a, bool inverse = false)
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
            const double ang = 2.0 * pi / (double) len * (inverse ? 1.0 : -1.0);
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
        if (inverse) for (auto& x : a) x /= (double) n;
    }

    // Complex response H(f) of an impulse response at one frequency (exact DTFT sum).
    inline cd dtft (const std::vector<double>& h, double f, double sr)
    {
        cd s (0.0, 0.0);
        const double w = 2.0 * pi * f / sr;
        for (size_t n = 0; n < h.size(); ++n) s += h[n] * std::polar (1.0, -w * (double) n);
        return s;
    }

    // Unwrapped phase over an increasing frequency list.
    inline std::vector<double> unwrapPhase (const std::vector<cd>& H)
    {
        std::vector<double> ph (H.size());
        double prev = 0.0, offset = 0.0;
        for (size_t i = 0; i < H.size(); ++i)
        {
            double p = std::arg (H[i]);
            if (i > 0)
            {
                while (p + offset - prev > pi) offset -= 2.0 * pi;
                while (p + offset - prev < -pi) offset += 2.0 * pi;
            }
            ph[i] = p + offset;
            prev = ph[i];
        }
        return ph;
    }

    // Group delay (s) by the derivative of the unwrapped phase, at f (central difference).
    inline double groupDelay (const std::vector<double>& h, double f, double sr)
    {
        const double df = std::max (0.01, f * 1.0e-4);
        const cd a = dtft (h, f - df, sr), b = dtft (h, f + df, sr);
        double dphi = std::arg (b / a);
        return -dphi / (2.0 * pi * 2.0 * df);
    }

    inline double db (double x) { return 20.0 * std::log10 (std::max (x, 1.0e-30)); }

    inline std::vector<double> logFreqs (double lo, double hi, int n)
    {
        std::vector<double> f ((size_t) n);
        for (int i = 0; i < n; ++i) f[(size_t) i] = lo * std::pow (hi / lo, i / (double) (n - 1));
        return f;
    }

    // ---- tiny SVG line plot (log x), several series
    struct Series { std::string name; std::vector<double> x, y; std::string colour; };
    inline void svgPlot (const std::string& path, const std::string& title, const std::string& xLabel, const std::string& yLabel,
                         const std::vector<Series>& series, bool logX, double yMin, double yMax)
    {
        const double W = 760, H = 380, L = 70, R = 20, T = 40, B = 50;
        auto xMap = [&] (double x, double x0, double x1)
        {
            if (logX) return L + (std::log10 (x) - std::log10 (x0)) / (std::log10 (x1) - std::log10 (x0)) * (W - L - R);
            return L + (x - x0) / (x1 - x0) * (W - L - R);
        };
        auto yMap = [&] (double y) { return T + (yMax - std::clamp (y, yMin, yMax)) / (yMax - yMin) * (H - T - B); };
        double x0 = 1e300, x1 = -1e300;
        for (auto& s : series) for (double v : s.x) { x0 = std::min (x0, v); x1 = std::max (x1, v); }
        std::ofstream o (path);
        o << "<svg xmlns='http://www.w3.org/2000/svg' width='" << W << "' height='" << H << "' font-family='Arial' font-size='12'>"
          << "<rect width='100%' height='100%' fill='white'/>"
          << "<text x='" << W / 2 << "' y='22' text-anchor='middle' font-size='14' font-weight='bold'>" << title << "</text>";
        for (int k = 0; k <= 4; ++k)
        {
            const double yv = yMin + (yMax - yMin) * k / 4.0, yy = yMap (yv);
            o << "<line x1='" << L << "' x2='" << W - R << "' y1='" << yy << "' y2='" << yy << "' stroke='#ddd'/>"
              << "<text x='" << L - 6 << "' y='" << yy + 4 << "' text-anchor='end'>" << std::round (yv * 100) / 100 << "</text>";
        }
        if (logX)
            for (double d = std::pow (10.0, std::floor (std::log10 (x0))); d <= x1; d *= 10.0)
                if (d >= x0)
                {
                    const double xx = xMap (d, x0, x1);
                    o << "<line x1='" << xx << "' x2='" << xx << "' y1='" << T << "' y2='" << H - B << "' stroke='#ddd'/>"
                      << "<text x='" << xx << "' y='" << H - B + 16 << "' text-anchor='middle'>" << d << "</text>";
                }
        o << "<text x='" << W / 2 << "' y='" << H - 10 << "' text-anchor='middle'>" << xLabel << "</text>"
          << "<text x='16' y='" << H / 2 << "' transform='rotate(-90 16 " << H / 2 << ")' text-anchor='middle'>" << yLabel << "</text>";
        int li = 0;
        for (auto& s : series)
        {
            o << "<polyline fill='none' stroke='" << s.colour << "' stroke-width='1.6' points='";
            for (size_t i = 0; i < s.x.size(); ++i) o << xMap (s.x[i], x0, x1) << "," << yMap (s.y[i]) << " ";
            o << "'/><text x='" << L + 10 << "' y='" << T + 16 + 16 * li << "' fill='" << s.colour << "'>" << s.name << "</text>";
            ++li;
        }
        o << "</svg>";
    }

    struct Csv
    {
        std::ofstream o;
        explicit Csv (const std::string& p) : o (p) {}
        template <typename... A> void row (A... a) { bool first = true; ((o << (first ? "" : ",") << a, first = false), ...); o << "\n"; }
    };
}
