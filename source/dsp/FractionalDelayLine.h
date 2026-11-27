#pragma once

#include <cmath>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>

namespace moonphase
{
    // Multichannel fractional delay with a Kaiser-windowed sinc interpolator
    // (64 taps, 1024 sub-sample phases with linear interpolation between them).
    // Integer delays are exact (the kernel is a pure delta at fraction 0).
    //
    // Changes of delay and/or polarity are applied as a short crossfade between
    // the old and the new reading (no clicks, no Doppler while a knob moves). The
    // crossfade keeps the level: its gains follow the measured correlation of the
    // two readings (linear for identical ones, constant power for unrelated ones).
    // A minimum delay of halfTaps samples is needed for the interpolator.
    //
    // prepare() allocates; process() is realtime-safe.
    class FractionalDelayLine
    {
    public:
        static constexpr int halfTaps = 32;
        static constexpr int numTaps = 2 * halfTaps;
        static constexpr int numPhases = 1024;

        FractionalDelayLine() { buildTable(); }

        void prepare (int numChannels, int maxDelaySamples, int fadeSamples)
        {
            int size = 1;
            while (size < maxDelaySamples + numTaps + 2)
                size <<= 1;
            mask = size - 1;
            buffer.setSize (juce::jmax (1, numChannels), size);
            fadeLength = juce::jmax (1, fadeSamples);
            maxDelay = (double) maxDelaySamples;
            reset();
        }

        void reset() noexcept
        {
            buffer.clear();
            writePos = 0;
            current = target;
            fading = false;
            fadePos = 0;
        }

        // delaySamples is clamped to [halfTaps, maxDelay]; sign = +1 or -1.
        void setTarget (double delaySamples, float sign) noexcept
        {
            target = { juce::jlimit ((double) halfTaps, maxDelay, delaySamples), sign < 0.0f ? -1.0f : 1.0f };
        }

        void setImmediate (double delaySamples, float sign) noexcept
        {
            setTarget (delaySamples, sign);
            current = target;
            fading = false;
        }

        double getCurrentDelay() const noexcept { return current.delay; }
        bool isFading() const noexcept { return fading; }

        void process (juce::AudioBuffer<float>& io, int numChannels, int numSamples) noexcept
        {
            numChannels = juce::jmin (numChannels, io.getNumChannels(), buffer.getNumChannels());

            for (int i = 0; i < numSamples; ++i)
            {
                if (! fading && ! (target == current))
                {
                    fading = true;
                    fadePos = 0;
                    from = current;
                    to = target;
                    fadeRho = historyCorrelation (numChannels);
                }

                if (! fading)
                {
                    for (int c = 0; c < numChannels; ++c)
                    {
                        float* s = io.getWritePointer (c);
                        buffer.getWritePointer (c)[writePos] = s[i];
                        s[i] = current.sign * read (c, current.delay);
                    }
                }
                else
                {
                    float va[maxFadeChannels], vb[maxFadeChannels];
                    const int nc = juce::jmin (numChannels, maxFadeChannels);
                    for (int c = 0; c < numChannels; ++c)
                    {
                        float* s = io.getWritePointer (c);
                        buffer.getWritePointer (c)[writePos] = s[i];
                        if (c < nc)
                        {
                            va[c] = from.sign * read (c, from.delay);
                            vb[c] = to.sign * read (c, to.delay);
                        }
                    }
                    const double rho = fadeRho;
                    const double t = (double) fadePos / (double) fadeLength;
                    const double ga = std::cos (0.5 * juce::MathConstants<double>::pi * t);
                    const double gb = std::sin (0.5 * juce::MathConstants<double>::pi * t);
                    const double k = 1.0 / std::sqrt (juce::jmax (0.25, ga * ga + gb * gb + 2.0 * ga * gb * rho));
                    for (int c = 0; c < nc; ++c)
                        io.getWritePointer (c)[i] = (float) (k * (ga * va[c] + gb * vb[c]));
                }

                if (fading && ++fadePos >= fadeLength)
                {
                    fading = false;
                    current = to;
                }

                writePos = (writePos + 1) & mask;
            }
        }

