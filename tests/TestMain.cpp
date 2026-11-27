// MOON PHASE - console test runner (stage 1).
// Runs the real processor without a host and checks routing, latency,
// transparency, signal statuses, click-free switching and state restore.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <random>
#include <complex>
#include <tuple>

#include "PluginProcessor.h"
#include "Parameters.h"
#include "Config.h"
#include "PluginEditor.h"
#include "ai/BandAdvisor.h"

using namespace moonphase;
using Signal = std::vector<std::vector<float>>;

namespace
{
    int failures = 0, checks = 0;

    void check (bool ok, const juce::String& what)
    {
        ++checks;
        if (! ok)
        {
            ++failures;
            std::cout << "  FAIL: " << what << "\n";
        }
    }

    void section (const char* name) { std::cout << "[" << name << "]\n"; }

    const char* statusName (SignalStatus s)
    {
        switch (s)
        {
            case SignalStatus::BlockOff:              return "BlockOff";
            case SignalStatus::WaitingForAudio:       return "WaitingForAudio";
            case SignalStatus::SignalTooLow:          return "SignalTooLow";
            case SignalStatus::SidechainNotConnected: return "SidechainNotConnected";
            case SignalStatus::SidechainSilent:       return "SidechainSilent";
            case SignalStatus::NeedsStereo:           return "NeedsStereo";
            case SignalStatus::SignalOk:              return "SignalOk";
        }
        return "?";
    }

    Signal makeSilence (int ch, int n) { return Signal ((size_t) ch, std::vector<float> ((size_t) n, 0.0f)); }

