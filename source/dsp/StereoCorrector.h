#pragma once

#include <array>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Crossover6.h"
#include "HilbertPair.h"
#include "FractionalDelayLine.h"
#include "AllpassCascade.h"

namespace moonphase
{
    // Effective STEREO CORRECT settings (AMOUNT already applied).
    struct StereoSettings
    {
        // Inter-channel delay correction, ms. Positive: R is late, so L is delayed by this much.
        double delayMs = 0.0;
        std::array<double, numStereoBands> rotationDeg {};    // R phase relative to L is reduced by this (L -r/2, R +r/2)
        std::array<double, numStereoBands> widthPercent {};   // side gain * 100
        std::array<double, numStereoBands> balanceDb {};      // + = more mid, less side
        SmoothCorrection smooth;                              // smooth (all-pass) L/R phase correction

        StereoSettings() { widthPercent.fill (100.0); }

        bool bandsNeutral() const noexcept
        {
            for (int b = 0; b < numStereoBands; ++b)
                if (rotationDeg[(size_t) b] != 0.0 || widthPercent[(size_t) b] != 100.0 || balanceDb[(size_t) b] != 0.0)
                    return false;
            return true;
        }

        bool neutral() const noexcept { return bandsNeutral() && delayMs == 0.0 && ! smooth.active(); }

        bool operator== (const StereoSettings& o) const noexcept
        {
            return delayMs == o.delayMs && rotationDeg == o.rotationDeg && widthPercent == o.widthPercent && balanceDb == o.balanceDb
                && smooth == o.smooth;
        }
    };

    // STEREO CORRECT DSP (stereo, in place):
    //   inter-channel fractional delay  ->  smooth all-pass correction (L, R)  ->  6-band LR4 crossover  ->  per band:
    //   phase rotation of L/R (90-degree network), Mid/Side width and balance  ->  sum.
    //
    // Constant latency: FractionalDelayLine::halfTaps samples (always, also when neutral).
    // While the band settings are neutral the band path is not heard (output = the
    // delayed input, bit-exact); it keeps running so that its filters are always
    // settled, and switching between the two is a crossfade. All
    // parameter changes are smoothed (no clicks). prepare() allocates; process() is realtime-safe.
    class StereoCorrector
    {
    public:
        static constexpr int latencySamples = FractionalDelayLine::halfTaps;

        void prepare (double sampleRate, double fadeMs);
        void reset() noexcept;
        void setSettings (const StereoSettings& s) noexcept { target = s; }
        const StereoSettings& getSettings() const noexcept { return target; }

        void process (float* left, float* right, int numSamples) noexcept;

        double maxDelayMs() const noexcept { return maxDelayMsValue; }

    private:
        struct BandState
        {
            double angleL = 0, angleR = 0;           // current rotation angles (rad)
            double cosL = 1, sinL = 0, cosR = 1, sinR = 0;
            double midGain = 1, sideGain = 1;
        };

        void updateDelays() noexcept;

        double sr = 48000.0, maxDelayMsValue = 5.0;
        int fadeSamples = 960;
        StereoSettings target;

        FractionalDelayLine delayL, delayR;

        Crossover6::Design xoverDesign;
        HilbertDesign hilbert;
        Crossover6 xoverL, xoverR;
        std::array<HilbertPair, numStereoBands> hilL, hilR;
        std::array<BandState, numStereoBands> bands {};
        // smooth correction: a new cascade warms up silently, then crossfades in
        enum class Transition { Idle, Warming, Fading };
        SmoothCorrection smoothCurrent, smoothNext;
        AllpassCascadeState curL, curR, nextL, nextR;
        Transition transition = Transition::Idle;
        int transitionPos = 0, warmSamples = 0;

        double smoothCoef = 0.0;                    // one-pole smoothing per sample
        float bandMix = 0.0f;                       // 0 = delayed input, 1 = band path
        float bandMixStep = 0.0f;
        int bandWarmLeft = 0;                       // after a reset the band filters warm up before they are heard

        // Running correlation of the two signals of each crossfade (band path vs. its
        // input, old vs. new smooth cascade): the fades keep the level for any correlation.
        struct Corr
        {
            double ea = 0, eb = 0, c = 0;
            void add (double a, double b, double k) noexcept { ea += k * (a * a - ea); eb += k * (b * b - eb); c += k * (a * b - c); }
            double rho() const noexcept { return (ea > 1.0e-14 && eb > 1.0e-14) ? juce::jlimit (-1.0, 1.0, c / std::sqrt (ea * eb)) : 1.0; }
            void reset() noexcept { ea = eb = c = 0; }
        };
        Corr bandCorr, smoothCorr;
        double corrCoef = 0.002;
        static void fadeGains (double t, double rho, double& ga, double& gb) noexcept
        {
            const double pi = 3.141592653589793;
            const double a = std::cos (0.5 * pi * t), b = std::sin (0.5 * pi * t);
            const double k = 1.0 / std::sqrt (juce::jmax (0.25, a * a + b * b + 2.0 * a * b * rho));
            ga = k * a;
            gb = k * b;
        }
    };
}