        // Kernel value for tests: tap i (0..numTaps-1) at fraction f in [0, 1).
        float kernel (int tap, double fraction) const noexcept { return interpolatedCoeff (tap, fraction); }

    private:
        struct Setting
        {
            double delay = (double) halfTaps;
            float sign = 1.0f;
            bool operator== (const Setting& o) const noexcept { return delay == o.delay && sign == o.sign; }
        };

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

        // table[p * numTaps + i] = h(i - halfTaps + 1 - p / numPhases): sample at
        // offset t = floor(d) - halfTaps + 1 + i contributes with h(t - d).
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
                    const double u = (i - halfTaps + 1) - f;      // distance from the ideal position
                    double v = 0.0;
                    if (std::abs (u) < 1.0e-12)
                        v = 1.0;
                    else if (std::abs (u) < halfTaps)
                    {
                        const double x = u / halfTaps;
                        const double w = besselI0 (beta * std::sqrt (1.0 - x * x)) / i0Beta;
                        v = std::sin (juce::MathConstants<double>::pi * u) / (juce::MathConstants<double>::pi * u) * w;
                    }
                    table[(size_t) (p * numTaps + i)] = (float) v;
                }
            }
        }

        float interpolatedCoeff (int tap, double fraction) const noexcept
        {
            const double pos = fraction * numPhases;
            const int p = juce::jlimit (0, numPhases - 1, (int) pos);
            const float t = (float) (pos - p);
            const float c0 = table[(size_t) (p * numTaps + tap)];
            const float c1 = table[(size_t) ((p + 1) * numTaps + tap)];
            return c0 + t * (c1 - c0);
        }

        // y = sum_t x[n - t] * h(t - d), t = floor(d) - halfTaps + 1 .. floor(d) + halfTaps
        float read (int channel, double delay) const noexcept
        {
            const double fl = std::floor (delay);
            const int di = (int) fl;
            const double f = delay - fl;
            const float* line = buffer.getReadPointer (channel);

            const double pos = f * numPhases;
            const int p = juce::jmin (numPhases - 1, (int) pos);
            const float t = (float) (pos - p);
            const float* c0 = table.data() + p * numTaps;
            const float* c1 = c0 + numTaps;

            float acc = 0.0f;
            int idx = writePos - (di - halfTaps + 1);
            if (t == 0.0f)
            {
                for (int i = 0; i < numTaps; ++i, --idx)
                    acc += line[idx & mask] * c0[i];
            }
            else
            {
                for (int i = 0; i < numTaps; ++i, --idx)
                    acc += line[idx & mask] * (c0[i] + t * (c1[i] - c0[i]));
            }
            return acc;
        }

        std::vector<float> table;
        juce::AudioBuffer<float> buffer;
        int mask = 0, writePos = 0, fadeLength = 1, fadePos = 0;
        double maxDelay = 0.0;
        Setting current, target, from, to;
        bool fading = false;
        static constexpr int maxFadeChannels = 8;
        double fadeRho = 1.0;                    // correlation of the old and new reading, fixed for one fade

        // Correlation of the two readings over the recent history (nearest-sample reads):
        // known before the fade starts, so the fade gains are smooth.
        double historyCorrelation (int numChannels) const noexcept
        {
            const int span = juce::jmin (historySpan, mask - (int) std::ceil (juce::jmax (from.delay, to.delay)) - numTaps);
            if (span < 16)
                return 1.0;
            const int da = (int) std::lround (from.delay), db = (int) std::lround (to.delay);
            double ea = 0.0, eb = 0.0, c = 0.0;
            for (int ch = 0; ch < juce::jmin (numChannels, buffer.getNumChannels()); ++ch)
            {
                const float* line = buffer.getReadPointer (ch);
                for (int m = 1; m <= span; ++m)
                {
                    const double a = from.sign * line[(writePos - da - m) & mask];
                    const double b = to.sign * line[(writePos - db - m) & mask];
                    ea += a * a; eb += b * b; c += a * b;
                }
            }
            return (ea > 1.0e-14 && eb > 1.0e-14) ? juce::jlimit (-1.0, 1.0, c / std::sqrt (ea * eb)) : 1.0;
        }
        static constexpr int historySpan = 480;
    };
}