    Signal makeSine (int ch, int n, double sr, double freq, float amp)
    {
        auto s = makeSilence (ch, n);
        for (int c = 0; c < ch; ++c)
            for (int i = 0; i < n; ++i)
                s[(size_t) c][(size_t) i] = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * freq * i / sr + c * 0.3);
        return s;
    }

    Signal makeNoise (int ch, int n, float amp, unsigned seed)
    {
        std::mt19937 rng (seed);
        std::uniform_real_distribution<float> dist (-amp, amp);
        auto s = makeSilence (ch, n);
        for (auto& c : s)
            for (auto& x : c)
                x = dist (rng);
        return s;
    }

    float ampForDbfs (float db) { return std::sqrt (2.0f) * std::pow (10.0f, db / 20.0f); } // sine: ms = A^2/2

    struct Harness
    {
        std::unique_ptr<MoonPhaseAudioProcessor> p;
        double sr;

        Harness (double sampleRate, int blockSize, bool sidechainConnected, bool taOn, bool scOn,
                 bool monoMain = false, bool bypass = false, bool original = false)
            : p (std::make_unique<MoonPhaseAudioProcessor>()), sr (sampleRate)
        {
            auto layout = p->getBusesLayout();
            if (monoMain)
            {
                layout.inputBuses.getReference (0) = juce::AudioChannelSet::mono();
                layout.outputBuses.getReference (0) = juce::AudioChannelSet::mono();
            }
            if (! sidechainConnected)
                layout.inputBuses.getReference (1) = juce::AudioChannelSet::disabled();
            const bool layoutOk = p->setBusesLayout (layout);
            check (layoutOk, "test bus layout accepted");

            set (param::trackAlignOn, taOn);
            set (param::stereoOn, scOn);
            set (param::bypass, bypass);
            set (param::listenOriginal, original);
            p->prepareToPlay (sampleRate, blockSize);
        }

        void set (const char* id, bool v)
        {
            p->getState().getParameter (id)->setValueNotifyingHost (v ? 1.0f : 0.0f);
        }

        int mainChannels() const { return p->getMainBusNumInputChannels(); }

        // Processes `main` (and optional sidechain) in blocks; returns the main output.
        // `onBlock(pos)` is called before each block (for toggling parameters).
        Signal run (const Signal& main, const Signal* sc, const std::function<int()>& nextBlock,
                    const std::function<void (int)>& onBlock = {})
        {
            const int n = (int) main[0].size();
            const int numMain = mainChannels();
            const int numIn = p->getTotalNumInputChannels();
            const int numOut = p->getTotalNumOutputChannels();
            const int scChannels = numIn - numMain;
            const int bufferChannels = juce::jmax (numIn, numOut);

            Signal out = makeSilence (numMain, n);
            juce::MidiBuffer midi;

            for (int pos = 0; pos < n;)
            {
                const int len = juce::jmin (nextBlock(), n - pos);
                if (onBlock) onBlock (pos);

                juce::AudioBuffer<float> buffer (bufferChannels, len);
                buffer.clear();
                for (int c = 0; c < numMain; ++c)
                    buffer.copyFrom (c, 0, main[(size_t) c].data() + pos, len);
                if (sc != nullptr)
                    for (int c = 0; c < scChannels; ++c)
                        buffer.copyFrom (numMain + c, 0, (*sc)[(size_t) juce::jmin (c, (int) sc->size() - 1)].data() + pos, len);

                p->processBlock (buffer, midi);

                for (int c = 0; c < numMain; ++c)
                    std::copy (buffer.getReadPointer (c), buffer.getReadPointer (c) + len, out[(size_t) c].begin() + pos);

                pos += len;
            }

            return out;
        }
    };

    std::function<int()> fixedBlocks (int size) { return [size] { return size; }; }

    std::function<int()> randomBlocks (int maxSize, unsigned seed)
    {
        auto rng = std::make_shared<std::mt19937> (seed);
        return [rng, maxSize] { return std::uniform_int_distribution<int> (1, maxSize) (*rng); };
    }

    // max |out[i] - in[i - delay]|
    float alignmentError (const Signal& in, const Signal& out, int delay)
    {
        float err = 0.0f;
        long long firstBad = -1;
        size_t badChannel = 0;
        for (size_t c = 0; c < out.size(); ++c)
            for (size_t i = 0; i < out[c].size(); ++i)
            {
                const float expected = (int) i >= delay ? in[c][i - (size_t) delay] : 0.0f;
                const float e = std::abs (out[c][i] - expected);
                if (e > 1.0e-3f && firstBad < 0) { firstBad = (long long) i; badChannel = c; }
                err = juce::jmax (err, e);
            }

        // diagnostics (printed a few times): where it goes wrong and which delay the output really has
        static int reports = 0;
        if (firstBad >= 0 && reports < 4)
        {
            ++reports;
            const auto& o = out[badChannel];
            const auto& x = in[std::min (badChannel, in.size() - 1)];
            const size_t probe = std::min (o.size() - 256, (size_t) firstBad + 4096);
            int found = -1;
            for (int lag = 0; lag < 20000 && found < 0; ++lag)
            {
                if ((size_t) lag > probe) break;
                float m = 0.0f;
                for (size_t k = 0; k < 128; ++k) m = std::max (m, std::abs (o[probe + k] - x[probe + k - (size_t) lag]));
                if (m < 1.0e-4f) found = lag;
            }
            std::cout << "  debug: alignment mismatch ch " << badChannel << " first at " << firstBad << " (expected delay " << delay
                      << "), output really delayed by " << found << ", out " << o[(size_t) firstBad] << " vs "
                      << ((long long) firstBad >= delay ? x[(size_t) (firstBad - delay)] : 0.0f) << std::endl;
        }
        return err;
    }

    size_t lastMaxStepIndex = 0;

    float maxStep (const Signal& s)
    {
        float m = 0.0f;
        for (auto& c : s)
            for (size_t i = 1; i < c.size(); ++i)
                if (std::abs (c[i] - c[i - 1]) > m)
                {
                    m = std::abs (c[i] - c[i - 1]);
                    lastMaxStepIndex = i;
                }
        return m;
    }

    // STEREO CORRECT has a constant latency (exact inter-channel delays), always reported.
    constexpr int scLatency = StereoCorrectEngine::latencySamples;
    int expectedLookahead (double sr) { return (int) std::lround (config::lookaheadMs * 0.001 * sr) + FractionalDelayLine::halfTaps + (int) std::lround (config::followLookaheadMs * 0.001 * sr) + scLatency; }

    //==========================================================================
    //==========================================================================
    // Platform diagnostics: an impulse through each building block (printed as "debug:")
    juce::String impulseSummary (const std::vector<float>& y)
    {
        juce::String r;
        int shown = 0;
        for (size_t i = 0; i < y.size() && shown < 4; ++i)
            if (std::abs (y[i]) > 1.0e-4f)
            {
                r << " [" << (int) i << "]=" << juce::String (y[i], 4);
                ++shown;
            }
        return r.isEmpty() ? juce::String (" silent") : r;
    }

    void testDiagnostics()
    {
        section ("Platform diagnostics (impulse responses)");
        const int n = 8192;
        std::vector<float> imp ((size_t) n, 0.0f);
        imp[100] = 1.0f;

        {
            DelayLine d;
            d.prepare (1, 32, 960);
            d.setDelayImmediate (32);
            auto x = imp;
            float* ptr[] = { x.data() };
            juce::AudioBuffer<float> b (ptr, 1, n);
            d.process (b, 1, n);
            std::cout << "  debug: DelayLine 32:" << impulseSummary (x) << std::endl;
        }
        {
            FractionalDelayLine d;
            d.prepare (1, 64, 960);
            d.setImmediate (32.0, 1.0f);
            auto x = imp;
            float* ptr[] = { x.data() };
            juce::AudioBuffer<float> b (ptr, 1, n);
            d.process (b, 1, n);
            std::cout << "  debug: FractionalDelayLine 32:" << impulseSummary (x) << std::endl;
        }
        {
            std::vector<float> l, r;
            renderStereoCorrection (imp.data(), imp.data(), n, 48000.0, StereoSettings(), l, r);
            std::cout << "  debug: StereoCorrector neutral:" << impulseSummary (l) << std::endl;
        }
        {
            Harness h (48000.0, 512, false, false, true);
            const Signal in { imp, imp };
            const auto out = h.run (in, nullptr, fixedBlocks (512));
            std::cout << "  debug: plugin SC on (lat " << h.p->getLatencySamples() << "):" << impulseSummary (out[0]) << std::endl;
        }
        {
            Harness h (48000.0, 512, false, false, false);
            const Signal in { imp, imp };
            const auto out = h.run (in, nullptr, fixedBlocks (512));
            std::cout << "  debug: plugin both off:" << impulseSummary (out[0]) << std::endl;
        }
        {
            Harness h (48000.0, 512, false, true, false);
            const Signal in { imp, imp };
            const auto out = h.run (in, nullptr, fixedBlocks (512));
            std::cout << "  debug: plugin TA on:" << impulseSummary (out[0]) << std::endl;
        }
        check (true, "diagnostics printed");
    }

    void testNeutralResidue()
    {
        section ("Parameter residues (Apple silicon FMA): near-neutral values are neutral");
        Harness h (48000.0, 512, false, false, true);
        for (int b = 0; b < numStereoBands; ++b)
        {
            h.p->getState().getParameter (param::stereoBandRotation (b))->setValueNotifyingHost (0.5f + 1.0e-8f);
            h.p->getState().getParameter (param::stereoBandWidth (b))->setValueNotifyingHost (0.5f + 1.0e-8f);
        }
        const auto s = h.p->getEffectiveStereoSettings();
        check (s.bandsNeutral(), "rotation / width a few millionths off neutral -> neutral settings");
        const auto in = makeNoise (2, 48000, 0.5f, 121);
        const auto out = h.run (in, nullptr, fixedBlocks (512));
        check (alignmentError (in, out, h.p->getLatencySamples()) < 1.0e-6f, "and the output stays the exactly delayed input");
    }

    void testLayouts()
    {
        section ("Bus layouts");
        MoonPhaseAudioProcessor p;
        using CS = juce::AudioChannelSet;

        auto make = [] (CS in, CS out, CS sc)
        {
            juce::AudioProcessor::BusesLayout l;
            l.inputBuses.add (in);
            l.inputBuses.add (sc);
            l.outputBuses.add (out);
            return l;
        };

        check (p.checkBusesLayoutSupported (make (CS::stereo(), CS::stereo(), CS::stereo())),   "stereo + stereo sidechain");
        check (p.checkBusesLayoutSupported (make (CS::stereo(), CS::stereo(), CS::mono())),     "stereo + mono sidechain");
        check (p.checkBusesLayoutSupported (make (CS::stereo(), CS::stereo(), CS::disabled())), "stereo, no sidechain");
        check (p.checkBusesLayoutSupported (make (CS::mono(), CS::mono(), CS::stereo())),       "mono + sidechain");
        check (! p.checkBusesLayoutSupported (make (CS::mono(), CS::stereo(), CS::stereo())),   "mono in / stereo out rejected");
        check (! p.checkBusesLayoutSupported (make (CS::create5point1(), CS::create5point1(), CS::stereo())), "5.1 rejected");
    }

    void testLatency()
    {
        section ("Latency reporting (A1)");
        for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            Harness h (sr, 512, true, true, true);
            check (h.p->getLatencySamples() == expectedLookahead (sr), "TA on -> lookahead latency at " + juce::String (sr));

            h.set (param::trackAlignOn, false);
            h.p->syncLatencyWithHost();
            check (h.p->getLatencySamples() == expectedLookahead (sr), "TA off -> latency unchanged (constant, no re-compensation) at " + juce::String (sr));

            h.set (param::trackAlignOn, true);
            h.p->syncLatencyWithHost();
            check (h.p->getLatencySamples() == expectedLookahead (sr), "TA back on -> lookahead latency at " + juce::String (sr));
        }

        Harness off (48000.0, 512, true, false, true);
        check (off.p->getLatencySamples() == expectedLookahead (48000.0), "TA off at prepare -> the same constant latency");
    }

    void testAlignment()
    {
        section ("Time alignment = exactly the reported latency");
        for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            Harness h (sr, 512, true, true, true);
            const auto in = makeNoise (2, (int) sr, 0.5f, 1);
            const auto sc = makeNoise (2, (int) sr, 0.5f, 2);
            const auto out = h.run (in, &sc, fixedBlocks (512));
            const float err = alignmentError (in, out, h.p->getLatencySamples());
            check (err < 1.0e-6f, "TA on: output == input delayed by latency at " + juce::String (sr) + " (err " + juce::String (err) + ")");
        }
    }

    void testTransparency()
    {
        section ("Transparency (stage 1 changes no audio)");
        const double sr = 48000.0;

        {
            Harness h (sr, 256, true, false, true);
            const auto in = makeNoise (2, 48000, 0.8f, 3);
            const auto out = h.run (in, nullptr, fixedBlocks (256));
            check (alignmentError (in, out, h.p->getLatencySamples()) < 1.0e-7f, "TA off, SC on, no correction: bit-transparent (delayed by the latency)");
        }
        {
            Harness h (sr, 256, true, false, false);
            const auto in = makeNoise (2, 48000, 0.8f, 4);
            const auto out = h.run (in, nullptr, fixedBlocks (256));
            check (alignmentError (in, out, h.p->getLatencySamples()) < 1.0e-7f, "both off: bit-transparent (delayed by the latency)");
        }
        {
            Harness h (sr, 256, true, true, true, false, true);
            const auto in = makeNoise (2, 48000, 0.8f, 5);
            const auto out = h.run (in, nullptr, fixedBlocks (256));
            check (alignmentError (in, out, h.p->getLatencySamples()) < 1.0e-6f, "BYPASS with TA on keeps latency alignment");
        }
        {
            Harness h (sr, 256, true, true, true, false, false, true);
            const auto in = makeNoise (2, 48000, 0.8f, 6);
            const auto out = h.run (in, nullptr, fixedBlocks (256));
            check (alignmentError (in, out, h.p->getLatencySamples()) < 1.0e-6f, "ORIGINAL with TA on keeps latency alignment");
        }
        {
            Harness h (sr, 256, true, true, true, true);
            const auto in = makeNoise (1, 48000, 0.8f, 7);
            const auto out = h.run (in, nullptr, fixedBlocks (256));
            check (alignmentError (in, out, h.p->getLatencySamples()) < 1.0e-6f, "mono main input works");
        }
    }

    void testBlockSizes()
    {
        section ("Block sizes (incl. blocks larger than announced)");
        const double sr = 44100.0;
        for (int announced : { 32, 64, 512, 2048 })
        {
            Harness h (sr, announced, true, true, true);
            const auto in = makeNoise (2, 44100, 0.5f, 8);
            const auto out = h.run (in, nullptr, randomBlocks (3000, (unsigned) announced));
            check (alignmentError (in, out, h.p->getLatencySamples()) < 1.0e-6f,
                   "random blocks 1..3000 with announced " + juce::String (announced));
        }
        {
            Harness h (sr, 512, true, true, true);
            const auto in = makeNoise (2, 44100, 0.5f, 9);
            const auto out = h.run (in, nullptr, fixedBlocks (1));
            check (alignmentError (in, out, h.p->getLatencySamples()) < 1.0e-6f, "single-sample blocks");
        }
    }

    void testOffBlocksDoNoWork()
    {
        section ("Switched-off blocks do no work");
        Harness h (48000.0, 512, true, false, false);
        const auto in = makeNoise (2, 48000, 0.5f, 10);
        h.run (in, nullptr, fixedBlocks (512));
        check (h.p->getTrackAlignEngine().getProcessedSamples() == 0, "TRACK ALIGN off -> engine processed 0 samples");
        check (h.p->getStereoEngine().getProcessedSamples() == 0, "STEREO CORRECT off -> engine processed 0 samples");

        h.set (param::stereoOn, true);
        h.run (in, nullptr, fixedBlocks (512));
        check (h.p->getStereoEngine().getProcessedSamples() > 0, "STEREO CORRECT on -> engine runs");
        check (h.p->getTrackAlignEngine().getProcessedSamples() == 0, "TRACK ALIGN still off -> still 0");

        // After switching off, the engine stops once the fade-out is finished.
        h.set (param::stereoOn, false);
        h.run (in, nullptr, fixedBlocks (512));
        const auto afterFade = h.p->getStereoEngine().getProcessedSamples();
        h.run (in, nullptr, fixedBlocks (512));
        check (h.p->getStereoEngine().getProcessedSamples() == afterFade, "STEREO CORRECT switched off -> stops after fade");
    }

    void testStatuses()
    {
        section ("Signal statuses (A8)");
        const double sr = 48000.0;
        const int n = 48000; // 1 s

        {
            Harness h (sr, 512, true, true, true);
            const auto silence = makeSilence (2, n);
            h.run (silence, &silence, fixedBlocks (512));
            check (h.p->getTrackAlignMainStatus() == SignalStatus::WaitingForAudio, "silence -> main WAITING FOR AUDIO");
            check (h.p->getTrackAlignSidechainStatus() == SignalStatus::SidechainSilent, "silent sidechain -> SIDECHAIN SILENT");
            check (h.p->getStereoStatus() == SignalStatus::WaitingForAudio, "silence -> stereo WAITING FOR AUDIO");
        }
        {
            Harness h (sr, 512, true, true, true);
            const auto low = makeSine (2, n, sr, 220.0, ampForDbfs (-60.0f));
            h.run (low, &low, fixedBlocks (512));
            check (h.p->getTrackAlignMainStatus() == SignalStatus::SignalTooLow,
                   juce::String ("-60 dBFS -> SIGNAL TOO LOW, got ") + statusName (h.p->getTrackAlignMainStatus()));
            check (h.p->getTrackAlignSidechainStatus() == SignalStatus::SignalTooLow, "-60 dBFS sidechain -> SIGNAL TOO LOW");
        }
        {
            Harness h (sr, 512, true, true, true);
            const auto loud = makeSine (2, n, sr, 220.0, ampForDbfs (-20.0f));
            h.run (loud, &loud, fixedBlocks (512));
            check (h.p->getTrackAlignMainStatus() == SignalStatus::SignalOk, "-20 dBFS -> SIGNAL OK");
            check (h.p->getTrackAlignSidechainStatus() == SignalStatus::SignalOk, "-20 dBFS sidechain -> SIGNAL OK");
            check (h.p->getStereoStatus() == SignalStatus::SignalOk, "-20 dBFS stereo -> SIGNAL OK");
        }
        {
            Harness h (sr, 512, false, true, true);
            const auto loud = makeSine (2, n, sr, 220.0, ampForDbfs (-20.0f));
            h.run (loud, nullptr, fixedBlocks (512));
            check (h.p->getTrackAlignSidechainStatus() == SignalStatus::SidechainNotConnected, "sidechain bus disabled -> NOT CONNECTED");
        }
        {
            Harness h (sr, 512, true, true, true, true);
            const auto loud = makeSine (1, n, sr, 220.0, ampForDbfs (-20.0f));
            h.run (loud, nullptr, fixedBlocks (512));
            check (h.p->getStereoStatus() == SignalStatus::NeedsStereo, "mono track -> STEREO CORRECT needs stereo");
        }
        {
            Harness h (sr, 512, true, false, false);
            check (h.p->getTrackAlignMainStatus() == SignalStatus::BlockOff, "TA off -> BLOCK OFF");
            check (h.p->getTrackAlignSidechainStatus() == SignalStatus::BlockOff, "TA off -> sidechain BLOCK OFF");
            check (h.p->getStereoStatus() == SignalStatus::BlockOff, "SC off -> BLOCK OFF");
        }
        {
            // Signal stops: status must return to waiting within 2 s.
            Harness h (sr, 512, true, true, true);
            auto sig = makeSine (2, 3 * n, sr, 220.0, ampForDbfs (-20.0f));
            for (auto& c : sig) std::fill (c.begin() + n, c.end(), 0.0f);
            h.run (sig, &sig, fixedBlocks (512));
            check (h.p->getTrackAlignMainStatus() == SignalStatus::WaitingForAudio, "signal stops -> back to WAITING FOR AUDIO");
        }
    }

    void testNoFlicker()
    {
        section ("Status hysteresis (no flicker)");
        const double sr = 48000.0;
        const int n = 5 * 48000;
        const int seg = 4800; // 100 ms

        auto runAndCount = [&] (float dbA, float dbB, int startSilentSeconds)
        {
            Harness h (sr, 480, true, true, true);
            Signal s = makeSilence (2, n);
            const float a = ampForDbfs (dbA), b = ampForDbfs (dbB);
            for (int i = startSilentSeconds * 48000; i < n; ++i)
            {
                const float amp = ((i / seg) % 2 == 0) ? a : b;
                const float v = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / sr);
                s[0][(size_t) i] = s[1][(size_t) i] = v;
            }

            int changes = 0;
            auto last = SignalStatus::WaitingForAudio;
            h.run (s, &s, fixedBlocks (480), [&] (int)
            {
                const auto now = h.p->getTrackAlignMainStatus();
                if (now != last) { ++changes; last = now; }
            });
            return changes;
        };

        check (runAndCount (-71.0f, -68.5f, 0) == 0, "level wobbling around the silence threshold: no status changes");
        check (runAndCount (-51.0f, -48.5f, 0) <= 1, "level wobbling around the low-signal threshold: at most one change");
    }

    void testClickFree()
    {
        section ("Click-free switching");
        const double sr = 44100.0;
        const int n = 4 * 44100;
        auto in = makeSine (2, n, sr, 100.0, 0.5f);
        for (auto& c : in)                       // 10 ms fade-in: the test signal itself must not start with a step
            for (int i = 0; i < 441; ++i)
                c[(size_t) i] *= (float) i / 441.0f;
        const float naturalStep = maxStep (in);
        const float limit = naturalStep * 2.5f;

        auto toggleRun = [&] (const char* id, bool initial, bool taOn)
        {
            Harness h (sr, 512, true, taOn, true);
            h.set (id, initial);
            h.p->prepareToPlay (sr, 512);
            const auto out = h.run (in, nullptr, fixedBlocks (512), [&] (int pos)
            {
                if (pos >= 44100 && pos < 44100 + 512)          h.set (id, ! initial);
                if (pos >= 2 * 44100 && pos < 2 * 44100 + 512)  h.set (id, initial);
                if (pos >= 3 * 44100 && pos < 3 * 44100 + 512)  h.set (id, ! initial);
            });
            return maxStep (out);
        };

        struct Case { const char* id; bool initial; bool taOn; const char* name; };
        for (auto c : { Case { param::trackAlignOn, false, false, "TRACK ALIGN on/off" },
                        Case { param::stereoOn, true, false, "STEREO CORRECT on/off" },
                        Case { param::bypass, false, true, "BYPASS on/off (TA on)" },
                        Case { param::listenOriginal, false, false, "ORIGINAL/CORRECTED" } })
        {
            const float step = toggleRun (c.id, c.initial, c.taOn);
            check (step < limit, juce::String (c.name) + ": max step " + juce::String (step, 5)
                                     + " < " + juce::String (limit, 5) + " at sample " + juce::String ((int) lastMaxStepIndex));
        }

        // Sensitivity check: a hard switch between the delayed and undelayed
        // signal would produce a step far above the limit.
        const int L = expectedLookahead (sr);
        float hardStep = 0.0f;
        for (int i = 44100; i < 44100 + 441; ++i)   // worst case over one period
            hardStep = juce::jmax (hardStep, std::abs (in[0][(size_t) (i - L)] - in[0][(size_t) (i - 1)]));
        check (hardStep > limit, "test is sensitive: a hard switch would give step " + juce::String (hardStep, 4));
    }

    void testStateRestore()
    {
        section ("State save / restore");
        Harness a (48000.0, 512, true, false, true, false, true, true);
        a.p->setSavedEditorSize (1500, 1000);

        juce::MemoryBlock state;
        a.p->getStateInformation (state);

        MoonPhaseAudioProcessor b;
        b.setStateInformation (state.getData(), (int) state.getSize());
        auto value = [&] (const char* id) { return b.getState().getRawParameterValue (id)->load() > 0.5f; };

        check (! value (param::trackAlignOn), "restored TRACK ALIGN off");
        check (value (param::stereoOn), "restored STEREO CORRECT on");
        check (value (param::bypass), "restored BYPASS on");
        check (value (param::listenOriginal), "restored ORIGINAL on");
        check (b.getSavedEditorSize() == juce::Point<int> (1500, 1000), "restored editor size");

        MoonPhaseAudioProcessor c;
        const char garbage[] = "not a state";
        c.setStateInformation (garbage, (int) sizeof (garbage));
        check (c.getState().getRawParameterValue (param::trackAlignOn)->load() > 0.5f, "garbage state ignored, defaults kept");
    }

    // Creates the editor at the default, minimum and maximum sizes in both
    // languages and saves PNG snapshots for visual review.
    void testEditor (const juce::File& snapshotDir)
    {
        section ("Editor (sizes, languages, snapshots)");
        snapshotDir.createDirectory();

        Harness h (48000.0, 512, false, true, true);
        const auto loud = makeSine (2, 48000, 48000.0, 220.0, ampForDbfs (-20.0f));
        h.run (loud, nullptr, fixedBlocks (512));

        struct Size { int w, h; const char* name; };
        for (auto size : { Size { 1200, 800, "default" }, Size { 960, 640, "min" }, Size { 1800, 1200, "max" } })
        {
            h.p->setSavedEditorSize (size.w, size.h);
            std::unique_ptr<juce::AudioProcessorEditor> base (h.p->createEditor());
            auto* editor = dynamic_cast<MoonPhaseAudioProcessorEditor*> (base.get());
            check (editor != nullptr, "editor created");
            if (editor == nullptr)
                continue;

            check (editor->getWidth() == size.w && editor->getHeight() == size.h,
                   juce::String ("editor opens at saved size ") + size.name);

            for (auto lang : { i18n::Lang::En, i18n::Lang::Ru })
            {
                editor->setLanguage (lang, false);
                const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
                const auto file = snapshotDir.getChildFile (juce::String ("editor_") + size.name
                                                            + (lang == i18n::Lang::Ru ? "_ru" : "_en") + ".png");
                file.deleteFile();
                juce::FileOutputStream out (file);
                juce::PNGImageFormat png;
                check (out.openedOk() && png.writeImageToStream (image, out), "snapshot written: " + file.getFileName());
            }
        }
    }

    void testAudioFlow()
    {
        section ("Audio flow detection");
        Harness h (48000.0, 512, true, true, true);
        check (! h.p->isAudioFlowing(), "no processBlock yet -> not flowing");
        const auto in = makeSilence (2, 512);
        h.run (in, nullptr, fixedBlocks (512));
        check (h.p->isAudioFlowing(), "after processBlock -> flowing");
    }

    //==========================================================================
    // Stage 3: TRACK ALIGN analysis on synthetic material with known answers.

    // Windowed-sinc fractional delay (positive = later), independent of the plugin code.
    std::vector<float> fractionalDelay (const std::vector<float>& x, double delaySamples)
    {
        const int half = 32;
        std::vector<float> y (x.size(), 0.0f);
        const int n = (int) x.size();
        for (int i = 0; i < n; ++i)
        {
            const double pos = i - delaySamples;
            const int centre = (int) std::floor (pos);
            double acc = 0.0;
            for (int k = centre - half + 1; k <= centre + half; ++k)
            {
                if (k < 0 || k >= n) continue;
                const double t = pos - k;
                const double sinc = std::abs (t) < 1.0e-12 ? 1.0 : std::sin (juce::MathConstants<double>::pi * t) / (juce::MathConstants<double>::pi * t);
                const double w = 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * t / half);
                acc += x[(size_t) k] * sinc * w;
            }
            y[(size_t) i] = (float) acc;
        }
        return y;
    }

    // Kick-like hits: pitch sweep 120 -> 45 Hz with decay plus a short click, 120 BPM.
    std::vector<float> makeKickTrack (int n, double sr, unsigned seed = 11)
    {
        std::vector<float> x ((size_t) n, 0.0f);
        std::mt19937 rng (seed);
        std::uniform_real_distribution<float> dist (-1.0f, 1.0f);
        const int period = (int) (0.5 * sr), first = (int) (0.25 * sr), len = (int) (0.3 * sr);

        for (int start = first; start + len < n; start += period)
        {
            double phase = 0.0;
            for (int i = 0; i < len; ++i)
            {
                const double t = i / sr;
                const double f = 45.0 + 75.0 * std::exp (-t / 0.03);
                phase += juce::MathConstants<double>::twoPi * f / sr;
                float v = (float) (0.8 * std::exp (-t / 0.12) * std::sin (phase));
                if (t < 0.003) v += 0.3f * dist (rng) * (float) (1.0 - t / 0.003);
                x[(size_t) (start + i)] += v;
            }
        }
        return x;
    }

    // Bass-like notes starting at each kick hit + offsetMs; one sustained note per beat.
    std::vector<float> makeBassTrack (int n, double sr, double offsetMs, const std::vector<double>& notesHz)
    {
        std::vector<float> x ((size_t) n, 0.0f);
        const int period = (int) (0.5 * sr), first = (int) (0.25 * sr + offsetMs * 0.001 * sr);
        int note = 0;
        for (int start = first; start < n; start += period, ++note)
        {
            const double f = notesHz[(size_t) note % notesHz.size()];
            for (int i = 0; i < period && start + i < n; ++i)
            {
                const double t = i / sr;
                const double env = std::min (1.0, t / 0.005) * std::exp (-t / 0.6);
                x[(size_t) (start + i)] = (float) (0.5 * env * std::sin (juce::MathConstants<double>::twoPi * f * t));
            }
        }
        return x;
    }

    TrackAlignResult analyse (const std::vector<float>& main, const std::vector<float>& sc, double sr)
    {
        TrackAlignAnalysisSettings s;
        s.sampleRate = sr;
        s.minDelayMs = -config::lookaheadMs;
        s.maxDelayMs = config::maxPositiveDelayMs;
        return analyzeTrackAlign (main.data(), sc.data(), (int) main.size(), s);
    }

    const char* analysisName (AnalysisStatus s)
    {
        switch (s)
        {
            case AnalysisStatus::BlockOff:              return "BlockOff";
            case AnalysisStatus::Idle:                  return "Idle";
            case AnalysisStatus::WaitingForAudio:       return "WaitingForAudio";
            case AnalysisStatus::Capturing:             return "Capturing";
            case AnalysisStatus::Calculating:           return "Calculating";
            case AnalysisStatus::Result:                return "Result";
            case AnalysisStatus::AlreadyAligned:        return "AlreadyAligned";
            case AnalysisStatus::NoStableSolution:      return "NoStableSolution";
            case AnalysisStatus::NoSafeImprovement:     return "NoSafeImprovement";
            case AnalysisStatus::NoKickTransients:      return "NoKickTransients";
            case AnalysisStatus::SidechainNotConnected: return "SidechainNotConnected";
            case AnalysisStatus::SidechainSilent:       return "SidechainSilent";
            case AnalysisStatus::MainTooLow:            return "MainTooLow";
        }
        return "?";
    }

    juce::String describe (const TrackAlignResult& r)
    {
        return juce::String (analysisName (r.status)) + ", D=" + juce::String (r.delayMs, 3) + " ms"
             + (r.invert ? ", invert" : "") + ", gain " + juce::String (r.sumGainDb, 2) + " dB, consistency "
             + juce::String (r.consistency, 2) + ", hits " + juce::String (r.numOnsets)
             + ", PHAT " + juce::String (r.phatDelayMs, 3) + " ms x" + juce::String (r.phatSharpness, 1)
             + ", coherence " + juce::String (r.coherence, 2);
    }

    void testAnalysisKnownDelays()
    {
        section ("Analysis: same source, known delays (GCC-PHAT + LF sum)");
        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            const int n = (int) (5.0 * sr);
            const auto kick = makeKickTrack (n, sr);

            // tau = how late the main track is; the right correction is -tau.
            for (double tau : { 3.0, -2.37, 7.5, -12.0, 0.0, -25.0, 0.41 })
            {
                const auto main = fractionalDelay (kick, tau * 0.001 * sr);
                const auto r = analyse (main, kick, sr);
                const bool zero = std::abs (tau) < 1.0e-9;
                const auto expected = zero ? AnalysisStatus::AlreadyAligned : AnalysisStatus::Result;

                check (r.status == expected && std::abs (r.delayMs + tau) < 0.05 && ! r.invert,
                       "sr " + juce::String (sr, 0) + ", main late " + juce::String (tau) + " ms -> shift "
                           + juce::String (-tau) + " ms; got " + describe (r));
                check (r.sameSource, "same source detected at tau " + juce::String (tau) + " (coherence " + juce::String (r.coherence, 2) + ")");
                check (std::abs (r.phatDelayMs + tau) < 0.1, "GCC-PHAT agrees at tau " + juce::String (tau) + ": " + juce::String (r.phatDelayMs, 3));
            }
        }
    }

    void testAnalysisPolarity()
    {
        section ("Analysis: inverted polarity");
        const double sr = 48000.0;
        const int n = (int) (5.0 * sr);
        const auto kick = makeKickTrack (n, sr);
        auto main = fractionalDelay (kick, 0.002 * sr);
        for (auto& v : main) v = -v;
        const auto r = analyse (main, kick, sr);
        check (r.status == AnalysisStatus::Result && r.invert && std::abs (r.delayMs + 2.0) < 0.05,
               "inverted, 2 ms late -> invert + shift -2 ms; got " + describe (r));
    }

    // Independent LF energy of (kick + shifted bass) at the kick hits, using
    // integer shifts so that a full scan of all shifts is fast.
    struct LfScene
    {
        LfScene (const std::vector<float>& kick, const std::vector<float>& bass, double sampleRate)
            : sr (sampleRate), k (lowpassBand (kick)), b (lowpassBand (bass)) {}

        std::vector<float> lowpassBand (std::vector<float> x) const
        {
            for (int pass = 0; pass < 2; ++pass)
            {
                juce::IIRFilter hp, lp;
                hp.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 30.0, 0.7071));
                lp.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 250.0, 0.7071));
                hp.processSamples (x.data(), (int) x.size());
                lp.processSamples (x.data(), (int) x.size());
            }
            return x;
        }

        // Energy (dB) with the bass delayed by `shift` samples (negative = earlier).
        double energyDb (int shift, bool invert) const
        {
            const int period = (int) (0.5 * sr), first = (int) (0.25 * sr);
            const int pre = (int) (0.01 * sr), post = (int) (0.15 * sr);
            const int n = (int) k.size();
            const float sign = invert ? -1.0f : 1.0f;
            double e = 0.0;
            for (int start = first; start + post < n; start += period)
                for (int i = start - pre; i < start + post; ++i)
                {
                    const int j = i - shift;
                    const double v = (double) k[(size_t) i] + (j >= 0 && j < n ? sign * b[(size_t) j] : 0.0f);
                    e += v * v;
                }
            return 10.0 * std::log10 (std::max (e, 1.0e-30));
        }

        double sr;
        std::vector<float> k, b;
    };

    void setPlain (MoonPhaseAudioProcessor& p, const char* id, float plain);

    // Independent first-order all-pass with phase -deg at hz (written from the
    // analogue prototype, not shared with the plugin code).
    std::vector<float> independentRotate (std::vector<float> x, double deg, double hz, double sr)
    {
        if (deg <= 0.0) return x;
        const double pi = juce::MathConstants<double>::pi;
        const double wc = std::tan (pi * hz / sr) / std::tan (deg * pi / 360.0);   // prewarped corner
        const double b0 = (wc - 1.0) / (wc + 1.0);
        double xm1 = 0.0, ym1 = 0.0;
        for (auto& v : x)
        {
            const double y = b0 * v + xm1 - b0 * ym1;
            xm1 = v; ym1 = y; v = (float) y;
        }
        return x;
    }

    void testAnalysisKickBass()
    {
        section ("Analysis: Kick vs Bass (different instruments), verified through the plugin and an independent scan");
        const double sr = 48000.0;
        const int n = (int) (5.0 * sr);
        const auto kick = makeKickTrack (n, sr);
        const int minShift = (int) std::lround (-config::lookaheadMs * 0.001 * sr);
        const int maxShift = (int) std::lround (config::maxPositiveDelayMs * 0.001 * sr);
        int results = 0, rotations = 0, cases = 0;

        for (const auto& notes : { std::vector<double> { 50.0 }, std::vector<double> { 55.0, 41.2, 49.0, 61.7 } })
            for (double offset = 0.0; offset <= 20.0; offset += 2.0)
            {
                ++cases;
                const auto bass = makeBassTrack (n, sr, offset, notes);
                const auto r = analyse (bass, kick, sr);
                const double base = LfScene (kick, bass, sr).energyDb (0, false);

                // Best possible over shifts, polarity and a few rotations (independent).
                double bestGain = 0.0;
                juce::String bestText = "none";
                for (double deg : { 0.0, 45.0, 90.0, 135.0 })
                {
                    const LfScene scene (kick, independentRotate (bass, deg, r.rotationHz, sr), sr);
                    for (int sft = minShift; sft <= maxShift; sft += 4)
                        for (bool inv : { false, true })
                        {
                            const double gain = scene.energyDb (sft, inv) - base;
                            if (gain > bestGain)
                            {
                                bestGain = gain;
                                bestText = juce::String (sft * 1000.0 / sr, 2) + " ms" + (inv ? " inv" : "")
                                         + (deg > 0 ? " rot " + juce::String (deg, 0) : juce::String());
                            }
                        }
                }

                const juce::String label = juce::String (notes.size() == 1 ? "steady note" : "changing notes")
                                         + ", bass " + juce::String (offset, 0) + " ms late";
                std::cout << "  info: " << label << " -> " << describe (r)
                          << (r.rotationDeg > 0 ? ", rot " + juce::String (r.rotationDeg, 0) + " @ " + juce::String (r.rotationHz, 1) + " Hz" : juce::String())
                          << " | best possible " << juce::String (bestGain, 2) << " dB (" << bestText << ")\n";

                check (! r.sameSource, label + ": not reported as the same source");

                if (r.status == AnalysisStatus::Result)
                {
                    ++results;
                    if (r.rotationDeg > 0.0) ++rotations;

                    // Apply the recommendation in the real plugin and measure its output.
                    Harness h (sr, 512, true, true, true);
                    h.p.reset (new MoonPhaseAudioProcessor());
                    setPlain (*h.p, param::trackAlignDelay, (float) r.delayMs);
                    setPlain (*h.p, param::trackAlignInvert, r.invert ? 1.0f : 0.0f);
                    setPlain (*h.p, param::trackAlignRotationHz, (float) r.rotationHz);
                    setPlain (*h.p, param::trackAlignRotation, (float) r.rotationDeg);
                    h.p->prepareToPlay (sr, 512);
                    const Signal bassSig { bass, bass };
                    const auto out = h.run (bassSig, nullptr, fixedBlocks (512));
                    const int lat = h.p->getLatencySamples();
                    std::vector<float> outAligned ((size_t) n, 0.0f);
                    for (int i = 0; i + lat < n; ++i) outAligned[(size_t) i] = out[0][(size_t) (i + lat)];

                    const double g = LfScene (kick, outAligned, sr).energyDb (0, false) - base;
                    check (g >= config::minGainDb - 0.1, label + ": plugin output really fills the low end (" + juce::String (g, 2) + " dB)");
                    check (g >= bestGain - 1.0, label + ": within 1 dB of the best possible (" + juce::String (g, 2) + " vs " + juce::String (bestGain, 2) + " dB)");
                    check (std::abs (g - r.sumGainDb) < 1.0, label + ": reported gain " + juce::String (r.sumGainDb, 2)
                                                                 + " dB matches the plugin output " + juce::String (g, 2) + " dB within 1 dB");
                }
                else if (r.status == AnalysisStatus::AlreadyAligned || r.status == AnalysisStatus::NoSafeImprovement)
                {
                    check (bestGain < config::minGainDb + 1.0, label + ": no big improvement was missed (best possible "
                                                                   + juce::String (bestGain, 2) + " dB)");
                }
                else
                {
                    check (r.status == AnalysisStatus::NoStableSolution, label + ": honest status, got " + analysisName (r.status));
                }
            }

        check (results >= 2, "the Result path is exercised (" + juce::String (results) + " of " + juce::String (cases) + " cases, "
                                  + juce::String (rotations) + " with rotation)");
    }

    void testAnalysisRefusals()
    {
        section ("Analysis: refusals and error statuses");
        const double sr = 48000.0;
        const int n = (int) (5.0 * sr);
        const auto kick = makeKickTrack (n, sr);
        const std::vector<float> silence ((size_t) n, 0.0f);

        check (analyse (kick, silence, sr).status == AnalysisStatus::SidechainSilent, "silent sidechain -> SIDECHAIN SILENT");
        check (analyse (silence, kick, sr).status == AnalysisStatus::MainTooLow, "silent main -> MAIN SIGNAL TOO LOW");

        const auto tone = makeSine (1, n, sr, 60.0, 0.5f)[0];
        check (analyse (kick, tone, sr).status == AnalysisStatus::NoKickTransients, "steady tone in sidechain -> NO KICK HITS");

        for (unsigned seed : { 21u, 22u, 23u, 24u, 25u })
        {
            const auto noise = makeNoise (1, n, 0.3f, seed)[0];
            const auto r = analyse (noise, kick, sr);
            check (r.status != AnalysisStatus::Result, "unrelated noise must not produce a recommendation (seed "
                                                           + juce::String ((int) seed) + "): " + describe (r));
        }
    }

    void testAnalysisInPlugin (const juce::File& snapshotDir)
    {
        section ("Analysis inside the plugin (capture, pause on silence, thread)");
        const double sr = 48000.0;

        auto waitForResult = [] (Harness& h)
        {
            for (int i = 0; i < 300; ++i)
            {
                h.p->runPendingAnalysis();
                const auto s = h.p->getTrackAlignAnalysis().status;
                if (s != AnalysisStatus::Capturing && s != AnalysisStatus::Calculating)
                    return;
                juce::Thread::sleep (10);
            }
        };

        {
            Harness h (sr, 512, true, true, true);
            const int n = (int) (6.0 * sr);
            const auto kick = makeKickTrack (n, sr);
            const auto main = fractionalDelay (kick, 0.003 * sr);
            const Signal mainSig { main, main }, scSig { kick, kick };

            check (h.p->getTrackAlignAnalysis().status == AnalysisStatus::Idle, "before ANALYZE -> PRESS ANALYZE");
            h.p->requestTrackAlignAnalysis();
            check (h.p->getTrackAlignAnalysis().status == AnalysisStatus::WaitingForAudio, "requested, no audio yet -> WAITING FOR AUDIO");

            h.run (mainSig, &scSig, fixedBlocks (512));
            waitForResult (h);
            const auto v = h.p->getTrackAlignAnalysis();
            check (v.status == AnalysisStatus::Result && std::abs (v.result.delayMs + 3.0) < 0.05,
                   "plugin analysis of 3 ms late main -> shift -3 ms; got " + describe (v.result));

            // Snapshots of the result in both languages
            h.p->setSavedEditorSize (1200, 800);
            std::unique_ptr<juce::AudioProcessorEditor> base (h.p->createEditor());
            if (auto* editor = dynamic_cast<MoonPhaseAudioProcessorEditor*> (base.get()))
                for (auto lang : { i18n::Lang::En, i18n::Lang::Ru })
                {
                    editor->setLanguage (lang, false);
                    editor->refreshNow();
                    const auto file = snapshotDir.getChildFile (juce::String ("editor_result_") + (lang == i18n::Lang::Ru ? "ru" : "en") + ".png");
                    file.deleteFile();
                    juce::FileOutputStream out (file);
                    juce::PNGImageFormat png;
                    check (out.openedOk() && png.writeImageToStream (editor->createComponentSnapshot (editor->getLocalBounds()), out),
                           "result snapshot written: " + file.getFileName());
                }
        }
        {
            // The analysis clock pauses during silence (A8).
            Harness h (sr, 512, true, true, true);
            const int n = (int) (2.0 * sr);
            const auto kick = makeKickTrack (n, sr);
            const Signal sig { kick, kick };
            const auto silence = makeSilence (2, (int) (2.0 * sr));

            h.p->requestTrackAlignAnalysis();
            h.run (sig, &sig, fixedBlocks (512));
            h.run (silence, &silence, fixedBlocks (512));
            const auto v = h.p->getTrackAlignAnalysis();
            check (v.status == AnalysisStatus::WaitingForAudio, juce::String ("silence during capture -> WAITING FOR AUDIO, got ") + analysisName (v.status));
            check (v.capturedSeconds > 1.5 && v.capturedSeconds < 2.8,
                   "only audible material is counted: " + juce::String (v.capturedSeconds, 2) + " s of 5");

            h.run (sig, &sig, fixedBlocks (512));
            h.run (sig, &sig, fixedBlocks (512));
            waitForResult (h);
            const auto done = h.p->getTrackAlignAnalysis();
            check (done.status == AnalysisStatus::AlreadyAligned,
                   juce::String ("capture completes after more audio; identical signals -> ALREADY ALIGNED, got ") + analysisName (done.status));
        }
        {
            Harness h (sr, 512, false, true, true);
            const auto kick = makeKickTrack ((int) sr, sr);
            const Signal sig { kick, kick };
            h.p->requestTrackAlignAnalysis();
            h.run (sig, nullptr, fixedBlocks (512));
            check (h.p->getTrackAlignAnalysis().status == AnalysisStatus::SidechainNotConnected, "ANALYZE without sidechain -> SIDECHAIN NOT CONNECTED");
        }
        {
            Harness h (sr, 512, true, false, true);
            h.p->requestTrackAlignAnalysis();
            check (h.p->getTrackAlignAnalysis().status == AnalysisStatus::BlockOff, "TRACK ALIGN off -> analysis BLOCK OFF");
        }
        {
            // Analysis does not touch the audio in stage 3.
            Harness h (sr, 512, true, true, true);
            const int n = (int) (6.0 * sr);
            const auto kick = makeKickTrack (n, sr);
            const Signal sig { kick, kick };
            h.p->requestTrackAlignAnalysis();
            const auto out = h.run (sig, &sig, fixedBlocks (512));
            check (alignmentError (sig, out, h.p->getLatencySamples()) < 1.0e-6f, "audio unchanged while analysing");
        }
    }

    //==========================================================================
    // Stage 4: TRACK ALIGN correction (fractional delay + polarity).

    void setPlain (MoonPhaseAudioProcessor& p, const char* id, float plain)
    {
        auto* param = p.getState().getParameter (id);
        param->setValueNotifyingHost (param->convertTo0to1 (plain));
    }

    // Band-limited test material: kick-like hits plus noise low-passed well below Nyquist.
    Signal makeBandLimited (int n, double sr, unsigned seed)
    {
        auto noise = makeNoise (2, n, 0.3f, seed);
        for (auto& c : noise)
            for (int pass = 0; pass < 4; ++pass)
            {
                juce::IIRFilter lp;
                lp.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 0.35 * sr, 0.7071));
                lp.processSamples (c.data(), n);
            }
        const auto kick = makeKickTrack (n, sr, seed);
        for (auto& c : noise)
            for (int i = 0; i < n; ++i)
                c[(size_t) i] += kick[(size_t) i];
        return noise;
    }

    // RMS error (dB relative to the signal) between out and in delayed by `delaySamples`.
    double delayErrorDb (const Signal& in, const Signal& out, double delaySamples, int skip)
    {
        double err = 0.0, ref = 0.0;
        for (size_t c = 0; c < in.size(); ++c)
        {
            const auto expected = fractionalDelay (in[c], delaySamples);
            for (size_t i = (size_t) skip; i < out[c].size() - 64; ++i)
            {
                const double d = (double) out[c][i] - expected[i];
                err += d * d;
                ref += (double) expected[i] * expected[i];
            }
        }
        return 10.0 * std::log10 (std::max (err, 1.0e-30) / std::max (ref, 1.0e-30));
    }

    void testCorrectionAccuracy()
    {
        section ("Correction: fractional delay accuracy and polarity");
        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            const int n = (int) (1.5 * sr);
            const auto in = makeBandLimited (n, sr, 31);

            for (double ms : { -15.0, -3.37, 0.0, 0.41, 12.5, 30.0 })
                for (bool inv : { false, true })
                {
                    if (inv && ms != -3.37) continue;
                    MoonPhaseAudioProcessor p;
                    setPlain (p, param::trackAlignDelay, (float) ms);
                    setPlain (p, param::trackAlignInvert, inv ? 1.0f : 0.0f);
                    Harness h (sr, 512, true, true, true);
                    h.p.reset (new MoonPhaseAudioProcessor());
                    setPlain (*h.p, param::trackAlignDelay, (float) ms);
                    setPlain (*h.p, param::trackAlignInvert, inv ? 1.0f : 0.0f);
                    h.p->prepareToPlay (sr, 512);

                    auto out = h.run (in, nullptr, fixedBlocks (512));
                    if (inv)
                        for (auto& c : out) for (auto& v : c) v = -v;

                    const double delay = h.p->getLatencySamples() + ms * 0.001 * sr;
                    const double errDb = delayErrorDb (in, out, delay, (int) (0.1 * sr));
                    std::cout << "  info: sr " << sr << " DELAY " << ms << (inv ? " inv" : "") << " error " << errDb << " dB" << std::endl;
                    check (errDb < -50.0, "sr " + juce::String (sr, 0) + ", DELAY " + juce::String (ms) + " ms"
                                              + (inv ? " + invert" : "") + ": error " + juce::String (errDb, 1) + " dB");
                }
        }
    }

    void testCorrectionFrequencyResponse()
    {
        section ("Correction: amplitude response of the fractional delay (worst case: half sample)");
        for (double sr : { 44100.0, 48000.0 })
        {
            const double limitHz = sr < 46000.0 ? 18000.0 : 20000.0;
            Harness h (sr, 512, true, true, true);
            h.p.reset (new MoonPhaseAudioProcessor());
            setPlain (*h.p, param::trackAlignDelay, (float) (0.5 * 1000.0 / sr) + 0.0f);   // DELAY = +0.5 sample
            h.p->prepareToPlay (sr, 512);

            // The parameter is quantised to 0.01 ms; use the exact fraction it produced.
            const int n = 8192;
            auto imp = makeSilence (2, n);
            imp[0][100] = imp[1][100] = 1.0f;
            const auto out = h.run (imp, nullptr, fixedBlocks (512));

            juce::dsp::FFT fft (13);
            std::vector<float> data ((size_t) (2 * n), 0.0f);
            std::copy (out[0].begin(), out[0].end(), data.begin());
            fft.performFrequencyOnlyForwardTransform (data.data());

            float worst = 0.0f, worstHz = 0.0f;
            for (int k = 1; k < n / 2; ++k)
            {
                const double hz = k * sr / n;
                if (hz < 20.0 || hz > limitHz) continue;
                const float db = 20.0f * std::log10 (std::max (data[(size_t) k], 1.0e-9f));
                if (std::abs (db) > std::abs (worst)) { worst = db; worstHz = (float) hz; }
            }
            std::cout << "  info: worst amplitude deviation " << worst << " dB at " << worstHz << " Hz (sr " << sr << ")" << std::endl;
            check (std::abs (worst) < 0.1f, "sr " + juce::String (sr, 0) + ": flat within 0.1 dB from 20 Hz to "
                                                 + juce::String (limitHz / 1000.0, 0) + " kHz (worst " + juce::String (worst, 3)
                                                 + " dB at " + juce::String (worstHz, 0) + " Hz)");
        }
    }

    void testCorrectionClickFree()
    {
        section ("Correction: click-free DELAY / PHASE INVERT changes");
        const double sr = 44100.0;
        const int n = 5 * 44100;
        auto in = makeSine (2, n, sr, 100.0, 0.5f);
        for (auto& c : in)
            for (int i = 0; i < 441; ++i)
                c[(size_t) i] *= (float) i / 441.0f;
        const float limit = maxStep (in) * 2.5f;

        {
            Harness h (sr, 512, true, true, true);
            const auto out = h.run (in, nullptr, fixedBlocks (512), [&] (int pos)
            {
                if (pos >= 44100 && pos < 44100 + 512)          setPlain (*h.p, param::trackAlignDelay, -5.0f);
                if (pos >= 2 * 44100 && pos < 2 * 44100 + 512)  setPlain (*h.p, param::trackAlignDelay, 12.3f);
                if (pos >= 3 * 44100 && pos < 3 * 44100 + 512)  setPlain (*h.p, param::trackAlignInvert, 1.0f);
                if (pos >= 4 * 44100 && pos < 4 * 44100 + 512)  setPlain (*h.p, param::trackAlignDelay, -15.0f);
            });
            const float step = maxStep (out);
            check (step < limit, "jumps of DELAY and PHASE INVERT: max step " + juce::String (step, 5) + " < " + juce::String (limit, 5));
        }
        {
            // Dragging the knob: a new value every block.
            Harness h (sr, 256, true, true, true);
            float value = 0.0f;
            const auto out = h.run (in, nullptr, fixedBlocks (256), [&] (int)
            {
                value = value + 0.07f > 20.0f ? -10.0f : value + 0.07f;
                setPlain (*h.p, param::trackAlignDelay, value);
            });
            const float step = maxStep (out);
            check (step < limit, "continuous knob movement: max step " + juce::String (step, 5) + " < " + juce::String (limit, 5));
        }
    }

    void testApplyAndVerify (const juce::File& snapshotDir)
    {
        section ("APPLY: analyse -> apply -> the output is aligned");
        const double sr = 48000.0;
        const int n = (int) (6.0 * sr);
        const auto kick = makeKickTrack (n, sr);

        for (double tau : { 3.0, -7.25 })
        {
            Harness h (sr, 512, true, true, true);
            check (! h.p->applyTrackAlignResult(), "APPLY does nothing without a RESULT");

            auto mainLate = fractionalDelay (kick, tau * 0.001 * sr);
            for (auto& v : mainLate) v = -v;                     // also needs polarity inversion
            const Signal mainSig { mainLate, mainLate }, scSig { kick, kick };

            h.p->requestTrackAlignAnalysis();
            h.run (mainSig, &scSig, fixedBlocks (512));
            for (int i = 0; i < 300 && h.p->getTrackAlignAnalysis().status == AnalysisStatus::Calculating; ++i)
            {
                h.p->runPendingAnalysis();
                juce::Thread::sleep (10);
            }
            const auto v = h.p->getTrackAlignAnalysis();
            check (v.status == AnalysisStatus::Result, "analysis found the correction: " + describe (v.result));

            double predicted = 0.0;
            check (predictTrackAlignGain (v.result, v.result.delayMs, v.result.invert, v.result.rotationDeg, v.result.rotationHz, predicted)
                       && std::abs (predicted - v.result.sumGainDb) < 0.15,
                   "evaluation of the recommended setting matches the analysis (" + juce::String (predicted, 2) + " dB)");
            check (predictTrackAlignGain (v.result, 0.0, false, 0.0, v.result.rotationHz, predicted) && std::abs (predicted) < 0.05,
                   "evaluation of 'no correction' is 0 dB");

            check (h.p->applyTrackAlignResult(), "APPLY accepted");
            check (std::abs (h.p->getTrackAlignDelayMs() + tau) < 0.006 && h.p->getTrackAlignInvert(),
                   "parameters set: DELAY " + juce::String (h.p->getTrackAlignDelayMs(), 3) + " ms, invert");

            // Process again and measure the corrected output against the sidechain
            // (the sidechain is shifted by the reported latency, as the host does).
            const auto out = h.run (mainSig, &scSig, fixedBlocks (512));
            const int lat = h.p->getLatencySamples();
            std::vector<float> scAligned ((size_t) n, 0.0f);
            for (int i = lat; i < n; ++i) scAligned[(size_t) i] = kick[(size_t) (i - lat)];

            const auto check2 = analyse (out[0], scAligned, sr);
            check (check2.status == AnalysisStatus::AlreadyAligned
                       || (std::abs (check2.delayMs) < 0.02 && ! check2.invert),
                   "after APPLY the output is aligned with the Kick: " + describe (check2));

            if (tau == 3.0)
            {
                h.p->setSavedEditorSize (1200, 800);
                std::unique_ptr<juce::AudioProcessorEditor> base (h.p->createEditor());
                if (auto* editor = dynamic_cast<MoonPhaseAudioProcessorEditor*> (base.get()))
                    for (auto lang : { i18n::Lang::En, i18n::Lang::Ru })
                    {
                        editor->setLanguage (lang, false);
                        editor->refreshNow();
                        const auto file = snapshotDir.getChildFile (juce::String ("editor_applied_") + (lang == i18n::Lang::Ru ? "ru" : "en") + ".png");
                        file.deleteFile();
                        juce::FileOutputStream os (file);
                        juce::PNGImageFormat png;
                        check (os.openedOk() && png.writeImageToStream (editor->createComponentSnapshot (editor->getLocalBounds()), os),
                               "snapshot written: " + file.getFileName());
                    }
            }
        }

        // Delay and polarity are saved with the project.
        MoonPhaseAudioProcessor a;
        setPlain (a, param::trackAlignDelay, -4.56f);
        setPlain (a, param::trackAlignInvert, 1.0f);
        juce::MemoryBlock state;
        a.getStateInformation (state);
        MoonPhaseAudioProcessor b;
        b.setStateInformation (state.getData(), (int) state.getSize());
        check (std::abs (b.getTrackAlignDelayMs() + 4.56) < 0.006 && b.getTrackAlignInvert(), "DELAY and PHASE INVERT restored from the project");
    }

    // Phase (deg, lag positive) and gain (dB) of `out` relative to `in` for a sine at f.
    void measurePhaseGain (const std::vector<float>& in, const std::vector<float>& out, int lat, double f, double sr,
                           double& lagDeg, double& gainDb)
    {
        auto project = [&] (const std::vector<float>& x, int offset, double& re, double& im)
        {
            re = im = 0.0;
            const int start = (int) (0.5 * sr), len = (int) (std::round (1.0 * sr * f) / f);   // whole periods
            for (int i = start; i < start + len; ++i)
            {
                const double ph = juce::MathConstants<double>::twoPi * f * i / sr;
                re += x[(size_t) (i + offset)] * std::cos (ph);
                im += x[(size_t) (i + offset)] * std::sin (ph);
            }
        };
        double ar, ai, br, bi;
        project (in, 0, ar, ai);
        project (out, lat, br, bi);
        const std::complex<double> a (ar, -ai), b (br, -bi);
        const auto ratio = b / a;
        lagDeg = -std::arg (ratio) * 180.0 / juce::MathConstants<double>::pi;
        gainDb = 20.0 * std::log10 (std::abs (ratio));
    }

    void testRotation()
    {
        section ("Phase rotation (A4): exact angle at the centre frequency, flat amplitude, transparent at 0");
        const double sr = 48000.0;
        const int n = (int) (2.0 * sr);

        for (double deg : { 0.0, 30.0, 90.0, 150.0 })
        {
            Harness h (sr, 512, true, true, true);
            h.p.reset (new MoonPhaseAudioProcessor());
            setPlain (*h.p, param::trackAlignRotationHz, 60.0f);
            setPlain (*h.p, param::trackAlignRotation, (float) deg);
            h.p->prepareToPlay (sr, 512);
            const int lat = h.p->getLatencySamples();

            for (double f : { 60.0, 1000.0, 10000.0 })
            {
                const auto in = makeSine (1, n, sr, f, 0.5f)[0];
                Harness hh (sr, 512, true, true, true);
                hh.p.reset (new MoonPhaseAudioProcessor());
                setPlain (*hh.p, param::trackAlignRotationHz, 60.0f);
                setPlain (*hh.p, param::trackAlignRotation, (float) deg);
                hh.p->prepareToPlay (sr, 512);
                const auto out = hh.run ({ in, in }, nullptr, fixedBlocks (512));

                double lag = 0.0, gain = 0.0;
                measurePhaseGain (in, out[0], lat, f, sr, lag, gain);
                check (std::abs (gain) < 0.01, juce::String (deg, 0) + " deg: amplitude at " + juce::String (f, 0)
                                                   + " Hz unchanged (" + juce::String (gain, 4) + " dB)");
                if (f == 60.0)
                    check (std::abs (lag - deg) < 0.5, juce::String (deg, 0) + " deg: phase lag at 60 Hz = " + juce::String (lag, 2) + " deg");
            }
        }

        // Click-free changes of the rotation
        const double sr2 = 44100.0;
        auto in = makeSine (2, 4 * 44100, sr2, 100.0, 0.5f);
        for (auto& c : in)
            for (int i = 0; i < 441; ++i)
                c[(size_t) i] *= (float) i / 441.0f;
        const float limit = maxStep (in) * 2.5f;
        Harness h (sr2, 512, true, true, true);
        const auto out = h.run (in, nullptr, fixedBlocks (512), [&] (int pos)
        {
            if (pos >= 44100 && pos < 44100 + 512)         setPlain (*h.p, param::trackAlignRotation, 120.0f);
            if (pos >= 2 * 44100 && pos < 2 * 44100 + 512) setPlain (*h.p, param::trackAlignRotation, 30.0f);
            if (pos >= 3 * 44100 && pos < 3 * 44100 + 512) setPlain (*h.p, param::trackAlignRotationHz, 120.0f);
        });
        const float step = maxStep (out);
        check (step < limit, "rotation changes: max step " + juce::String (step, 5) + " < " + juce::String (limit, 5));
    }

    //==========================================================================
    // Stage 5: STEREO analysis
    const char* bandClassName (BandClass c)
    {
        switch (c)
        {
            case BandClass::NoSignal:          return "NoSignal";
            case BandClass::Ok:                return "Ok";
            case BandClass::Wide:              return "Wide";
            case BandClass::ProblemInParts:    return "ProblemInParts";
            case BandClass::PhaseProblem:      return "PhaseProblem";
            case BandClass::Polarity:          return "Polarity";
            case BandClass::InterChannelDelay: return "InterChannelDelay";
        }
        return "?";
    }

    juce::String describeStereo (const StereoAnalysisResult& r)
    {
        juce::String s;
        s << "valid " << (int) r.valid << " corr " << juce::String (r.correlation, 3) << " mono " << juce::String (r.monoShare, 3)
          << " icd " << juce::String (r.interChannelDelayMs, 3) << " ms (" << (int) r.interChannelDelay << ") bands:";
        for (auto& b : r.bands)
            s << " " << bandClassName (b.cls) << "(icc " << juce::String (b.coherence, 2) << ", ipd " << juce::String (b.phaseDiffDeg, 0)
              << ", prob " << juce::String (b.problemShare, 2) << ")";
        return s;
    }

    // Stereo multitone: 10 log-spaced tones per band with random phases; in the right
    // channel the tones of band b are shifted by shiftDeg[b].
    Signal makeBandTones (int n, double sr, const std::array<double, numStereoBands>& shiftDeg, unsigned seed)
    {
        std::mt19937 rng (seed);
        std::uniform_real_distribution<double> ph (0.0, 2.0 * juce::MathConstants<double>::pi);
        auto s = makeSilence (2, n);
        for (int b = 0; b < numStereoBands; ++b)
        {
            const double lo = stereoBandEdgesHz[(size_t) b] * 1.1, hi = std::min (stereoBandEdgesHz[(size_t) b + 1] * 0.9, 0.45 * sr);
            for (int t = 0; t < 10; ++t)
            {
                const double f = lo * std::pow (hi / lo, t / 9.0);
                const double p = ph (rng), w = 2.0 * juce::MathConstants<double>::pi * f / sr;
                const double shift = shiftDeg[(size_t) b] * juce::MathConstants<double>::pi / 180.0;
                for (int i = 0; i < n; ++i)
                {
                    s[0][(size_t) i] += (float) (0.03 * std::sin (w * i + p));
                    s[1][(size_t) i] += (float) (0.03 * std::sin (w * i + p + shift));
                }
            }
        }
        return s;
    }

    StereoAnalysisResult analyseSig (const Signal& s, double sr)
    {
        return analyzeStereo (s[0].data(), s[1].data(), (int) s[0].size(), sr);
    }

    bool allBands (const StereoAnalysisResult& r, BandClass c)
    {
        for (auto& b : r.bands)
            if (b.cls != c) return false;
        return true;
    }

    void testStereoAnalysis()
    {
        section ("STEREO analysis (stage 5): six bands, L/R and M/S, known defects");

        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            const int n = (int) (config::stereoAnalysisSeconds * sr);
            const juce::String at = " @" + juce::String (sr / 1000.0, 1) + " kHz";

            // 1. Mono (L = R): everything fine
            {
                auto s = makeNoise (1, n, 0.3f, 11);
                s.push_back (s[0]);
                const auto r = analyseSig (s, sr);
                check (r.valid && allBands (r, BandClass::Ok) && r.problemBands == 0
                           && r.correlation > 0.999 && r.monoShare > 0.999 && r.widthPercent < 0.5 && ! r.interChannelDelay,
                       "L = R -> all bands OK, correlation 1, width 0 %" + at + "; " + describeStereo (r));
            }
            // 2. Independent L/R noise: intentionally wide, never a problem
            {
                const auto s = makeNoise (2, n, 0.3f, 12);
                const auto r = analyseSig (s, sr);
                check (r.valid && allBands (r, BandClass::Wide) && r.problemBands == 0
                           && std::abs (r.correlation) < 0.05 && std::abs (r.widthPercent - 100.0) < 5.0,
                       "decorrelated L/R -> all bands WIDE, no problems, width ~100 %" + at + "; " + describeStereo (r));
            }
            // 3. R = -L: polarity
            {
                auto s = makeNoise (1, n, 0.3f, 13);
                s.push_back (s[0]);
                for (auto& x : s[1]) x = -x;
                const auto r = analyseSig (s, sr);
                check (r.valid && allBands (r, BandClass::Polarity) && r.problemBands == numStereoBands
                           && r.correlation < -0.999 && r.monoShare < 0.001,
                       "R = -L -> all bands POLARITY, correlation -1" + at + "; " + describeStereo (r));
            }
            // 4. R delayed by 1 ms: inter-channel delay, comb filter in mono
            {
                auto s = makeNoise (1, n, 0.3f, 14);
                const int d = (int) std::lround (0.001 * sr);
                std::vector<float> rr ((size_t) n, 0.0f);
                for (int i = d; i < n; ++i) rr[(size_t) i] = s[0][(size_t) (i - d)];
                s.push_back (rr);
                const auto r = analyseSig (s, sr);
                int delayBands = 0;
                for (auto& b : r.bands) delayBands += b.cls == BandClass::InterChannelDelay ? 1 : 0;
                check (r.valid && r.interChannelDelay && std::abs (r.interChannelDelayMs - d * 1000.0 / sr) < 0.01
                           && delayBands >= 3 && r.problemBands >= 3,
                       "R 1 ms late -> inter-channel delay +1 ms found, comb bands flagged" + at + "; " + describeStereo (r));
                check (r.bands[0].cls == BandClass::Ok,
                       "R 1 ms late -> 20-80 Hz band left alone (phase there < 30 deg)" + at);
            }
            // 5. Phase shift in one band only
            for (int bad : { 1, 3 })
            {
                std::array<double, numStereoBands> shift {};
                shift[(size_t) bad] = 100.0;
                const auto s = makeBandTones (n, sr, shift, 15 + (unsigned) bad);
                const auto r = analyseSig (s, sr);
                bool othersOk = true;
                for (int b = 0; b < numStereoBands; ++b)
                    if (b != bad && r.bands[(size_t) b].cls != BandClass::Ok) othersOk = false;
                check (r.valid && r.bands[(size_t) bad].cls == BandClass::PhaseProblem && othersOk && r.problemBands == 1
                           && std::abs (std::abs (r.bands[(size_t) bad].phaseDiffDeg) - 100.0) < 3.0
                           && r.bands[(size_t) bad].phaseStability > 0.95,
                       "100 deg shift in band " + juce::String (bad + 1) + " only -> only that band PHASE PROBLEM, |ICPD| 100 deg"
                           + at + "; " + describeStereo (r));
            }
            // 6. Problem only during the first second
            {
                auto s = makeNoise (1, n, 0.3f, 17);
                s.push_back (s[0]);
                for (int i = 0; i < (int) sr; ++i) s[1][(size_t) i] = -s[1][(size_t) i];
                const auto r = analyseSig (s, sr);
                bool parts = true, segOk = true;
                for (auto& b : r.bands)
                {
                    parts = parts && b.cls == BandClass::ProblemInParts && std::abs (b.problemShare - 0.2) < 0.05;
                    segOk = segOk && b.problemSegments.size() == 1 && b.problemSegments[0].startSec < 0.1
                                  && std::abs (b.problemSegments[0].endSec - 1.0) < 0.15;
                }
                check (r.valid && parts, "inverted for 1 s of 5 -> all bands PROBLEM IN PARTS (~20 %)" + at + "; " + describeStereo (r));
                check (segOk, "inverted for 1 s of 5 -> one time segment 0..1 s per band" + at);
            }
            // 7. Silence and too low a level: no numbers
            {
                const auto r0 = analyseSig (makeSilence (2, n), sr);
                check (! r0.valid && r0.silent, "silence -> not valid (no numbers)" + at);
                const auto r1 = analyseSig (makeNoise (2, n, ampForDbfs (-85.0f), 18), sr);
                check (! r1.valid && r1.silent, "-85 dBFS noise -> too low, not valid" + at);
            }
            // 8. Correlated centre + decorrelated room (typical wide mix) is not a problem
            {
                auto c = makeNoise (1, n, 0.25f, 19);
                auto side = makeNoise (2, n, 0.15f, 20);
                Signal s { c[0], c[0] };
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < n; ++i) s[(size_t) ch][(size_t) i] += side[(size_t) ch][(size_t) i];
                const auto r = analyseSig (s, sr);
                check (r.valid && r.problemBands == 0 && r.correlation > 0.5,
                       "centre + room mix -> no problems" + at + "; " + describeStereo (r));
            }
            // 9. Band-limited input: empty bands report NO SIGNAL, not numbers
            {
                const auto s = makeSine (2, n, sr, 300.0, 0.5f);
                const auto r = analyseSig (s, sr);
                check (r.valid && r.bands[0].cls == BandClass::NoSignal && r.bands[5].cls == BandClass::NoSignal
                           && r.bands[2].cls != BandClass::NoSignal,
                       "300 Hz sine -> only its band has signal" + at + "; " + describeStereo (r));
            }
        }

        // Determinism (A7): same input -> identical result
        {
            const auto s = makeBandTones (240000, 48000.0, { 0.0, 0.0, 80.0, 0.0, 170.0, 0.0 }, 21);
            const auto a = analyseSig (s, 48000.0), b = analyseSig (s, 48000.0);
            bool same = a.problemBands == b.problemBands;
            for (int i = 0; i < numStereoBands; ++i)
                same = same && a.bands[(size_t) i].cls == b.bands[(size_t) i].cls
                            && a.bands[(size_t) i].phaseDiffDeg == b.bands[(size_t) i].phaseDiffDeg;
            check (same, "same input -> identical result");
            check (a.bands[2].cls == BandClass::PhaseProblem && a.bands[4].cls == BandClass::Polarity,
                   "80 deg -> PHASE PROBLEM, 170 deg -> POLARITY; " + describeStereo (a));
        }
    }

    void testStereoInPlugin (const juce::File& snapshotDir)
    {
        section ("STEREO analysis inside the plugin (capture, meters, statuses)");
        const double sr = 48000.0;
        const int n = (int) (6.0 * sr);

        auto waitForStereo = [] (Harness& h)
        {
            for (int i = 0; i < 300; ++i)
            {
                h.p->runPendingAnalysis();
                const auto s = h.p->getStereoAnalysis().status;
                if (s != StereoAnalysisStatus::Capturing && s != StereoAnalysisStatus::Calculating)
                    return;
                juce::Thread::sleep (10);
            }
        };

        {
            Harness h (sr, 512, false, false, true);
            check (h.p->getStereoAnalysis().status == StereoAnalysisStatus::Idle, "before ANALYZE -> idle");
            check (! h.p->getStereoAnalysis().metersValid, "no audio -> meters show no numbers");
            h.p->requestStereoAnalysis();
            check (h.p->getStereoAnalysis().status == StereoAnalysisStatus::WaitingForAudio, "requested, no audio -> WAITING FOR AUDIO");

            const auto in = makeBandTones (n, sr, { 0.0, 0.0, 120.0, 0.0, 0.0, 0.0 }, 31);
            const auto out = h.run (in, nullptr, fixedBlocks (512));
            const auto live = h.p->getStereoAnalysis();
            check (live.metersValid && live.correlation > 0.5 && live.correlation < 0.99,
                   "live meters: correlation " + juce::String (live.correlation, 3));
            // analysing does not change the audio by itself (only an applied solution does)
            const int lat = h.p->getLatencySamples();
            check (alignmentError (in, out, lat) < 1.0e-5f, "analysis alone does not change the audio");

            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            waitForStereo (h);
            std::cout << "  info: stereo analysis + optimizer took " << juce::String (juce::Time::getMillisecondCounterHiRes() - t0, 0) << " ms\n";
            const auto v = h.p->getStereoAnalysis();
            check (v.status == StereoAnalysisStatus::Corrected && v.hasResult && v.result.problemBands == 1
                       && v.result.bands[2].cls == BandClass::PhaseProblem,
                   "plugin: 120 deg in 200-500 Hz -> problem in that band, CORRECTED; " + describeStereo (v.result));
            check (h.p->applyPendingStereoSolution(), "solution applied to the parameters");

            h.p->setSavedEditorSize (1200, 800);
            std::unique_ptr<juce::AudioProcessorEditor> base (h.p->createEditor());
            if (auto* editor = dynamic_cast<MoonPhaseAudioProcessorEditor*> (base.get()))
                for (auto lang : { i18n::Lang::En, i18n::Lang::Ru })
                {
                    editor->setLanguage (lang, false);
                    editor->refreshNow();
                    const auto file = snapshotDir.getChildFile (juce::String ("editor_stereo_") + (lang == i18n::Lang::Ru ? "ru" : "en") + ".png");
                    file.deleteFile();
                    juce::FileOutputStream os (file);
                    juce::PNGImageFormat png;
                    check (os.openedOk() && png.writeImageToStream (editor->createComponentSnapshot (editor->getLocalBounds()), os),
                           "stereo snapshot written: " + file.getFileName());
                }
        }
        {
            Harness h (sr, 512, false, false, true);
            h.p->requestStereoAnalysis();
            auto in = makeNoise (1, n, 0.3f, 32);
            in.push_back (in[0]);
            for (auto& x : in[1]) x = -x;
            h.run (in, nullptr, fixedBlocks (512));
            const auto live = h.p->getStereoAnalysis();
            check (live.metersValid && live.correlation < -0.95 && live.widthPercent > 195.0,
                   "live meters: R = -L -> correlation " + juce::String (live.correlation, 3) + ", width " + juce::String (live.widthPercent, 1) + " %");
            waitForStereo (h);
            const auto v = h.p->getStereoAnalysis();
            check (v.status == StereoAnalysisStatus::Corrected && v.result.problemBands == numStereoBands,
                   "plugin: R = -L -> problems in all bands, CORRECTED");
        }
        {
            Harness h (sr, 512, false, false, true);
            h.p->requestStereoAnalysis();
            auto in = makeNoise (1, n, 0.3f, 33);
            in.push_back (in[0]);
            h.run (in, nullptr, fixedBlocks (512));
            waitForStereo (h);
            check (h.p->getStereoAnalysis().status == StereoAnalysisStatus::NoProblems, "plugin: L = R -> NO PROBLEMS");
        }
        {
            Harness h (sr, 512, false, false, true, true);
            h.p->requestStereoAnalysis();
            check (h.p->getStereoAnalysis().status == StereoAnalysisStatus::NeedsStereo, "mono track -> NEEDS STEREO");
        }
        {
            Harness h (sr, 512, false, false, false);
            check (h.p->getStereoAnalysis().status == StereoAnalysisStatus::BlockOff, "STEREO CORRECT off -> BLOCK OFF");
        }
    }

    //==========================================================================
    // Stage 6: STEREO correction DSP
    void setPlainS (MoonPhaseAudioProcessor& p, const juce::String& id, float plain)
    {
        auto* param = p.getState().getParameter (id);
        param->setValueNotifyingHost (param->convertTo0to1 (plain));
    }

    Signal correct (const Signal& in, double sr, const StereoSettings& s)
    {
        Signal out (2);
        renderStereoCorrection (in[0].data(), in[1].data(), (int) in[0].size(), sr, s, out[0], out[1]);
        return out;
    }

    double rmsDb (const std::vector<float>& x, int from)
    {
        double e = 0.0;
        for (size_t i = (size_t) from; i < x.size(); ++i) e += (double) x[i] * x[i];
        return 10.0 * std::log10 (e / (double) (x.size() - (size_t) from) + 1.0e-30);
    }

    void testStereoCorrectionDsp()
    {
        section ("STEREO correction (stage 6): crossover, rotation, M/S, L/R delay");

        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            const juce::String at = " @" + juce::String (sr / 1000.0, 1) + " kHz";
            const int n = (int) (2.0 * sr);

            // 1. Neutral settings: bit-exact (only the constant latency, removed by the renderer)
            {
                const auto in = makeNoise (2, n, 0.5f, 41);
                const auto out = correct (in, sr, StereoSettings());
                check (alignmentError (in, out, 0) == 0.0f, "neutral settings -> bit-exact" + at);
            }

            // 2. Same rotation in every band = a global rotation: magnitude flat,
            //    i.e. the six bands sum back flat (A6). Also the exact angle.
            {
                StereoSettings s;
                for (auto& r : s.rotationDeg) r = 60.0;
                double worstGain = 0.0, worstAngle = 0.0;
                for (double f : { 25.0, 50.0, 80.0, 120.0, 200.0, 350.0, 500.0, 800.0, 1000.0, 2500.0, 5000.0, 9000.0, 15000.0, 19000.0 })
                {
                    if (f > 0.43 * sr) continue;
                    auto in = makeSine (1, n, sr, f, 0.5f);
                    in.push_back (in[0]);
                    const auto out = correct (in, sr, s);
                    double lagL, gainL, lagR, gainR;
                    measurePhaseGain (in[0], out[0], 0, f, sr, lagL, gainL);
                    measurePhaseGain (in[1], out[1], 0, f, sr, lagR, gainR);
                    worstGain = std::max ({ worstGain, std::abs (gainL), std::abs (gainR) });
                    double diff = lagL - lagR;                       // R advanced relative to L by the rotation
                    while (diff > 180.0) diff -= 360.0;
                    while (diff < -180.0) diff += 360.0;
                    worstAngle = std::max (worstAngle, std::abs (diff - 60.0));
                }
                std::cout << "  info: 60 deg in all bands" << at << ": worst gain " << juce::String (worstGain, 4)
                          << " dB, worst angle error " << juce::String (worstAngle, 3) << " deg\n";
                check (worstGain < 0.05, "same rotation in all bands -> flat magnitude 25 Hz..19 kHz" + at);
                check (worstAngle < 0.5, "L/R phase difference = rotation within 0.5 deg, 25 Hz..19 kHz" + at);
            }

            // 3. Rotation fixes a phase problem in one band
            {
                const auto in = makeBandTones (n * 2, sr, { 0.0, 0.0, 0.0, 100.0, 0.0, 0.0 }, 42);
                const auto before = analyseSig (in, sr);
                StereoSettings s;
                s.rotationDeg[3] = before.bands[3].phaseDiffDeg;
                const auto out = correct (in, sr, s);
                Signal tail { std::vector<float> (out[0].begin() + (int) (0.3 * sr), out[0].end()),
                              std::vector<float> (out[1].begin() + (int) (0.3 * sr), out[1].end()) };
                const auto after = analyseSig (tail, sr);
                // tones near the band edges are partly in the neighbouring crossover bands,
                // which are not rotated: the correction is partial there
                check (after.problemBands == 0 && after.bands[3].monoShare > 0.85 && before.bands[3].monoShare < 0.6,
                       "rotation " + juce::String (s.rotationDeg[3], 1) + " deg in band 4 -> mono share "
                           + juce::String (before.bands[3].monoShare, 3) + " -> " + juce::String (after.bands[3].monoShare, 3) + at);
            }

            // 4. L/R delay correction: R 1 ms late -> after correction L and R are aligned
            {
                auto in = makeNoise (1, n, 0.5f, 43);
                const int d = (int) std::lround (0.00137 * sr);
                std::vector<float> rr ((size_t) n, 0.0f);
                for (int i = d; i < n; ++i) rr[(size_t) i] = in[0][(size_t) (i - d)];
                in.push_back (rr);
                StereoSettings s;
                s.delayMs = d * 1000.0 / sr;
                const auto out = correct (in, sr, s);
                float err = 0.0f;
                for (int i = (int) (0.1 * sr); i < n; ++i) err = std::max (err, std::abs (out[0][(size_t) i] - out[1][(size_t) i]));
                check (err < 1.0e-4f, "R " + juce::String (s.delayMs, 3) + " ms late, corrected -> L == R (err " + juce::String (err, 7) + ")" + at);
            }

            // 5. Width and M/S balance
            {
                const auto in = makeNoise (2, n, 0.5f, 44);
                StereoSettings s;
                for (auto& w : s.widthPercent) w = 0.0;
                const auto out = correct (in, sr, s);
                std::vector<float> side ((size_t) n);
                for (int i = 0; i < n; ++i) side[(size_t) i] = out[0][(size_t) i] - out[1][(size_t) i];
                check (rmsDb (side, (int) (0.1 * sr)) - rmsDb (out[0], (int) (0.1 * sr)) < -100.0, "width 0 % -> mono (L == R)" + at);

                StereoSettings b;
                for (auto& x : b.balanceDb) x = 6.0;
                const auto o2 = correct (in, sr, b);
                std::vector<float> mi ((size_t) n), si ((size_t) n), mo ((size_t) n), so ((size_t) n);
                for (int i = 0; i < n; ++i)
                {
                    mi[(size_t) i] = in[0][(size_t) i] + in[1][(size_t) i];  si[(size_t) i] = in[0][(size_t) i] - in[1][(size_t) i];
                    mo[(size_t) i] = o2[0][(size_t) i] + o2[1][(size_t) i];  so[(size_t) i] = o2[0][(size_t) i] - o2[1][(size_t) i];
                }
                const int st = (int) (0.2 * sr);
                const double change = (rmsDb (mo, st) - rmsDb (so, st)) - (rmsDb (mi, st) - rmsDb (si, st));
                check (std::abs (change - 6.0) < 0.2, "M/S balance +6 dB -> mid/side ratio +" + juce::String (change, 2) + " dB" + at);
            }
        }

        // 6. No clicks on large, sudden changes (rotation, width, delay, engaging the band path)
        {
            const double sr = 48000.0;
            const int n = 4 * 48000;
            auto in = makeSine (2, n, sr, 150.0, 0.5f);
            for (auto& c : in)
                for (int i = 0; i < 480; ++i) c[(size_t) i] *= (float) i / 480.0f;
            const float limit = maxStep (in) * 2.5f;

            Harness h (sr, 512, false, false, true);
            const auto out = h.run (in, nullptr, fixedBlocks (512), [&] (int pos)
            {
                if (pos >= 48000 && pos < 48000 + 512)       setPlainS (*h.p, param::stereoBandRotation (1), 180.0f);
                if (pos >= 72000 && pos < 72000 + 512)       setPlainS (*h.p, param::stereoBandWidth (1), 0.0f);
                if (pos >= 96000 && pos < 96000 + 512)       setPlainS (*h.p, param::stereoDelay, 3.0f);
                if (pos >= 120000 && pos < 120000 + 512)     setPlainS (*h.p, param::stereoAmount, 0.0f);
                if (pos >= 144000 && pos < 144000 + 512)     setPlainS (*h.p, param::stereoAmount, 100.0f);
                if (pos >= 168000 && pos < 168000 + 512)     h.set (param::stereoOn, false);
            });
            const float step = maxStep (out);
            check (step < limit, "STEREO changes (rotation 180, width 0, delay 3 ms, AMOUNT 0/100, off): max step "
                                     + juce::String (step, 5) + " < " + juce::String (limit, 5));
        }

        // 7. AMOUNT scales everything; AMOUNT 0 = original
        {
            MoonPhaseAudioProcessor p;
            setPlainS (p, param::stereoBandRotation (2), 90.0f);
            setPlainS (p, param::stereoBandWidth (2), 50.0f);
            setPlainS (p, param::stereoDelay, 2.0f);
            setPlainS (p, param::stereoAmount, 50.0f);
            const auto s = p.getEffectiveStereoSettings();
            check (std::abs (s.rotationDeg[2] - 45.0) < 0.1 && std::abs (s.widthPercent[2] - 75.0) < 0.1 && std::abs (s.delayMs - 1.0) < 0.01,
                   "AMOUNT 50 % -> half rotation, half width change, half delay");
            setPlainS (p, param::stereoAmount, 0.0f);
            const auto z = p.getEffectiveStereoSettings();
            check (z.bandsNeutral() && z.delayMs == 0.0, "AMOUNT 0 % -> neutral (original)");

            Harness h (48000.0, 512, false, false, true);
            setPlainS (*h.p, param::stereoBandRotation (2), 90.0f);
            setPlainS (*h.p, param::stereoAmount, 0.0f);
            const auto in = makeNoise (2, 48000, 0.5f, 45);
            const auto out = h.run (in, nullptr, fixedBlocks (512));
            const float amountErr = alignmentError (in, out, h.p->getLatencySamples());
            check (amountErr < 1.0e-7f, "plugin with AMOUNT 0 % -> bit-exact original (err " + juce::String (amountErr, 9) + ", latency " + juce::String (h.p->getLatencySamples()) + ")");
        }
    }

    //==========================================================================
    // Stage 7: optimizer
    juce::String describeSolution (const StereoSolution& s)
    {
        juce::String t;
        t << "status " << (int) s.status << " delay " << (int) s.delayUsed << " " << juce::String (s.settings.delayMs, 3) << " ms rot:";
        for (double r : s.settings.rotationDeg) t << " " << juce::String (r, 1);
        t << " gain:";
        for (double g : s.monoGainDb) t << " " << juce::String (g, 1);
        t << " spec " << juce::String (s.spectralDeviationDb, 2) << " dB, runs " << s.candidatesTried;
        return t;
    }

    StereoSolution optimiseSig (const Signal& s, double sr, std::array<bool, numStereoBands> manual = {})
    {
        const auto a = analyseSig (s, sr);
        return optimizeStereo (s[0].data(), s[1].data(), (int) s[0].size(), sr, a, manual);
    }

    void testStereoOptimizer()
    {
        section ("STEREO optimizer (stage 7): candidates checked on the audio, hard limits, minimal change");

        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            const juce::String at = " @" + juce::String (sr / 1000.0, 1) + " kHz";
            const int n = (int) (config::stereoAnalysisSeconds * sr);

            // R = -L: every band turned by 180 degrees, full mono energy back
            {
                auto s = makeNoise (1, n, 0.3f, 51);
                s.push_back (s[0]);
                for (auto& x : s[1]) x = -x;
                const auto sol = optimiseSig (s, sr);
                bool all = true;
                for (int b = 0; b < numStereoBands; ++b)
                    all = all && (sol.action[(size_t) b] == BandAction::Rotated || sol.action[(size_t) b] == BandAction::SmoothAligned)
                              && sol.monoAfter[(size_t) b] > 0.97;
                check (sol.status == StereoSolutionStatus::Applied && all && sol.spectralDeviationDb <= config::stereoMaxSpectralDeviationDb,
                       "R = -L -> every band corrected, mono restored, timbre unchanged" + at + "; " + describeSolution (sol));
            }
            // 100 degrees in one band only: only that band changes
            {
                const auto s = makeBandTones (n, sr, { 0.0, 100.0, 0.0, 0.0, 0.0, 0.0 }, 52);
                const auto sol = optimiseSig (s, sr);
                bool others = true;
                for (int b = 0; b < numStereoBands; ++b)
                    if (b != 1) others = others && sol.settings.rotationDeg[(size_t) b] == 0.0 && sol.action[(size_t) b] == BandAction::Fine;
                check (sol.status == StereoSolutionStatus::Applied && others && sol.action[1] == BandAction::Rotated
                           && std::abs (std::abs (sol.settings.rotationDeg[1]) - 100.0) < 30.0 && sol.monoAfter[1] > 0.9 && sol.monoBefore[1] < 0.7,
                       "100 deg in band 2 -> only band 2 rotated, mono " + juce::String (sol.monoBefore[1], 2) + " -> " + juce::String (sol.monoAfter[1], 2)
                           + at + "; " + describeSolution (sol));
            }
            // R 1 ms late: fixed by the L/R delay, not by rotations
            {
                auto s = makeNoise (1, n, 0.3f, 53);
                const int d = (int) std::lround (0.001 * sr);
                std::vector<float> rr ((size_t) n, 0.0f);
                for (int i = d; i < n; ++i) rr[(size_t) i] = s[0][(size_t) (i - d)];
                s.push_back (rr);
                const auto sol = optimiseSig (s, sr);
                double minAfter = 1.0;
                for (int b = 1; b < numStereoBands; ++b) minAfter = std::min (minAfter, sol.monoAfter[(size_t) b]);
                check (sol.status == StereoSolutionStatus::Applied && sol.delayUsed && std::abs (sol.settings.delayMs - 1.0) < 0.02
                           && sol.settings.bandsNeutral() && minAfter > 0.98,
                       "R 1 ms late -> L/R delay +1 ms, no rotations, mono restored in every band" + at + "; " + describeSolution (sol));
            }
            // Intentionally wide: nothing touched
            {
                const auto sol = optimiseSig (makeNoise (2, n, 0.3f, 54), sr);
                check (sol.status == StereoSolutionStatus::NothingToFix && sol.settings.bandsNeutral() && sol.settings.delayMs == 0.0,
                       "decorrelated (wide) -> NOTHING TO FIX, untouched" + at);
            }
            // Centre + room: nothing touched
            {
                auto c = makeNoise (1, n, 0.25f, 55);
                auto side = makeNoise (2, n, 0.15f, 56);
                Signal s { c[0], c[0] };
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < n; ++i) s[(size_t) ch][(size_t) i] += side[(size_t) ch][(size_t) i];
                const auto sol = optimiseSig (s, sr);
                check (sol.status == StereoSolutionStatus::NothingToFix && sol.settings.bandsNeutral(), "centre + room -> untouched" + at);
            }
            // Problem only in a part of the time: not changed automatically
            {
                auto s = makeNoise (1, n, 0.3f, 57);
                s.push_back (s[0]);
                for (int i = 0; i < (int) sr; ++i) s[1][(size_t) i] = -s[1][(size_t) i];
                const auto sol = optimiseSig (s, sr);
                bool parts = true;
                for (auto a : sol.action) parts = parts && a == BandAction::PartsOnly;
                check (sol.status == StereoSolutionStatus::NoSafeImprovement && sol.settings.bandsNeutral() && parts,
                       "inverted only 1 s of 5 -> not changed automatically (PROBLEM IN PARTS)" + at);
            }
        }

        // MANUAL bands are never touched
        {
            auto s = makeNoise (1, 240000, 0.3f, 58);
            s.push_back (s[0]);
            for (auto& x : s[1]) x = -x;
            std::array<bool, numStereoBands> manual {};
            manual[2] = true;
            const auto sol = optimiseSig (s, 48000.0, manual);
            check (sol.settings.rotationDeg[2] == 0.0 && sol.action[2] == BandAction::Manual
                       && (sol.action[1] == BandAction::Rotated || sol.action[1] == BandAction::SmoothAligned)
                       && sol.monoAfter[2] < 0.2 && sol.monoAfter[1] > 0.3 && sol.monoAfter[4] > 0.8 && sol.monoAfter[0] > 0.95,
                   "MANUAL band 3 left alone (still " + juce::String (sol.monoAfter[2], 2) + " mono), others corrected; " + describeSolution (sol));
        }
        // Deterministic
        {
            const auto s = makeBandTones (240000, 48000.0, { 0.0, 0.0, 80.0, 0.0, 170.0, 0.0 }, 59);
            const auto a = optimiseSig (s, 48000.0), b = optimiseSig (s, 48000.0);
            check (a.settings == b.settings && a.monoGainDb == b.monoGainDb, "same input -> identical solution");
            auto fixedOrSafe = [] (BandAction x) { return x == BandAction::Rotated || x == BandAction::SmoothAligned || x == BandAction::NoSafeImprovement; };
            check (a.status == StereoSolutionStatus::Applied && fixedOrSafe (a.action[2]) && fixedOrSafe (a.action[4])
                       && a.spectralDeviationDb <= config::stereoMaxSpectralDeviationDb,
                   "80 / 170 deg bands: corrected as far as the timbre limit allows; " + describeSolution (a));
        }
    }

    //==========================================================================
    void testStereoEndToEnd()
    {
        section ("STEREO end to end: ANALYZE -> auto correction -> output, MANUAL / AUTO, project state");
        const double sr = 48000.0;
        const int n = (int) (6.0 * sr);

        auto analyse = [] (Harness& h)
        {
            for (int i = 0; i < 400; ++i)
            {
                h.p->runPendingAnalysis();
                const auto s = h.p->getStereoAnalysis().status;
                if (s != StereoAnalysisStatus::Capturing && s != StereoAnalysisStatus::Calculating)
                    break;
                juce::Thread::sleep (10);
            }
            h.p->applyPendingStereoSolution();
        };

        auto in = makeBandTones (n, sr, { 0.0, 0.0, 120.0, 0.0, 0.0, 0.0 }, 61);
        Harness h (sr, 512, false, false, true);
        h.p->requestStereoAnalysis();
        h.run (in, nullptr, fixedBlocks (512));
        analyse (h);
        check (h.p->getStereoAnalysis().status == StereoAnalysisStatus::Corrected, "after ANALYZE -> CORRECTED");
        const float rot = h.p->getState().getRawParameterValue (param::stereoBandRotation (2))->load();
        std::cout << "  info: " << describeSolution (h.p->getStereoAnalysis().solution) << "\n";
        check (std::abs (rot) > 60.0f, "band 3 rotation parameter set automatically (" + juce::String (rot, 1) + " deg)");

        // the corrected output really is better in mono
        const auto out = h.run (in, nullptr, fixedBlocks (512));
        Signal tail { std::vector<float> (out[0].begin() + 48000, out[0].end()), std::vector<float> (out[1].begin() + 48000, out[1].end()) };
        Signal tin { std::vector<float> (in[0].begin() + 48000, in[0].end()), std::vector<float> (in[1].begin() + 48000, in[1].end()) };
        const auto ra = analyseSig (tail, sr), rb = analyseSig (tin, sr);
        const auto sol = h.p->getStereoAnalysis().solution;
        const double measuredGain = 10.0 * std::log10 (ra.bands[2].monoShare / rb.bands[2].monoShare);
        check (measuredGain > 3.0 && std::abs (measuredGain - sol.monoGainDb[2]) < 1.0,
               "plugin output: band 3 mono share " + juce::String (rb.bands[2].monoShare, 3) + " -> " + juce::String (ra.bands[2].monoShare, 3)
                   + " (+" + juce::String (measuredGain, 1) + " dB; optimizer predicted +" + juce::String (sol.monoGainDb[2], 1) + " dB)");
        double maxDb = -300.0, worst = 0.0;
        for (size_t i = 0; i < rb.fineLDb.size(); ++i) maxDb = std::max ({ maxDb, rb.fineLDb[i], rb.fineRDb[i] });
        for (size_t i = 0; i < ra.fineLDb.size(); ++i)
            if (rb.fineLDb[i] > maxDb - 30.0)
                worst = std::max ({ worst, std::abs (ra.fineLDb[i] - rb.fineLDb[i]), std::abs (ra.fineRDb[i] - rb.fineRDb[i]) });
        std::cout << "  info: worst third-octave change of L/R after correction (bands within 30 dB of the loudest): " << juce::String (worst, 3) << " dB\n";
        check (worst < 1.0, "plugin output: timbre of L and R unchanged (< 1 dB per third octave)");

        // realistic case: R passed through an all-pass (phase drifts smoothly with frequency,
        // as after phase-shifting processing). Mono must improve, timbre stay.
        {
            auto x = makeNoise (1, n, 0.3f, 62);
            std::vector<float> rr ((size_t) n);
            const double w = std::tan (juce::MathConstants<double>::pi * 700.0 / sr), a1 = (w - 1.0) / (w + 1.0);
            double x1 = 0.0, y1 = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double y = a1 * x[0][(size_t) i] + x1 - a1 * y1;
                x1 = x[0][(size_t) i]; y1 = y;
                rr[(size_t) i] = (float) y;
            }
            Signal ap { x[0], rr };
            const auto solAp = optimiseSig (Signal { std::vector<float> (ap[0].begin(), ap[0].begin() + 240000),
                                                     std::vector<float> (ap[1].begin(), ap[1].begin() + 240000) }, sr);
            const auto outAp = correct (ap, sr, solAp.settings);
            Signal t2 { std::vector<float> (outAp[0].begin() + 48000, outAp[0].end()), std::vector<float> (outAp[1].begin() + 48000, outAp[1].end()) };
            Signal i2 { std::vector<float> (ap[0].begin() + 48000, ap[0].end()), std::vector<float> (ap[1].begin() + 48000, ap[1].end()) };
            const auto aa = analyseSig (t2, sr), ab = analyseSig (i2, sr);
            std::cout << "  info: all-pass on R (700 Hz): " << describeSolution (solAp) << "\n";
            std::cout << "  info: mono share per band before/after:";
            for (int b = 0; b < numStereoBands; ++b)
                std::cout << " " << juce::String (ab.bands[(size_t) b].monoShare, 2) << "->" << juce::String (aa.bands[(size_t) b].monoShare, 2);
            std::cout << "  overall " << juce::String (ab.monoShare, 3) << "->" << juce::String (aa.monoShare, 3) << "\n";
            check (solAp.status == StereoSolutionStatus::Applied && aa.monoShare > ab.monoShare + 0.05 && solAp.spectralDeviationDb <= config::stereoMaxSpectralDeviationDb,
                   "R through a 700 Hz all-pass -> mono compatibility " + juce::String (ab.monoShare, 3) + " -> " + juce::String (aa.monoShare, 3) + ", timbre within limit");
        }

        // MANUAL: the user's value survives a new analysis; AUTO restores the optimizer's value
        h.p->setStereoManual (2, true);
        setPlainS (*h.p, param::stereoBandRotation (2), 10.0f);
        h.p->requestStereoAnalysis();
        h.run (in, nullptr, fixedBlocks (512));
        analyse (h);
        check (std::abs (h.p->getState().getRawParameterValue (param::stereoBandRotation (2))->load() - 10.0f) < 0.01f,
               "MANUAL band keeps the user's value after a new ANALYZE");

        juce::MemoryBlock state;
        h.p->getStateInformation (state);
        MoonPhaseAudioProcessor q;
        q.setStateInformation (state.getData(), (int) state.getSize());
        const auto qv = q.getStereoAnalysis();
        check (q.isStereoManual (2) && ! q.isStereoManual (1), "project: MANUAL flags restored");
        check (qv.hasSolution && qv.solution.status == StereoSolutionStatus::NothingToFix && qv.solution.action[2] == BandAction::Manual,
               "project: the optimizer decision restored (labels after reopening)");
        check (std::abs (q.getState().getRawParameterValue (param::stereoBandRotation (2))->load() - 10.0f) < 0.01f,
               "project: band parameters restored");

        h.p->resetStereoUnitToAuto (2);
        check (! h.p->isStereoManual (2), "AUTO: band is AUTO again");
        h.p->setStereoManual (0, true);
        setPlainS (*h.p, param::stereoBandWidth (0), 150.0f);
        h.p->resetAllStereoToAuto();
        check (! h.p->isStereoManual (0) && std::abs (h.p->getState().getRawParameterValue (param::stereoBandWidth (0))->load() - 100.0f) < 0.01f,
               "RESET ALL TO AUTO: manual changes undone");

        // A/B covers the stereo settings
        setPlainS (*h.p, param::stereoAmount, 100.0f);
        h.p->toggleAB();
        setPlainS (*h.p, param::stereoAmount, 30.0f);
        h.p->toggleAB();
        check (std::abs (h.p->getState().getRawParameterValue (param::stereoAmount)->load() - 100.0f) < 0.01f, "A/B: AMOUNT belongs to the slot");
    }

    //==========================================================================
    // Stage 9: validation
    bool allFinite (const Signal& s)
    {
        for (auto& c : s)
            for (float x : c)
                if (! std::isfinite (x)) return false;
        return true;
    }

    void setStrongCorrection (MoonPhaseAudioProcessor& p)
    {
        for (int b = 0; b < numStereoBands; ++b)
        {
            setPlainS (p, param::stereoBandRotation (b), (float) (30 * b - 75));
            setPlainS (p, param::stereoBandWidth (b), 80.0f + 10.0f * (float) b);
            setPlainS (p, param::stereoBandBalance (b), 1.0f);
        }
        setPlainS (p, param::stereoDelay, 0.7f);
        setPlainS (p, param::trackAlignDelay, -4.3f);
        setPlainS (p, param::trackAlignRotation, 60.0f);
    }

    //==========================================================================
    // Smooth (all-pass) correction
    void testSmoothCorrection()
    {
        section ("Smooth phase correction: flat magnitude per channel, AMOUNT steps, no clicks");
        const double sr = 48000.0;
        const int n = 240000;

        // R through a 700 Hz all-pass (a realistic phase problem)
        auto x = makeNoise (1, n, 0.3f, 91);
        std::vector<float> rr ((size_t) n);
        {
            const double w = std::tan (juce::MathConstants<double>::pi * 700.0 / sr), a1 = (w - 1.0) / (w + 1.0);
            double x1 = 0.0, y1 = 0.0;
            for (int i = 0; i < n; ++i) { const double y = a1 * x[0][(size_t) i] + x1 - a1 * y1; x1 = x[0][(size_t) i]; y1 = y; rr[(size_t) i] = (float) y; }
        }
        const Signal ap { x[0], rr };
        const auto sol = optimiseSig (ap, sr);
        check (sol.smoothUsed && sol.monoOverallAfter > 0.99 && sol.spectralDeviationDb < 0.2,
               "all-pass on R -> smooth correction, mono " + juce::String (sol.monoOverallBefore, 3) + " -> " + juce::String (sol.monoOverallAfter, 3)
                   + ", timbre " + juce::String (sol.spectralDeviationDb, 2) + " dB");

        // every channel keeps an exactly flat magnitude (no dips anywhere)
        {
            StereoSettings s;
            s.smooth = sol.smoothTable[10];
            double worst = 0.0;
            for (double f = 25.0; f < 20000.0; f *= 1.18)
            {
                auto in = makeSine (1, 96000, sr, f, 0.5f);
                in.push_back (in[0]);
                const auto out = correct (in, sr, s);
                double lag, gL, gR;
                measurePhaseGain (in[0], out[0], 0, f, sr, lag, gL);
                measurePhaseGain (in[1], out[1], 0, f, sr, lag, gR);
                worst = std::max ({ worst, std::abs (gL), std::abs (gR) });
            }
            check (worst < 0.01, "smooth correction: magnitude of L and R flat within " + juce::String (worst, 4) + " dB, 25 Hz..20 kHz (no dips)");
        }

        // AMOUNT table: monotone, 0 % = nothing
        {
            check (! sol.smoothTable[0].active(), "AMOUNT 0 % -> no smooth correction");
            double prev = -1.0;
            bool monotone = true;
            juce::String steps;
            for (int k : { 0, 3, 5, 7, 10 })
            {
                StereoSettings s;
                s.smooth = sol.smoothTable[(size_t) k];
                const auto out = correct (ap, sr, s);
                Signal tail { std::vector<float> (out[0].begin() + 24000, out[0].end()), std::vector<float> (out[1].begin() + 24000, out[1].end()) };
                const double m = analyseSig (tail, sr).monoShare;
                monotone = monotone && m >= prev - 0.02;
                prev = m;
                steps << " " << k * 10 << "%:" << juce::String (m, 2);
            }
            check (monotone && prev > 0.99, "AMOUNT steps raise mono compatibility step by step:" + steps);
        }

        // in the plugin: AMOUNT moves and STEREO off/on with the smooth correction active: no clicks
        {
            const int len = 6 * 48000;
            auto src = makeNoise (1, len, 0.3f, 92);
            std::vector<float> r2 ((size_t) len);
            const double w = std::tan (juce::MathConstants<double>::pi * 700.0 / sr), a1 = (w - 1.0) / (w + 1.0);
            double x1 = 0.0, y1 = 0.0;
            for (int i = 0; i < len; ++i) { const double y = a1 * src[0][(size_t) i] + x1 - a1 * y1; x1 = src[0][(size_t) i]; y1 = y; r2[(size_t) i] = (float) y; }
            const Signal in { src[0], r2 };

            Harness h (sr, 512, false, false, true);
            h.p->requestStereoAnalysis();
            h.run (in, nullptr, fixedBlocks (512));
            for (int i = 0; i < 400; ++i)
            {
                h.p->runPendingAnalysis();
                const auto st = h.p->getStereoAnalysis().status;
                if (st != StereoAnalysisStatus::Capturing && st != StereoAnalysisStatus::Calculating) break;
                juce::Thread::sleep (10);
            }
            h.p->applyPendingStereoSolution();
            check (h.p->getEffectiveStereoSettings().smooth.active(), "plugin: smooth correction active after ANALYZE");

            // sine through the same plugin while AMOUNT and the block switch
            auto sine = makeSine (2, len, sr, 120.0, 0.5f);
            for (auto& c : sine) for (int i = 0; i < 480; ++i) c[(size_t) i] *= (float) i / 480.0f;
            const float limit = maxStep (sine) * 2.5f;
            const auto out = h.run (sine, nullptr, fixedBlocks (512), [&] (int pos)
            {
                if (pos >= 48000 && pos < 48000 + 512)   setPlainS (*h.p, param::stereoAmount, 40.0f);
                if (pos >= 96000 && pos < 96000 + 512)   setPlainS (*h.p, param::stereoAmount, 0.0f);
                if (pos >= 144000 && pos < 144000 + 512) setPlainS (*h.p, param::stereoAmount, 100.0f);
                if (pos >= 192000 && pos < 192000 + 512) h.set (param::stereoOn, false);
                if (pos >= 240000 && pos < 240000 + 512) h.set (param::stereoOn, true);
            });
            // (the first samples still carry the previous test signal through the latency)
            Signal measured { std::vector<float> (out[0].begin() + 4096, out[0].end()), std::vector<float> (out[1].begin() + 4096, out[1].end()) };
            const float step = maxStep (measured);
            check (step < limit, "smooth correction: AMOUNT 100/40/0/100 %, STEREO off/on -> max step " + juce::String (step, 5) + " < " + juce::String (limit, 5));
            check (allFinite (out), "smooth correction: output finite");

            // project round trip keeps the smooth correction
            juce::MemoryBlock state;
            h.p->getStateInformation (state);
            MoonPhaseAudioProcessor q;
            q.setStateInformation (state.getData(), (int) state.getSize());
            check (q.getEffectiveStereoSettings().smooth == h.p->getEffectiveStereoSettings().smooth, "project: smooth correction restored exactly");
        }
    }

    //==========================================================================
    // Switching modules: no dips, no clicks, no timing drift
    std::vector<double> windowDb (const Signal& s, int window)
    {
        std::vector<double> db;
        for (size_t i = 0; i + (size_t) window <= s[0].size(); i += (size_t) window)
        {
            double e = 0.0;
            for (auto& c : s) for (size_t k = i; k < i + (size_t) window; ++k) e += (double) c[k] * c[k];
            db.push_back (10.0 * std::log10 (e / (window * (double) s.size()) + 1.0e-20));
        }
        return db;
    }

    double medianOf (std::vector<double> v)
    {
        std::sort (v.begin(), v.end());
        return v.empty() ? 0.0 : v[v.size() / 2];
    }

    void testSwitching()
    {
        section ("Switching modules while correcting: no level dips, no clicks, no timing drift");
        const double sr = 48000.0;
        const int n = 3 * 48000, at = 48000 + 13;          // switch in the middle of a block
        const int win = (int) (0.010 * sr);

        struct Toggle { const char* name; std::function<void (MoonPhaseAudioProcessor&, Harness&)> on, off; };
        const std::vector<Toggle> toggles {
            { "TRACK ALIGN", [] (MoonPhaseAudioProcessor&, Harness& h) { h.set (param::trackAlignOn, false); },
                             [] (MoonPhaseAudioProcessor&, Harness& h) { h.set (param::trackAlignOn, true); } },
            { "STEREO CORRECT", [] (MoonPhaseAudioProcessor&, Harness& h) { h.set (param::stereoOn, false); },
                                [] (MoonPhaseAudioProcessor&, Harness& h) { h.set (param::stereoOn, true); } },
            { "BYPASS", [] (MoonPhaseAudioProcessor&, Harness& h) { h.set (param::bypass, true); },
                        [] (MoonPhaseAudioProcessor&, Harness& h) { h.set (param::bypass, false); } },
            { "ORIGINAL / CORRECTED", [] (MoonPhaseAudioProcessor&, Harness& h) { h.set (param::listenOriginal, true); },
                                      [] (MoonPhaseAudioProcessor&, Harness& h) { h.set (param::listenOriginal, false); } },
            { "A / B", [] (MoonPhaseAudioProcessor& p, Harness&) { p.toggleAB(); },
                       [] (MoonPhaseAudioProcessor& p, Harness&) { p.toggleAB(); } },
            { "MONO", [] (MoonPhaseAudioProcessor&, Harness& h) { h.set (param::monoCheck, true); },
                      [] (MoonPhaseAudioProcessor&, Harness& h) { h.set (param::monoCheck, false); } },
            { "AMOUNT 100 -> 0", [] (MoonPhaseAudioProcessor& p, Harness&) { setPlainS (p, param::stereoAmount, 0.0f); },
                                 [] (MoonPhaseAudioProcessor& p, Harness&) { setPlainS (p, param::stereoAmount, 100.0f); } },
        };

        for (const auto& tg : toggles)
            for (bool backwards : { false, true })
            {
                // ---- level: correlated stereo noise (centre + some side), strong corrections
                auto c = makeNoise (1, n, 0.3f, 101);
                auto side = makeNoise (2, n, 0.1f, 102);
                Signal in { c[0], c[0] };
                for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < n; ++i) in[(size_t) ch][(size_t) i] += side[(size_t) ch][(size_t) i];
                const auto sc = makeNoise (2, n, 0.3f, 103);

                Harness h (sr, 512, true, true, true);
                if (std::string (tg.name) == "A / B") { h.p->toggleAB(); h.p->toggleAB(); }   // slot B exists
                setStrongCorrection (*h.p);
                if (std::string (tg.name) == "A / B")
                {
                    h.p->toggleAB();                         // B: neutral settings
                    for (int b = 0; b < numStereoBands; ++b)
                    {
                        setPlainS (*h.p, param::stereoBandRotation (b), 0.0f);
                        setPlainS (*h.p, param::stereoBandWidth (b), 100.0f);
                    }
                    h.p->toggleAB();                         // back to A (strong)
                }
                if (backwards) tg.on (*h.p, h);               // start in the switched state, switch back
                bool done = false;
                const auto out = h.run (in, &sc, fixedBlocks (512), [&] (int pos)
                {
                    if (! done && pos >= at - 512)
                    {
                        done = true;
                        (backwards ? tg.off : tg.on) (*h.p, h);
                    }
                });

                const auto db = windowDb (out, win);
                const int sw = at / win;
                std::vector<double> before (db.begin() + sw - 30, db.begin() + sw - 3), after (db.begin() + sw + 15, db.begin() + sw + 45);
                const double ref = std::min (medianOf (before), medianOf (after));
                double lowest = 1.0e9;
                for (int k = sw - 3; k < sw + 15; ++k) lowest = std::min (lowest, db[(size_t) k]);
                const double dip = lowest - ref;
                const auto label = juce::String (tg.name) + (backwards ? " (back)" : "");
                check (dip > -1.5, label + ": no level dip while switching (lowest 10 ms window " + juce::String (dip, 2) + " dB vs before/after)");

                // ---- clicks: sine through the same switch
                auto sine = makeSine (2, n, sr, 90.0, 0.5f);
                for (auto& ch : sine) for (int i = 0; i < 480; ++i) ch[(size_t) i] *= (float) i / 480.0f;
                const float limit = maxStep (sine) * 2.5f;
                Harness hs (sr, 512, true, true, true);
                setStrongCorrection (*hs.p);
                if (backwards) tg.on (*hs.p, hs);
                bool doneS = false;
                const auto outS = hs.run (sine, &sine, fixedBlocks (512), [&] (int pos)
                {
                    if (! doneS && pos >= at - 512)
                    {
                        doneS = true;
                        (backwards ? tg.off : tg.on) (*hs.p, hs);
                    }
                });
                const float step = maxStep (outS);
                check (step < limit, label + ": no click (max step " + juce::String (step, 5) + " < " + juce::String (limit, 5) + ")");
            }

        // ---- timing: switch everything on and off repeatedly, end neutral -> output = input delayed by the latency
        {
            Harness h (sr, 256, true, true, true);
            const auto in = makeNoise (2, 4 * 48000, 0.5f, 104);
            const auto sc = makeNoise (2, 4 * 48000, 0.5f, 105);
            const int lat = h.p->getLatencySamples();
            const auto out = h.run (in, &sc, randomBlocks (700, 106), [&] (int pos)
            {
                const int k = pos / 9600;
                h.set (param::trackAlignOn, k % 2 == 0 || pos > 3 * 48000);
                h.set (param::stereoOn, k % 3 != 1 || pos > 3 * 48000);
                h.set (param::bypass, k == 5 && pos < 3 * 48000);
                check (h.p->getLatencySamples() == lat, "latency constant while switching");
            });
            Signal tailIn { std::vector<float> (in[0].begin(), in[0].end() - 48000 / 2), std::vector<float> (in[1].begin(), in[1].end() - 48000 / 2) };
            float err = 0.0f;
            for (size_t c = 0; c < 2; ++c)
                for (size_t i = (size_t) (3.5 * 48000); i < out[c].size(); ++i)
                    err = std::max (err, std::abs (out[c][i] - in[c][i - (size_t) lat]));
            check (err < 1.0e-6f, "after many switches: output = input delayed by exactly the latency (err " + juce::String (err, 8) + ")");
        }

        // ---- difference monitor: neutral settings -> silence; with a correction -> exactly corrected - original
        {
            Harness h (sr, 512, false, true, true);
            h.set (param::listenDelta, true);
            h.p->prepareToPlay (sr, 512);
            const auto in = makeNoise (2, 48000, 0.5f, 107);
            const auto out = h.run (in, nullptr, fixedBlocks (512));
            float peak = 0.0f;
            for (auto& c : out) for (size_t i = 4800; i < c.size(); ++i) peak = std::max (peak, std::abs (c[i]));
            check (peak < 1.0e-6f, "Δ with nothing changed -> silence (peak " + juce::String (peak, 8) + ")");
        }
        {
            Harness h (sr, 512, false, false, true);
            h.set (param::monoCheck, true);
            h.p->prepareToPlay (sr, 512);
            const auto in = makeNoise (2, 48000, 0.5f, 108);
            const auto out = h.run (in, nullptr, fixedBlocks (512));
            float diff = 0.0f;
            for (size_t i = 0; i < out[0].size(); ++i) diff = std::max (diff, std::abs (out[0][i] - out[1][i]));
            check (diff < 1.0e-6f, "MONO -> L == R");
        }
    }

    //==========================================================================
    // TRACK ALIGN FOLLOW (per-hit rotation)
    void testFollow()
    {
        section ("TRACK ALIGN FOLLOW: rotation chosen per kick hit, glided, no clicks or dips");
        const double sr = 48000.0;
        const int n = 8 * 48000, period = 24000;
        const double pi = juce::MathConstants<double>::pi;

        // kick: decaying 55 Hz bursts every 0.5 s; bass: steady 53.33 Hz (its phase at each hit moves by 120 deg)
        std::vector<float> kick ((size_t) n, 0.0f), bass ((size_t) n);
        for (int h = 0; h * period < n; ++h)
            for (int i = 0; i < 9600 && h * period + i < n; ++i)
                kick[(size_t) (h * period + i)] = (float) (0.6 * std::exp (-i / (0.08 * sr)) * std::sin (2.0 * pi * 55.0 * i / sr));
        for (int i = 0; i < n; ++i)
            bass[(size_t) i] = (float) (0.4 * std::sin (2.0 * pi * 53.333 * i / sr));
        for (int i = 0; i < 480; ++i) bass[(size_t) i] *= (float) i / 480.0f;

        auto lowEnd = [&] (bool follow, Signal& outBass, int& hits)
        {
            Harness h (sr, 512, true, true, false);
            setPlain (*h.p, param::trackAlignRotationHz, 53.3f);
            setPlain (*h.p, param::trackAlignRotation, 60.0f);
            h.set (param::trackAlignFollow, follow);
            h.p->prepareToPlay (sr, 512);
            const int lat = h.p->getLatencySamples();
            const Signal main { bass, bass }, sc { kick, kick };
            outBass = h.run (main, &sc, fixedBlocks (512));
            hits = h.p->getTrackAlignEngine().getFollowHits();
            // the kick as the host plays it (compensated by the latency) + the processed bass
            double e = 0.0;
            for (int hIdx = 2; (hIdx + 1) * period + lat < n; ++hIdx)
                for (int i = 0; i < (int) (0.035 * sr); ++i)
                {
                    const int k = hIdx * period + i;
                    const double sum = kick[(size_t) k] + outBass[0][(size_t) (k + lat)];
                    e += sum * sum;
                }
            return 10.0 * std::log10 (e);
        };

        Signal offOut, onOut;
        int hitsOff = 0, hitsOn = 0;
        const double eOff = lowEnd (false, offOut, hitsOff);
        const double eOn = lowEnd (true, onOut, hitsOn);
        std::cout << "  info: FOLLOW low end on the hits " << juce::String (eOn - eOff, 2) << " dB vs the fixed rotation, " << hitsOn << " hits\n";
        check (hitsOn >= 14, "FOLLOW detects the kick hits (" + juce::String (hitsOn) + ")");
        check (eOn > eOff + 0.5, "FOLLOW: Kick + Bass low end on the hits stronger than with one fixed rotation (+" + juce::String (eOn - eOff, 2) + " dB)");

        // no clicks: the bass alone through FOLLOW stays smooth
        Signal measured { std::vector<float> (onOut[0].begin() + 4800, onOut[0].end()) };
        Signal reference { std::vector<float> (bass.begin() + 4800, bass.end()) };
        const float step = maxStep (measured), limit = maxStep (reference) * 2.5f;
        check (step < limit, "FOLLOW: no clicks on rotation changes (max step " + juce::String (step, 5) + " < " + juce::String (limit, 5) + ")");

        // no dips: the bass level stays constant (all-pass glide, no cross-mixing)
        // one window = exactly one bass period (900 samples): a steady sine has constant energy per window
        const auto db = windowDb (Signal { std::vector<float> (onOut[0].begin() + 48000, onOut[0].end()) }, 900);
        const double med = medianOf (db);
        double lowest = 1.0e9;
        for (double v : db) lowest = std::min (lowest, v);
        check (lowest - med > -1.0, "FOLLOW: no level dips in the bass (lowest one-period window " + juce::String (lowest - med, 2) + " dB vs median) at window " + juce::String ((int) (std::min_element (db.begin(), db.end()) - db.begin())) + " (hit every 50 windows, from 1 s)");

        // FOLLOW on/off while playing: no clicks
        {
            Harness h (sr, 512, true, true, false);
            setPlain (*h.p, param::trackAlignRotationHz, 53.3f);
            setPlain (*h.p, param::trackAlignRotation, 60.0f);
            const Signal main { bass, bass }, sc { kick, kick };
            const auto out = h.run (main, &sc, fixedBlocks (512), [&] (int pos)
            {
                if (pos >= 2 * 48000 && pos < 2 * 48000 + 512) h.set (param::trackAlignFollow, true);
                if (pos >= 5 * 48000 && pos < 5 * 48000 + 512) h.set (param::trackAlignFollow, false);
            });
            Signal m2 { std::vector<float> (out[0].begin() + 4800, out[0].end()) };
            const float st = maxStep (m2);
            check (st < limit, "FOLLOW on/off while playing: max step " + juce::String (st, 5));
        }
    }

    //==========================================================================
    // AI-1 band advisor
    void testAdvisor()
    {
        section ("AI-1 band advisor: holds back intentional width, never blocks a real problem");
        const double sr = 48000.0;
        const int n = 240000;
        check (bandAdvisorAvailable(), "advisor weights are trained (not the DSP-only fallback)");

        auto describeAi = [] (const StereoSolution& sol)
        {
            juce::String t;
            for (int b = 0; b < numStereoBands; ++b)
                t << " " << (int) sol.action[(size_t) b] << "(w" << juce::roundToInt (sol.aiWide[(size_t) b] * 100) << ")";
            return t;
        };

        // decorrelated -> wide, polarity -> problem
        {
            const auto r = analyseSig (makeNoise (2, n, 0.3f, 111), sr);
            const auto a = adviseBand (r, 3);
            check (a.valid && a.pWide > 0.8f, "advisor: decorrelated noise -> wide (" + juce::String (a.pWide, 2) + ")");
            auto pol = makeNoise (1, n, 0.3f, 112);
            pol.push_back (pol[0]);
            for (auto& x : pol[1]) x = -x;
            const auto r2 = analyseSig (pol, sr);
            const auto b = adviseBand (r2, 3);
            check (b.valid && b.pProblem > 0.8f, "advisor: R = -L -> problem (" + juce::String (b.pProblem, 2) + ")");
        }

        // Haas and chorus: intentional width must not be "corrected"
        auto haas = [&] (double ms)
        {
            auto x = makeNoise (1, n, 0.3f, 113);
            const int d = (int) std::lround (ms * 0.001 * sr);
            std::vector<float> r ((size_t) n, 0.0f);
            for (int i = d; i < n; ++i) r[(size_t) i] = x[0][(size_t) (i - d)];
            return Signal { x[0], r };
        };
        for (double ms : { 12.0, 25.0 })
        {
            const auto sig = haas (ms);
            const auto sol = optimiseSig (sig, sr);
            int dspProblems = 0;
            const auto an = analyseSig (sig, sr);
            for (auto& b : an.bands) dspProblems += (b.cls == BandClass::PhaseProblem || b.cls == BandClass::Polarity || b.cls == BandClass::InterChannelDelay) ? 1 : 0;
            std::cout << "  info: Haas " << ms << " ms: DSP rules flag " << dspProblems << " bands as problems; solution" << describeAi (sol) << "\n";
            check (! sol.smoothUsed && sol.settings.bandsNeutral() && sol.settings.delayMs == 0.0,
                   "Haas " + juce::String (ms, 0) + " ms (intentional width) is left alone");
        }
        {
            auto x = makeNoise (1, n, 0.3f, 114);
            std::vector<float> r ((size_t) n, 0.0f);
            for (int i = 0; i < n; ++i)
            {
                const double p = i - (0.012 * sr + 0.002 * sr * std::sin (2.0 * juce::MathConstants<double>::pi * 0.8 * i / sr));
                if (p < 0) continue;
                const int k = (int) p; const double f = p - k;
                if (k + 1 < n) r[(size_t) i] = (float) ((1 - f) * x[0][(size_t) k] + f * x[0][(size_t) k + 1]);
            }
            const auto sol = optimiseSig (Signal { x[0], r }, sr);
            std::cout << "  info: chorus: solution" << describeAi (sol) << "\n";
            check (! sol.smoothUsed && sol.settings.bandsNeutral() && sol.settings.delayMs == 0.0, "chorus (intentional width) is left alone");
        }
    }

    void testValidation()
    {
        section ("Validation (stage 9): sample rates x block sizes, latency, CPU, denormals, goniometer, clicks");

        // 1. every sample rate x block size, everything on and strongly correcting
        for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
            for (int block : { 32, 128, 512, 1024, 4096 })
            {
                Harness h (sr, block, true, true, true);
                setStrongCorrection (*h.p);
                const auto in = makeNoise (2, (int) sr, 0.5f, 71);
                const auto sc = makeNoise (2, (int) sr, 0.5f, 72);
                const auto out = h.run (in, &sc, randomBlocks (block, 73));
                double e = 0.0;
                for (auto& c : out) for (float x : c) e += (double) x * x;
                check (allFinite (out) && e > 1.0, "all on, strong correction, " + juce::String (sr, 0) + " Hz / block " + juce::String (block)
                                                       + ": finite, non-silent output");
            }

        // 2. neutral settings: output == input delayed by exactly the reported latency (TA on and off)
        for (double sr : { 44100.0, 96000.0 })
            for (bool ta : { true, false })
            {
                Harness h (sr, 256, true, ta, true);
                const auto in = makeNoise (2, (int) sr, 0.5f, 74);
                const auto sc = makeNoise (2, (int) sr, 0.5f, 75);
                const auto out = h.run (in, &sc, randomBlocks (700, 76));
                check (alignmentError (in, out, h.p->getLatencySamples()) < 1.0e-6f,
                       juce::String ("neutral, TA ") + (ta ? "on" : "off") + " @" + juce::String (sr, 0) + ": output = input delayed by the reported latency ("
                           + juce::String (h.p->getLatencySamples()) + " samples)");
            }

        // 3. BYPASS / ORIGINAL with corrections active: aligned original
        {
            Harness h (48000.0, 512, true, true, true, false, true);
            setStrongCorrection (*h.p);
            const auto in = makeNoise (2, 48000, 0.5f, 77);
            const auto out = h.run (in, nullptr, fixedBlocks (512));
            check (alignmentError (in, out, h.p->getLatencySamples()) < 1.0e-6f, "BYPASS with all corrections active -> latency-aligned original");
        }

        // 4. CPU: real-time factor of every ON/OFF combination (this machine, Release)
        for (auto [ta, scOn, name] : { std::tuple { false, false, "both off" }, std::tuple { true, false, "TRACK ALIGN" },
                                        std::tuple { false, true, "STEREO" }, std::tuple { true, true, "both on" } })
            for (auto [sr, block] : { std::pair { 48000.0, 512 }, std::pair { 96000.0, 64 } })
            {
                Harness h (sr, block, true, ta, scOn);
                setStrongCorrection (*h.p);
                const int n = (int) (4.0 * sr);
                const auto in = makeNoise (2, n, 0.5f, 78);
                const auto sc = makeNoise (2, n, 0.5f, 79);
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                h.run (in, &sc, fixedBlocks (block));
                const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
                const double rtf = ms / (4000.0);
                std::cout << "  info: CPU " << name << " @" << juce::String (sr / 1000.0, 0) << " kHz / " << block << ": "
                          << juce::String (rtf * 100.0, 2) << " % of one core\n";
                check (rtf < 0.25, juce::String ("CPU ") + name + " @" + juce::String (sr / 1000.0, 0) + " kHz / " + juce::String (block) + " below 25 % of one core");
            }

        // 5. denormals: silence after a signal must not cost more than the signal
        {
            const double sr = 48000.0;
            Harness h (sr, 256, true, true, true);
            setStrongCorrection (*h.p);
            const auto loud = makeNoise (2, (int) (2 * sr), 0.5f, 80);
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            h.run (loud, &loud, fixedBlocks (256));
            const double tLoud = juce::Time::getMillisecondCounterHiRes() - t0;
            const auto quiet = makeSilence (2, (int) (2 * sr));
            const auto t1 = juce::Time::getMillisecondCounterHiRes();
            const auto out = h.run (quiet, &quiet, fixedBlocks (256));
            const double tQuiet = juce::Time::getMillisecondCounterHiRes() - t1;
            std::cout << "  info: processing time signal " << juce::String (tLoud, 1) << " ms, silence after it " << juce::String (tQuiet, 1) << " ms\n";
            check (tQuiet < tLoud * 1.5 + 5.0, "no CPU spike in the silence after a signal (denormals)");
            float tail = 0.0f;
            for (auto& c : out) for (size_t i = out[0].size() / 2; i < c.size(); ++i) tail = std::max (tail, std::abs (c[i]));
            check (tail < 1.0e-6f, "silence in -> silence out (tail " + juce::String (tail, 9) + ")");
        }

        // 6. goniometer feed carries the corrected output
        {
            Harness h (48000.0, 512, false, false, true);
            auto in = makeNoise (1, 48000, 0.5f, 81);
            in.push_back (in[0]);
            for (auto& x : in[1]) x = -x;
            h.run (in, nullptr, fixedBlocks (512));
            std::vector<float> l (2048), r (2048);
            const int got = h.p->getStereoEngineForUi().readScope (l.data(), r.data(), 2048);
            bool opposite = got > 500;
            for (int i = 0; i < got; ++i) opposite = opposite && std::abs (l[(size_t) i] + r[(size_t) i]) < 1.0e-6f;
            check (opposite, "goniometer gets " + juce::String (got) + " output pairs (R = -L shows as opposite phase)");
            check (h.p->getStereoEngineForUi().readScope (l.data(), r.data(), 2048) == 0, "goniometer data is consumed once");
        }

        // 7. clicks: switching both blocks on/off while they correct
        {
            const double sr = 48000.0;
            const int n = 5 * 48000;
            auto in = makeSine (2, n, sr, 110.0, 0.5f);
            for (auto& c : in)
                for (int i = 0; i < 480; ++i) c[(size_t) i] *= (float) i / 480.0f;
            auto sc = makeSine (2, n, sr, 55.0, 0.5f);
            const float limit = maxStep (in) * 2.5f;
            Harness h (sr, 512, true, true, true);
            setStrongCorrection (*h.p);
            const auto out = h.run (in, &sc, fixedBlocks (512), [&] (int pos)
            {
                if (pos >= 48000 && pos < 48000 + 512)   h.set (param::stereoOn, false);
                if (pos >= 96000 && pos < 96000 + 512)   h.set (param::stereoOn, true);
                if (pos >= 144000 && pos < 144000 + 512) h.set (param::listenOriginal, true);
                if (pos >= 192000 && pos < 192000 + 512) h.set (param::listenOriginal, false);
            });
            const float step = maxStep (out);
            check (step < limit, "STEREO off/on and ORIGINAL/CORRECTED while correcting: max step " + juce::String (step, 5) + " < " + juce::String (limit, 5) + " at " + juce::String ((int) lastMaxStepIndex));
        }

        // 8. project round trip with every stereo parameter
        {
            MoonPhaseAudioProcessor a;
            setStrongCorrection (a);
            setPlainS (a, param::stereoAmount, 63.0f);
            a.setStereoManual (4, true);
            juce::MemoryBlock state;
            a.getStateInformation (state);
            MoonPhaseAudioProcessor b;
            b.setStateInformation (state.getData(), (int) state.getSize());
            bool same = true;
            for (auto* prm : a.getParameters())
                if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
                    same = same && std::abs (rp->getValue() - b.getState().getParameter (rp->getParameterID())->getValue()) < 1.0e-6f;
            check (same && b.isStereoManual (4) && ! b.isStereoManual (3), "project round trip: all parameters and MANUAL flags");
        }
    }

    //==========================================================================
    // AUDIT: neutrality, dead zone, threshold crossing, accumulation, null tests,
    // realtime vs offline. Measurements are printed as "audit:" lines.
    void audit (const juce::String& line) { std::cout << "  audit: " << line << std::endl; }

    juce::String hexOf (float v)
    {
        char buf[64];
        std::snprintf (buf, sizeof (buf), "%a", (double) v);
        return buf;
    }

    // null test: neutral settings -> output must equal the input delayed by the latency
    struct NullResult { float maxDiff = 0.0f; long long differing = 0; long long total = 0; };
    NullResult nullTest (Harness& h, const Signal& in, const Signal* sc, const std::function<int()>& blocks)
    {
        const auto out = h.run (in, sc, blocks);
        const int lat = h.p->getLatencySamples();
        NullResult r;
        for (size_t c = 0; c < out.size(); ++c)
            for (size_t i = 0; i < out[c].size(); ++i)
            {
                const float e = (int) i >= lat ? in[c][i - (size_t) lat] : 0.0f;
                const float d = std::abs (out[c][i] - e);
                r.maxDiff = std::max (r.maxDiff, d);
                r.differing += d != 0.0f ? 1 : 0;
                ++r.total;
            }
        return r;
    }

    void testAudit()
    {
        section ("AUDIT: does the plugin with neutral settings really change nothing?");
        const double sr = 48000.0;

        // ---- Q3: raw parameter values at their defaults (bit patterns), this platform
        {
            MoonPhaseAudioProcessor p;
            int nonExact = 0, total = 0;
            double worst = 0.0;
            juce::String worstName, worstHex;
            for (auto* prm : p.getParameters())
                if (auto* rp = dynamic_cast<juce::AudioParameterFloat*> (prm))
                {
                    ++total;
                    const float raw = rp->get();
                    const float def = rp->convertFrom0to1 (static_cast<juce::AudioProcessorParameter*> (rp)->getDefaultValue());
                    const auto& rg = rp->getNormalisableRange();
                    // the declared default before snapping: neutral values of our ranges
                    const float neutral = rg.start < 0.0f && rg.end > 0.0f ? 0.0f
                                        : (rp->getParameterID().contains ("width") ? 100.0f : def);
                    if (rp->getParameterID().contains ("rot") || rp->getParameterID().contains ("width")
                        || rp->getParameterID().contains ("bal") || rp->getParameterID() == "sc_delay" || rp->getParameterID() == "ta_delay")
                    {
                        const double res = std::abs ((double) raw - (double) neutral);
                        if (res != 0.0) ++nonExact;
                        if (res > worst) { worst = res; worstName = rp->getParameterID(); worstHex = hexOf (raw); }
                    }
                }
            audit ("Q3 parameter residues at default: " + juce::String (nonExact) + " of the neutral-valued parameters are not exactly neutral; worst "
                   + juce::String (worst, 12) + " (" + worstName + " = " + worstHex + ")");
            const auto e = p.getEffectiveStereoSettings();
            audit ("Q3 effective STEREO settings at default: " + juce::String (e.bandsNeutral() && e.delayMs == 0.0 && ! e.smooth.active() ? "exactly neutral" : "NOT neutral"));
        }

        // ---- Q2: dead zone = the smallest reachable non-zero values still reach the DSP
        {
            MoonPhaseAudioProcessor p;
            auto setP = [&] (const juce::String& id, float v) { setPlainS (p, id, v); };
            juce::String r;
            setP (param::stereoBandRotation (2), 0.1f);  r << "rot 0.1 deg -> " << juce::String (p.getEffectiveStereoSettings().rotationDeg[2], 6);
            setP (param::stereoBandRotation (2), 0.0f);
            setP (param::stereoBandWidth (2), 100.1f);   r << ", width 100.1 % -> " << juce::String (p.getEffectiveStereoSettings().widthPercent[2], 6);
            setP (param::stereoBandWidth (2), 100.0f);
            setP (param::stereoBandBalance (2), 0.05f);  r << ", M/S 0.05 dB -> " << juce::String (p.getEffectiveStereoSettings().balanceDb[2], 6);
            setP (param::stereoBandBalance (2), 0.0f);
            setP (param::stereoDelay, 0.001f);           r << ", L/R 0.001 ms -> " << juce::String (p.getEffectiveStereoSettings().delayMs, 6);
            audit ("Q2 smallest steps reach the DSP: " + r);
            setP (param::stereoDelay, 0.0f);
            setP (param::stereoBandRotation (2), 0.1f);
            juce::String am;
            for (float a : { 1.0f, 0.9f, 0.5f })
            {
                setP (param::stereoAmount, a);
                am << " AMOUNT " << juce::String (a, 1) << " % x 0.1 deg -> " << juce::String (p.getEffectiveStereoSettings().rotationDeg[2], 6) << ";";
            }
            audit ("Q2 dead zone only below the parameter resolution:" + am);
        }

        // ---- Q1 / Q4: automation sweeping band 3 rotation through 0 (-1.0 .. +1.0 deg in 0.1 steps)
        {
            const int n = 6 * 48000;
            auto c = makeNoise (1, n, 0.3f, 131);
            auto side = makeNoise (2, n, 0.1f, 132);
            Signal in { c[0], c[0] };
            for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < n; ++i) in[(size_t) ch][(size_t) i] += side[(size_t) ch][(size_t) i];
            auto sine = makeSine (2, n, sr, 90.0, 0.5f);
            for (auto& ch : sine) for (int i = 0; i < 480; ++i) ch[(size_t) i] *= (float) i / 480.0f;

            auto sweep = [&] (Harness& h) { return [&h] (int pos)
            {
                const double t = pos / 48000.0;                         // 1..5 s: -1.0 -> +1.0 deg
                const double deg = juce::jlimit (-1.0, 1.0, -1.0 + 0.5 * (t - 1.0));
                setPlainS (*h.p, param::stereoBandRotation (2), (float) deg);
            }; };

            Harness hn (sr, 512, false, false, true);
            const auto outN = hn.run (in, nullptr, fixedBlocks (512), sweep (hn));
            const auto db = windowDb (outN, 480);
            const double med = medianOf (db);
            double lowest = 1e9, highest = -1e9;
            for (size_t k = 100; k < db.size(); ++k) { lowest = std::min (lowest, db[k]); highest = std::max (highest, db[k]); }

            Harness hs (sr, 512, false, false, true);
            const auto outS = hs.run (sine, nullptr, fixedBlocks (512), sweep (hs));
            Signal mS { std::vector<float> (outS[0].begin() + 4096, outS[0].end()) };
            const float step = maxStep (mS), natural = maxStep (Signal { std::vector<float> (sine[0].begin() + 4096, sine[0].end()) });

            // where the output is exactly the delayed input (neutral) during the sweep
            const int lat = hn.p->getLatencySamples();
            long long exact = 0, inZero = 0;
            for (int i = 2 * 48000; i < 4 * 48000; ++i)
            {
                const bool same = outN[0][(size_t) i] == in[0][(size_t) (i - lat)];
                exact += same ? 1 : 0;
            }
            (void) inZero;
            audit ("Q1/Q4 sweep -1..+1 deg through 0: level 10 ms windows " + juce::String (lowest - med, 2) + " .. +" + juce::String (highest - med, 2)
                   + " dB vs median; max step " + juce::String (step / natural, 2) + "x a clean 90 Hz sine; samples equal to the input in 2..4 s: "
                   + juce::String (100.0 * exact / (2.0 * 48000.0), 1) + " %");
        }

        // ---- Q4 per frequency: a sine through the neutral <-> active transition (one-period windows)
        {
            juce::String r;
            for (double f : { 30.0, 100.0, 1000.0 })
            {
                const int n = 4 * 48000;
                const int period = (int) std::lround (48000.0 / f);
                auto sine = makeSine (2, n, sr, f, 0.5f);
                Harness h (sr, 512, false, false, true);
                const auto out = h.run (sine, nullptr, fixedBlocks (512), [&] (int pos)
                {
                    setPlainS (*h.p, param::stereoBandRotation (2), pos >= 2 * 48000 ? 0.1f : 0.0f);   // 0 -> 0.1 deg at 2 s
                });
                const auto db = windowDb (Signal { std::vector<float> (out[0].begin() + 48000, out[0].end()) }, period);
                const double med = medianOf (db);
                double lo = 1e9;
                for (double v : db) lo = std::min (lo, v);
                r << " " << juce::String (f, 0) << " Hz: " << juce::String (lo - med, 2) << " dB;";
            }
            audit ("Q4 band path switching in (0 -> 0.1 deg), lowest one-period level of a sine:" + r);
        }

        // ---- Q5: smallest non-zero setting in every band: what changes, and by how much
        {
            StereoSettings tiny;
            for (auto& r : tiny.rotationDeg) r = 0.1;
            double worstGain = 0.0, worstRel = 0.0;
            juce::String delays;
            for (double f : { 30.0, 100.0, 1000.0, 10000.0 })
            {
                auto x = makeSine (1, 96000, sr, f, 0.5f);
                x.push_back (x[0]);
                const auto y = correct (x, sr, tiny);
                double lagL, gL, lagR, gR;
                measurePhaseGain (x[0], y[0], 0, f, sr, lagL, gL);
                measurePhaseGain (x[1], y[1], 0, f, sr, lagR, gR);
                worstGain = std::max ({ worstGain, std::abs (gL), std::abs (gR) });
                worstRel = std::max (worstRel, std::abs ((lagL - lagR) - 0.1));
                delays << " " << juce::String (f, 0) << " Hz: " << juce::String (0.5 * (lagL + lagR) / 360.0 / f * 1000.0, 3) << " ms;";
            }
            audit ("Q5 every band at 0.1 deg: magnitude " + juce::String (worstGain, 4) + " dB, L/R angle error " + juce::String (worstRel, 4)
                   + " deg; common (L = R) delay of the band path:" + delays);
        }

        // ---- Q6: null tests, everything on, neutral settings
        {
            const int n = 10 * 48000;
            std::vector<float> clicks ((size_t) n, 0.0f);
            for (int i = 1000; i < n; i += 4801) { clicks[(size_t) i] = 0.9f; clicks[(size_t) i + 1] = -0.7f; }
            auto noise = makeNoise (2, n, 0.5f, 141);           // fully different L / R (pure side content)
            Signal stereo { noise[0], noise[1] }, transients { clicks, clicks };
            for (int i = 0; i < n; ++i) transients[1][(size_t) i] = -clicks[(size_t) i];   // opposite polarity on R
            const auto scSig = makeNoise (2, n, 0.5f, 142);

            juce::String r;
            long long worstDiffering = 0;
            float worstMax = 0.0f;
            for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
                for (auto blocks : { 0, 1, 2 })
                    for (const Signal* sig : { &stereo, &transients })
                    {
                        Harness h (rate, 512, true, true, true);
                        const auto res = nullTest (h, *sig, &scSig, blocks == 0 ? fixedBlocks (512) : blocks == 1 ? fixedBlocks (37) : randomBlocks (3000, 143));
                        worstMax = std::max (worstMax, res.maxDiff);
                        worstDiffering += res.differing;
                    }
            audit ("Q6 null test (TA + STEREO on, neutral; 44.1-192 kHz; blocks 512 / 37 / random 1..3000; stereo noise + polarity clicks): max |out - in| = "
                   + hexOf (worstMax) + ", differing samples " + juce::String (worstDiffering));
            check (worstMax == 0.0f, "null test: bit-identical to the delayed input");

            // long fragment: 3 minutes
            const int longN = 180 * 48000;
            const auto longSig = makeNoise (2, longN, 0.5f, 144);
            Harness hl (48000.0, 1024, false, true, true);
            const auto lr = nullTest (hl, longSig, nullptr, randomBlocks (2048, 145));
            audit ("Q6 null test 3 min stereo noise: max |out - in| = " + hexOf (lr.maxDiff) + " over " + juce::String (lr.total) + " samples");
            check (lr.maxDiff == 0.0f, "null test 3 min: bit-identical");

            // FOLLOW on (by design not neutral: it rotates on kick hits)
            Harness hf (48000.0, 512, true, true, true);
            hf.set (param::trackAlignFollow, true);
            hf.p->prepareToPlay (48000.0, 512);
            const auto fr = nullTest (hf, stereo, &scSig, fixedBlocks (512));
            audit ("Q6 FOLLOW on (changes the phase by design on detected hits): max |out - in| = " + juce::String (fr.maxDiff, 6));
        }

        // ---- realtime vs offline: strong corrections, different block sizes must give the same output
        {
            const int n = 6 * 48000;
            const auto in = makeNoise (2, n, 0.4f, 151);
            const auto sc = makeNoise (2, n, 0.4f, 152);
            auto render = [&] (const std::function<int()>& blocks)
            {
                Harness h (48000.0, 4096, true, true, true);
                setStrongCorrection (*h.p);
                return h.run (in, &sc, blocks);
            };
            const auto ref = render (fixedBlocks (512));
            float worst = 0.0f;
            juce::String r;
            for (int mode = 0; mode < 3; ++mode)
            {
                const auto o = render (mode == 0 ? fixedBlocks (64) : mode == 1 ? fixedBlocks (4096) : randomBlocks (4096, 153));
                float d = 0.0f;
                for (size_t c = 0; c < 2; ++c) for (size_t i = 0; i < o[c].size(); ++i) d = std::max (d, std::abs (o[c][i] - ref[c][i]));
                worst = std::max (worst, d);
                r << (mode == 0 ? " 64: " : mode == 1 ? " 4096: " : " random: ") << hexOf (d);
            }
            audit ("realtime (512) vs other block sizes / offline-like large blocks, strong correction, max |diff|:" + r);
        }
    }

    void testAB()
    {
        section ("A/B settings");
        MoonPhaseAudioProcessor p;
        auto value = [&] (const char* id) { return p.getState().getRawParameterValue (id)->load() > 0.5f; };
        auto set = [&] (const char* id, bool v) { p.getState().getParameter (id)->setValueNotifyingHost (v ? 1.0f : 0.0f); };

        check (! p.isSlotB(), "starts on A");
        set (param::trackAlignOn, true);
        p.toggleAB();
        check (p.isSlotB() && value (param::trackAlignOn), "B starts as a copy of A");
        set (param::trackAlignOn, false);
        p.toggleAB();
        check (! p.isSlotB() && value (param::trackAlignOn), "back to A restores A");
        p.toggleAB();
        check (p.isSlotB() && ! value (param::trackAlignOn), "B keeps its own settings");

        set (param::bypass, true);
        p.toggleAB();
        check (value (param::bypass), "A/B does not change BYPASS (monitoring control)");

        juce::MemoryBlock state;
        p.getStateInformation (state);
        MoonPhaseAudioProcessor q;
        q.setStateInformation (state.getData(), (int) state.getSize());
        check (! q.isSlotB(), "A/B slot restored");
        q.toggleAB();
        check (! q.getState().getRawParameterValue (param::trackAlignOn)->load(), "restored slot B settings");
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    // Optional first argument: folder for editor snapshots.
    const auto snapshotDir = argc > 1 ? juce::File (juce::String (argv[1]))
                                      : juce::File::getCurrentWorkingDirectory().getChildFile ("snapshots");

    std::cout << "MOON PHASE tests - stages 1-9\n";

    testDiagnostics();
    testNeutralResidue();
    testAudit();
    testLayouts();
    testLatency();
    testAlignment();
    testTransparency();
    testBlockSizes();
    testOffBlocksDoNoWork();
    testStatuses();
    testNoFlicker();
    testClickFree();
    testStateRestore();
    testAudioFlow();
    testEditor (snapshotDir);
    testAnalysisKnownDelays();
    testAnalysisPolarity();
    testAnalysisKickBass();
    testAnalysisRefusals();
    testAnalysisInPlugin (snapshotDir);
    testAB();
    testCorrectionAccuracy();
    testCorrectionFrequencyResponse();
    testCorrectionClickFree();
    testApplyAndVerify (snapshotDir);
    testRotation();
    testStereoAnalysis();
    testStereoInPlugin (snapshotDir);
    testStereoCorrectionDsp();
    testStereoOptimizer();
    testStereoEndToEnd();
    testValidation();
    testSmoothCorrection();
    testSwitching();
    testFollow();
    testAdvisor();

    std::cout << "\n" << (checks - failures) << " / " << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
