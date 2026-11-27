#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include "PhaseRotator.h"
#include "../Config.h"

namespace moonphase
{
    // TRACK ALIGN "FOLLOW": the LF phase rotation of the main track is chosen anew for
    // every kick hit. The engine's lookahead lets it look at the first ~35 ms of each
    // hit (kick on the sidechain, main as it will be heard) before that hit is played;
    // the rotation that makes Kick + Bass sum strongest in the low end (within +-45 deg
    // of the global setting) is glided in just before the hit. The rotation glides
    // (all-pass coefficient), nothing is cross-mixed: no dips, no clicks.
    //
    // Times are absolute input sample indices. prepare() allocates; the rest is realtime-safe.
    class FollowAligner
    {
    public:
        void prepare (double sampleRate, int historySamples)
        {
            sr = sampleRate;
            int size = 1;
            while (size < historySamples) size <<= 1;
            mask = size - 1;
            mainHist.assign ((size_t) size, 0.0f);
            scHist.assign ((size_t) size, 0.0f);
            pre = (int) std::lround (config::followPreMs * 0.001 * sr);
            after = (int) std::lround (config::followWindowMs * 0.001 * sr);
            glide = (int) std::lround (config::followGlideMs * 0.001 * sr);
            preroll = (int) std::lround (0.03 * sr);
            refractory = (int) std::lround (config::followRefractoryMs * 0.001 * sr);
            fastA = 1.0 - std::exp (-1.0 / (0.002 * sr));
            slowA = 1.0 - std::exp (-1.0 / (0.06 * sr));
            lpA = 1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * config::analysisBandHighHz / sr);
            reset();
        }

        void reset() noexcept
        {
            std::fill (mainHist.begin(), mainHist.end(), 0.0f);
            std::fill (scHist.begin(), scHist.end(), 0.0f);
            lp1 = lp2 = fast = slow = 0.0;
            lastOnset = -(1LL << 40);
            pendingCount = 0;
            eventCount = 0;
            currentDeg = -1.0;
        }

        // ---- input side (called per sample with the input of the engine)
        inline void push (long long pos, float mainMono, float scMono) noexcept
        {
            mainHist[(size_t) (pos & mask)] = mainMono;
            scHist[(size_t) (pos & mask)] = scMono;

            // onset detector: fast vs slow envelope of the low-passed sidechain
            lp1 += lpA * (scMono - lp1);
            lp2 += lpA * (lp1 - lp2);
            const double e = lp2 * lp2;
            fast += fastA * (e - fast);
            slow += slowA * (e - slow);
            if (fast > config::followOnsetRatio * slow && fast > 1.0e-6 && pos - lastOnset > refractory)
            {
                lastOnset = pos;
                if (pendingCount < (int) pending.size())
                    pending[(size_t) pendingCount++] = pos;
            }
        }

        // Decides hits whose window is complete. shiftSamples: TRACK ALIGN shift (main is heard
        // at kick time t as main input t - shift). baseDeg / centreHz: the global rotation.
        void decide (long long pos, double shiftSamples, bool invert, double baseDeg, double centreHz) noexcept
        {
            const int sh = (int) std::lround (shiftSamples);
            int keep = 0;
            for (int k = 0; k < pendingCount; ++k)
            {
                const long long t = pending[(size_t) k];
                if (pos < t + after + juce::jmax (0, -sh) + 1) { pending[(size_t) keep++] = t; continue; }
                evaluateHit (t, sh, invert, baseDeg, centreHz);
            }
            pendingCount = keep;
        }

        // ---- output side: rotation target for the sample at kick time `kickTime`
        // Returns true and sets deg when an event starts at or before kickTime.
        bool eventDue (long long kickTime, double& deg) noexcept
        {
            if (eventCount == 0 || events[0].time > kickTime)
                return false;
            deg = events[0].deg;
            for (int k = 1; k < eventCount; ++k) events[(size_t) k - 1] = events[(size_t) k];
            --eventCount;
            return true;
        }

        long long nextEventTime() const noexcept { return eventCount > 0 ? events[0].time : (1LL << 62); }
        int glideSamples() const noexcept { return glide; }
        int lookaheadNeeded() const noexcept { return pre + glide + after; }

        // for the UI / tests
        std::atomic<float> lastDeg { -1.0f };
        std::atomic<float> lastGainDb { 0.0f };
        std::atomic<int> hits { 0 };

    private:
        void evaluateHit (long long t, int sh, bool invert, double baseDeg, double centreHz) noexcept
        {
            const long long start = t - pre - preroll, end = t + after;
            const int len = (int) (end - start);
            if (len <= 0 || len > (int) work.size()) return;

            // low-pass both signals over the window (+ preroll for the filter states)
            double a1 = 0, a2 = 0, b1 = 0, b2 = 0;
            const float sign = invert ? -1.0f : 1.0f;
            for (int i = 0; i < len; ++i)
            {
                const long long ti = start + i;
                const double s = scHist[(size_t) (ti & mask)];
                const double m = sign * mainHist[(size_t) ((ti - sh) & mask)];
                a1 += lpA * (s - a1); a2 += lpA * (a1 - a2);
                b1 += lpA * (m - b1); b2 += lpA * (b1 - b2);
                work[(size_t) i] = (float) a2;
                work2[(size_t) i] = (float) b2;
            }

            const double base = currentDeg < 0.0 ? baseDeg : currentDeg;
            double bestScore = -1.0, bestDeg = base, currentScore = -1.0;
            for (int k = -3; k <= 3; ++k)
            {
                const double deg = juce::jlimit (0.0, 180.0, baseDeg + 15.0 * k);
                const double a = allpassCoefficient (deg, centreHz, sr);
                double x1 = 0, y1 = 0, score = 0;
                for (int i = 0; i < len; ++i)
                {
                    const double x = work2[(size_t) i];
                    const double y = a >= 1.0 ? x : a * x + x1 - a * y1;
                    x1 = x; y1 = y;
                    if (i >= preroll)
                    {
                        const double sum = work[(size_t) i] + y;
                        score += sum * sum;
                    }
                }
                if (score > bestScore) { bestScore = score; bestDeg = deg; }
                if (std::abs (deg - base) < 1.0e-6) currentScore = score;
            }

            // hysteresis: change only for a clear gain over the current rotation
            if (currentScore < 0.0)
                currentScore = bestScore;   // current outside the grid: take the best
            const double gainDb = 10.0 * std::log10 (juce::jmax (bestScore, 1.0e-20) / juce::jmax (currentScore, 1.0e-20));
            const double chosen = gainDb >= config::followMinGainDb ? bestDeg : base;

            currentDeg = chosen;
            lastDeg.store ((float) chosen, std::memory_order_relaxed);
            lastGainDb.store ((float) gainDb, std::memory_order_relaxed);
            hits.fetch_add (1, std::memory_order_relaxed);

            if (eventCount < (int) events.size())
                events[(size_t) eventCount++] = { t - pre - glide, chosen };
        }

        struct Event { long long time; double deg; };

        double sr = 48000.0;
        int mask = 0, pre = 0, after = 0, glide = 0, preroll = 0, refractory = 0;
        double fastA = 0, slowA = 0, lpA = 0, lp1 = 0, lp2 = 0, fast = 0, slow = 0;
        long long lastOnset = 0;
        std::vector<float> mainHist, scHist;
        std::array<float, 32768> work {}, work2 {};
        std::array<long long, 16> pending {};
        int pendingCount = 0;
        std::array<Event, 16> events {};
        int eventCount = 0;
        double currentDeg = -1.0;
    };
}
