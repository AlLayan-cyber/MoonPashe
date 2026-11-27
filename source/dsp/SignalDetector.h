#pragma once

#include <cmath>
#include <algorithm>

namespace moonphase
{
    // Smoothed level detector with hysteresis and hold time, so that the
    // status shown in the UI does not flicker around a threshold (A8).
    // Realtime-safe: no allocation, no locks.
    class SignalDetector
    {
    public:
        enum class Level { Silent, Low, Ok };

        void prepare (double sampleRate, double powerWindowMs, double levelSmoothingMs, double holdMs,
                      float silenceDb, float lowDb, float hysteresisDb) noexcept
        {
            sr = sampleRate > 0.0 ? sampleRate : 44100.0;
            windowSec = powerWindowMs * 0.001;
            smoothingSec = levelSmoothingMs * 0.001;
            holdSamples = (long long) std::llround (holdMs * 0.001 * sr);
            silenceThreshold = silenceDb;
            lowThreshold = lowDb;
            hysteresis = hysteresisDb;
            reset();
        }

        void reset() noexcept
        {
            meanSquare = 0.0;
            levelDb = floorDb;
            current = pending = Level::Silent;
            pendingSamples = 0;
        }

        void process (const float* const* channels, int numChannels, int numSamples) noexcept
        {
            if (numSamples <= 0)
                return;

            double sum = 0.0;
            for (int c = 0; c < numChannels; ++c)
                for (int i = 0; i < numSamples; ++i)
                    sum += (double) channels[c][i] * (double) channels[c][i];

            const double blockMeanSquare = numChannels > 0 ? sum / (double) (numChannels * numSamples) : 0.0;
            const double a = 1.0 - std::exp (-(double) numSamples / (windowSec * sr));
            meanSquare += a * (blockMeanSquare - meanSquare);

            // Second stage in the dB domain: fast enough to notice that audio
            // stopped, smooth enough not to flicker on level fluctuations.
            const double instantDb = 10.0 * std::log10 (std::max (meanSquare, 1.0e-12));
            const double b = 1.0 - std::exp (-(double) numSamples / (smoothingSec * sr));
            levelDb += b * (instantDb - levelDb);

            const Level candidate = classify (getLevelDb());

            if (candidate == current)
            {
                pending = current;
                pendingSamples = 0;
                return;
            }

            if (candidate != pending)
            {
                pending = candidate;
                pendingSamples = 0;
            }

            pendingSamples += numSamples;

            if (pendingSamples >= holdSamples)
            {
                current = candidate;
                pendingSamples = 0;
            }
        }

        float getLevelDb() const noexcept
        {
            return (float) levelDb;
        }

        Level getLevel() const noexcept { return current; }

    private:
        Level classify (float db) const noexcept
        {
            // Leaving a lower state requires exceeding the threshold by the
            // hysteresis; dropping back only needs going below the threshold.
            const float silentBoundary = current == Level::Silent ? silenceThreshold + hysteresis : silenceThreshold;
            const float okBoundary     = current == Level::Ok     ? lowThreshold : lowThreshold + hysteresis;

            if (db < silentBoundary) return Level::Silent;
            if (db < okBoundary)     return Level::Low;
            return Level::Ok;
        }

        static constexpr double floorDb = -120.0;
        double sr = 44100.0, windowSec = 0.05, smoothingSec = 0.15, meanSquare = 0.0, levelDb = floorDb;
        long long holdSamples = 0, pendingSamples = 0;
        float silenceThreshold = -70.0f, lowThreshold = -50.0f, hysteresis = 3.0f;
        Level current = Level::Silent, pending = Level::Silent;
    };
}
