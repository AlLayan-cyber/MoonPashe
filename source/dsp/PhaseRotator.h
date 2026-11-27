#pragma once

#include <cmath>
#include <juce_audio_basics/juce_audio_basics.h>

namespace moonphase
{
    // A4: low-frequency phase rotation with a first-order all-pass,
    //   H(z) = (a + z^-1) / (1 + a z^-1),  phase(f) = -2 atan (tan (pi f / sr) / K),
    // tuned so that the phase at `centreHz` is exactly -rotationDeg.
    // rotation 0 -> a = 1 -> H = 1 exactly (transparent); 180 -> a = -1 -> H = -1.
    // No latency, magnitude response is flat (all-pass).
    inline double allpassCoefficient (double rotationDeg, double centreHz, double sampleRate) noexcept
    {
        const double pi = juce::MathConstants<double>::pi;
        const double theta = juce::jlimit (0.0, 180.0, rotationDeg) * pi / 180.0;
        if (theta < 1.0e-6)
            return 1.0;
        if (theta > pi - 1.0e-6)
            return -1.0;

        const double f = juce::jlimit (1.0, 0.45 * sampleRate, centreHz);
        const double k = std::tan (pi * f / sampleRate) / std::tan (0.5 * theta);
        return (k - 1.0) / (k + 1.0);
    }

    // Phase lag (degrees, positive = lag) of the all-pass at frequency f.
    inline double allpassPhaseLagDeg (double a, double f, double sampleRate) noexcept
    {
        const double pi = juce::MathConstants<double>::pi;
        if (a >= 1.0) return 0.0;
        if (a <= -1.0) return 180.0;
        const double k = (1.0 + a) / (1.0 - a);
        return 2.0 * std::atan (std::tan (pi * f / sampleRate) / k) * 180.0 / pi;
    }

    // Offline helper (analysis): in-place filtering with a fixed coefficient.
    inline void applyAllpass (float* x, int n, double a) noexcept
    {
        double x1 = 0.0, y1 = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double y = a * x[i] + x1 - a * y1;
            x1 = x[i];
            y1 = y;
            x[i] = (float) y;
        }
    }

    // Realtime rotator. A change glides in the ANGLE domain (the coefficient is
    // recomputed per sample while gliding): the phase moves evenly over the glide.
    // Gliding the coefficient itself would be very uneven at low frequencies (most of
    // a change near 0 deg would happen within a few samples: a click).
    // Below minFilterDeg the filter itself stays at minFilterDeg and is blended with the
    // input (phase ~ blend * minFilterDeg, level change < 0.4 %): for tiny angles the
    // all-pass pole moves next to z = -1, where any change rings at Nyquist.
    class PhaseRotator
    {
    public:
        static constexpr int maxChannels = 8;

        void prepare (double sampleRate, int fadeSamples)
        {
            sr = sampleRate;
            defaultRamp = juce::jmax (1, fadeSamples);
            angle = targetDeg;
            centre = targetHz;
            stepsLeft = 0;
            updateCoefficient();
            reset();
        }

        void reset() noexcept
        {
            for (int c = 0; c < maxChannels; ++c)
                x1[c] = y1[c] = 0.0;
            angle = targetDeg;
            centre = targetHz;
            stepsLeft = 0;
            updateCoefficient();
        }

        // rampSamples > 0: glide length for this change (default: the fade length)
        void setTarget (double rotationDeg, double centreHz, int rampSamples = 0) noexcept
        {
            if (rotationDeg != targetDeg || centreHz != targetHz)
            {
                targetDeg = rotationDeg;
                targetHz = centreHz;
                stepsLeft = rampSamples > 0 ? rampSamples : defaultRamp;
                angleStep = (targetDeg - angle) / stepsLeft;
                centreStep = (targetHz - centre) / stepsLeft;
            }
        }

        bool isTransparent() const noexcept { return stepsLeft == 0 && angle <= 0.0; }

        void process (juce::AudioBuffer<float>& io, int numChannels, int numSamples) noexcept
        {
            numChannels = juce::jmin (numChannels, io.getNumChannels(), maxChannels);

            if (isTransparent())
            {
                // Keep the state consistent with an identity filter (y = x).
                for (int c = 0; c < numChannels; ++c)
                    if (numSamples > 0)
                        x1[c] = y1[c] = io.getSample (c, numSamples - 1);
                return;
            }

            for (int i = 0; i < numSamples; ++i)
            {
                if (stepsLeft > 0)
                {
                    if (--stepsLeft == 0) { angle = targetDeg; centre = targetHz; }
                    else { angle += angleStep; centre += centreStep; }
                    updateCoefficient();
                }
                const double a = coef, w = blend;
                for (int c = 0; c < numChannels; ++c)
                {
                    float* s = io.getWritePointer (c);
                    const double x = s[i];
                    const double y = a * x + x1[c] - a * y1[c];
                    x1[c] = x;
                    y1[c] = y;
                    s[i] = (float) (w >= 1.0 ? y : x + w * (y - x));
                }
            }
        }

    private:
        static constexpr double minFilterDeg = 10.0;

        void updateCoefficient() noexcept
        {
            coef = allpassCoefficient (juce::jmax (minFilterDeg, angle), centre, sr);
            blend = juce::jlimit (0.0, 1.0, angle / minFilterDeg);
        }

        double blend = 1.0;
        double sr = 48000.0, targetDeg = 0.0, targetHz = 60.0;
        double angle = 0.0, centre = 60.0, angleStep = 0.0, centreStep = 0.0, coef = 1.0;
        int defaultRamp = 1, stepsLeft = 0;
        double x1[maxChannels] {}, y1[maxChannels] {};
    };
}
