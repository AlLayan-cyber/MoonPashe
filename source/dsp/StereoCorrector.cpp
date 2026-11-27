#include "StereoCorrector.h"
#include <cmath>

namespace moonphase
{
    void StereoCorrector::prepare (double sampleRate, double fadeMs)
    {
        sr = sampleRate;
        fadeSamples = juce::jmax (1, (int) std::lround (fadeMs * 0.001 * sr));
        maxDelayMsValue = 5.0;
        const int maxDelay = latencySamples + (int) std::ceil (maxDelayMsValue * 0.001 * sr) + 2;
        delayL.prepare (1, maxDelay, fadeSamples);
        delayR.prepare (1, maxDelay, fadeSamples);

        xoverDesign.design (sr);
        hilbert.design (sr);
        // one-pole smoothing: ~99 % of a change within the fade time
        smoothCoef = 1.0 - std::exp (-4.6 / (double) fadeSamples);
        bandMixStep = 1.0f / (float) fadeSamples;
        warmSamples = juce::jmax (1, (int) std::lround (0.04 * sr));
        corrCoef = 1.0 / (0.01 * sr);               // ~10 ms
        reset();
    }

    void StereoCorrector::reset() noexcept
    {
        const double d = juce::jlimit (-maxDelayMsValue, maxDelayMsValue, target.delayMs) * 0.001 * sr;
        delayL.setImmediate ((double) latencySamples + juce::jmax (0.0, d), 1.0f);
        delayR.setImmediate ((double) latencySamples + juce::jmax (0.0, -d), 1.0f);
        delayL.reset();
        delayR.reset();

        // after a reset the filters are cold: start without the smooth correction and
        // let it come in through the normal warm-up + crossfade (no transient)
        smoothCurrent = SmoothCorrection();
        transition = Transition::Idle;
        curL.reset(); curR.reset(); nextL.reset(); nextR.reset();
        bandCorr.reset(); smoothCorr.reset();

        xoverL.reset();
        xoverR.reset();
        for (auto& h : hilL) h.reset();
        for (auto& h : hilR) h.reset();

        // jump straight to the targets
        for (int b = 0; b < numStereoBands; ++b)
        {
            auto& st = bands[(size_t) b];
            const double half = 0.5 * target.rotationDeg[(size_t) b] * juce::MathConstants<double>::pi / 180.0;
            st.angleL = -half; st.angleR = half;
            st.cosL = std::cos (st.angleL); st.sinL = std::sin (st.angleL);
            st.cosR = std::cos (st.angleR); st.sinR = std::sin (st.angleR);
            const double bal = target.balanceDb[(size_t) b];
            st.midGain = std::pow (10.0, bal / 40.0);
            st.sideGain = target.widthPercent[(size_t) b] * 0.01 * std::pow (10.0, -bal / 40.0);
        }
        bandMix = 0.0f;
        bandWarmLeft = warmSamples;
    }

    void StereoCorrector::updateDelays() noexcept
    {
        const double d = juce::jlimit (-maxDelayMsValue, maxDelayMsValue, target.delayMs) * 0.001 * sr;
        delayL.setTarget ((double) latencySamples + juce::jmax (0.0, d), 1.0f);
        delayR.setTarget ((double) latencySamples + juce::jmax (0.0, -d), 1.0f);
    }

