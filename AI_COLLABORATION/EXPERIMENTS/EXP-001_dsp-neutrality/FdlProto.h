#pragma once
// Prototype of FractionalDelayLine's interpolator (same table, same indexing, same
// float arithmetic as source/dsp/FractionalDelayLine.h), with the two candidate fixes
// switchable. No fades: a fixed delay per instance (that is all task A needs).
//
//   exactTable  (solution A): phase rows 0 and numPhases hold an exact delta (1 at the
//                             centre, exact 0 elsewhere); every other row unchanged.
//   directRead  (solution B): if the fraction is exactly 0, the ring-buffer sample is
//                             returned directly (no convolution).

#include <cmath>
#include <vector>

namespace research
{
    class FdlProto
    {
    public:
        static constexpr int halfTaps = 32, numTaps = 64, numPhases = 1024;

        FdlProto (bool exactTable, bool directRead) : exact (exactTable), direct (directRead) { buildTable(); }

        void prepare (int maxDelay)
        {
            int size = 1;
            while (size < maxDelay + numTaps + 2) size <<= 1;
            mask = size - 1;
            line.assign ((size_t) size, 0.0f);
            writePos = 0;
        }

        // same order as FractionalDelayLine::process: write, then read
        float processSample (float x, double delay) noexcept
        {
            line[(size_t) writePos] = x;
            const float y = read (delay);
            writePos = (writePos + 1) & mask;
            return y;
        }

        const std::vector<float>& tableData() const { return table; }

    private:
        static double besselI0 (double x)
        {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 50; ++k)
            {
                term *= (x / (2.0 * k)) * (x / (2.0 * k));
                sum += term;
                if (term < 1.0e-12 * sum) break;
            }
            return sum;
        }

        void buildTable()
        {
            constexpr double beta = 8.0;
            const double i0Beta = besselI0 (beta);
            table.resize ((size_t) ((numPhases + 1) * numTaps));
            for (int p = 0; p <= numPhases; ++p)
            {
                const double f = (double) p / numPhases;
                for (int i = 0; i < numTaps; ++i)
                {
                    const double u = (i - halfTaps + 1) - f;
                    double v = 0.0;
                    if (std::abs (u) < 1.0e-12)
                        v = 1.0;
                    else if (exact && (p == 0 || p == numPhases))
                        v = 0.0;                                   // solution A: integer rows = exact delta
                    else if (std::abs (u) < halfTaps)
                    {
                        const double x = u / halfTaps;
                        const double w = besselI0 (beta * std::sqrt (1.0 - x * x)) / i0Beta;
                        v = std::sin (3.14159265358979323846 * u) / (3.14159265358979323846 * u) * w;
                    }
                    table[(size_t) (p * numTaps + i)] = (float) v;
                }
            }
        }

        float read (double delay) const noexcept
        {
            const double fl = std::floor (delay);
            const int di = (int) fl;
            const double f = delay - fl;
            if (direct && f == 0.0)
                return line[(size_t) ((writePos - di) & mask)];     // solution B (centre tap of the loop below)

            const double pos = f * numPhases;
            const int p = std::min (numPhases - 1, (int) pos);
            const float t = (float) (pos - p);
            const float* c0 = table.data() + p * numTaps;
            const float* c1 = c0 + numTaps;
            float acc = 0.0f;
            int idx = writePos - (di - halfTaps + 1);
            if (t == 0.0f)
                for (int i = 0; i < numTaps; ++i, --idx) acc += line[(size_t) (idx & mask)] * c0[i];
            else
                for (int i = 0; i < numTaps; ++i, --idx) acc += line[(size_t) (idx & mask)] * (c0[i] + t * (c1[i] - c0[i]));
            return acc;
        }

        bool exact, direct;
        std::vector<float> table, line;
        int mask = 0, writePos = 0;
    };
}