    void StereoCorrector::process (float* left, float* right, int n) noexcept
    {
        if (n <= 0)
            return;

        // ---- inter-channel delay (and the constant base latency)
        updateDelays();
        {
            float* pl[] = { left };
            float* pr[] = { right };
            juce::AudioBuffer<float> bl (pl, 1, n), br (pr, 1, n);
            delayL.process (bl, 1, n);
            delayR.process (br, 1, n);
        }

        // ---- band targets
        struct Target { double angleL, angleR, mid, side; };
        std::array<Target, numStereoBands> t {};
        for (int b = 0; b < numStereoBands; ++b)
        {
            const double half = 0.5 * target.rotationDeg[(size_t) b] * juce::MathConstants<double>::pi / 180.0;
            const double bal = target.balanceDb[(size_t) b];
            t[(size_t) b] = { -half, half, std::pow (10.0, bal / 40.0),
                              target.widthPercent[(size_t) b] * 0.01 * std::pow (10.0, -bal / 40.0) };
        }
        const float mixTarget = target.bandsNeutral() ? 0.0f : 1.0f;

        // a new smooth correction starts its transition (one at a time)
        if (transition == Transition::Idle && ! (target.smooth == smoothCurrent))
        {
            smoothNext = target.smooth;
            nextL.reset(); nextR.reset();
            smoothCorr.reset();
            transition = smoothNext.active() ? Transition::Warming : Transition::Fading;
            transitionPos = 0;
        }

        std::array<double, numStereoBands> bl {}, br {};
        for (int i = 0; i < n; ++i)
        {
            double xl = left[i], xr = right[i];

            // ---- smooth all-pass correction
            if (transition == Transition::Idle)
            {
                if (smoothCurrent.active())
                {
                    xl = curL.process (smoothCurrent.left, xl);
                    xr = curR.process (smoothCurrent.right, xr);
                }
            }
            else
            {
                const double al = curL.process (smoothCurrent.left, xl), ar = curR.process (smoothCurrent.right, xr);
                const double bl2 = nextL.process (smoothNext.left, xl), br2 = nextR.process (smoothNext.right, xr);
                smoothCorr.add (al, bl2, corrCoef);
                smoothCorr.add (ar, br2, corrCoef);
                if (transition == Transition::Warming)
                {
                    xl = al; xr = ar;
                    if (++transitionPos >= warmSamples) { transition = Transition::Fading; transitionPos = 0; }
                }
                else
                {
                    // the identity has no warm-up: measure its correlation from the first samples on
                    const double rho = smoothNext.active() || transitionPos > 64 ? smoothCorr.rho() : 1.0;
                    double ga, gb;
                    fadeGains ((double) transitionPos / (double) fadeSamples, rho, ga, gb);
                    xl = ga * al + gb * bl2;
                    xr = ga * ar + gb * br2;
                    if (++transitionPos >= fadeSamples)
                    {
                        transition = Transition::Idle;
                        smoothCurrent = smoothNext;
                        std::swap (curL, nextL);
                        std::swap (curR, nextR);
                    }
                }
            }

            xoverL.process (xoverDesign, xl, bl);
            xoverR.process (xoverDesign, xr, br);

            double outL = 0.0, outR = 0.0;
            for (int b = 0; b < numStereoBands; ++b)
            {
                auto& st = bands[(size_t) b];
                const auto& tg = t[(size_t) b];

                // smoothing (trig only while an angle is moving)
                if (st.angleL != tg.angleL || st.angleR != tg.angleR)
                {
                    st.angleL += (tg.angleL - st.angleL) * smoothCoef;
                    st.angleR += (tg.angleR - st.angleR) * smoothCoef;
                    if (std::abs (tg.angleL - st.angleL) < 1.0e-7) st.angleL = tg.angleL;
                    if (std::abs (tg.angleR - st.angleR) < 1.0e-7) st.angleR = tg.angleR;
                    st.cosL = std::cos (st.angleL); st.sinL = std::sin (st.angleL);
                    st.cosR = std::cos (st.angleR); st.sinR = std::sin (st.angleR);
                }
                if (st.midGain != tg.mid)
                {
                    st.midGain += (tg.mid - st.midGain) * smoothCoef;
                    if (std::abs (tg.mid - st.midGain) < 1.0e-9) st.midGain = tg.mid;
                }
                if (st.sideGain != tg.side)
                {
                    st.sideGain += (tg.side - st.sideGain) * smoothCoef;
                    if (std::abs (tg.side - st.sideGain) < 1.0e-9) st.sideGain = tg.side;
                }

                double l0, l1, r0, r1;
                hilL[(size_t) b].process (hilbert, bl[(size_t) b], l0, l1);
                hilR[(size_t) b].process (hilbert, br[(size_t) b], r0, r1);
                const double yl = st.cosL * l0 - st.sinL * l1;
                const double yr = st.cosR * r0 - st.sinR * r1;

                const double m = 0.5 * (yl + yr) * st.midGain;
                const double s = 0.5 * (yl - yr) * st.sideGain;
                outL += m + s;
                outR += m - s;
            }

            if (bandWarmLeft > 0)
                --bandWarmLeft;
            else if (bandMix != mixTarget)
            {
                bandMix = mixTarget > bandMix ? juce::jmin (mixTarget, bandMix + bandMixStep)
                                              : juce::jmax (mixTarget, bandMix - bandMixStep);
            }

            bandCorr.add (xl, outL, corrCoef);
            bandCorr.add (xr, outR, corrCoef);

            if (bandMix >= 1.0f)
            {
                left[i]  = (float) outL;
                right[i] = (float) outR;
            }
            else if (bandMix > 0.0f)
            {
                double ga, gb;
                fadeGains (bandMix, bandCorr.rho(), ga, gb);
                left[i]  = (float) (ga * xl + gb * outL);
                right[i] = (float) (ga * xr + gb * outR);
            }
            else if (transition != Transition::Idle || smoothCurrent.active())
            {
                left[i]  = (float) xl;
                right[i] = (float) xr;
            }
        }
    }
}
