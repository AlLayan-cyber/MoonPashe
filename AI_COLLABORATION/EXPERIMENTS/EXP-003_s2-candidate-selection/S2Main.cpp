// EXP-003 MoonPhaseS2 - research bench for the S-2 study (S2.h). The plugin code (source/) is not changed.
//
//   MoonPhaseS2 selftest <outDir>                                   checks of the new analyzer on synthetic signals
//   MoonPhaseS2 run <inputDir> <outDir> <rendersDir> [--case name] [--step s]
//
// Reuses the EXP-002 bench (Bench.h, Criteria.h, GroupPrototype.h) read-only. Helper functions below
// (Stereo, renderThrough, makePlugin, loadWav, writeWav) are copies of the EXP-002 ValidateMain.cpp ones.
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Parameters.h"
#include "Criteria.h"
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <iomanip>
#include "GroupPrototype.h"
#include "S2.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <shellapi.h>
#endif

using namespace vb;
namespace param = moonphase::param;

struct Stereo { Vec l, r; };

static std::string num (double v, int d = 4)
{
    if (std::isnan (v)) return "nan";
    if (std::isinf (v)) return v > 0 ? "inf" : "-inf";
    std::ostringstream o; o.setf (std::ios::fixed); o.precision (d); o << v; return o.str();
}

static Stereo renderThrough (juce::AudioProcessor& p, const Stereo& in, const Stereo* sc)
{
    const long n = (long) in.l.size();
    const int lat = p.getLatencySamples();
    const long total = n + lat;
    Stereo out { Vec ((size_t) n, 0.0), Vec ((size_t) n, 0.0) };
    juce::MidiBuffer midi;
    const int chans = std::max (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
    for (long pos = 0; pos < total; pos += 512)
    {
        const int len = (int) std::min (512L, total - pos);
        juce::AudioBuffer<float> b (chans, len);
        b.clear();
        for (int i = 0; i < len; ++i)
        {
            const long src = pos + i;
            if (src < n)
            {
                b.setSample (0, i, (float) in.l[(size_t) src]); b.setSample (1, i, (float) in.r[(size_t) src]);
                if (sc != nullptr && chans >= 4) { b.setSample (2, i, (float) sc->l[(size_t) src]); b.setSample (3, i, (float) sc->r[(size_t) src]); }
            }
        }
        p.processBlock (b, midi);
        for (int i = 0; i < len; ++i)
        {
            const long dst = pos + i - lat;
            if (dst >= 0 && dst < n) { out.l[(size_t) dst] = b.getSample (0, i); out.r[(size_t) dst] = b.getSample (1, i); }
        }
    }
    return out;
}

static void setPlain (MoonPhaseAudioProcessor& p, const juce::String& id, float v)
{
    auto* prm = p.getState().getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

// the plugin with TRACK ALIGN on, FOLLOW off, STEREO off and the given static correction
static Stereo renderCorrection (const Stereo& bass, const Stereo& kick, double sr, double delayMs, bool invert, double rotDeg, double rotHz, float* appliedDelay = nullptr)
{
    auto p = std::make_unique<MoonPhaseAudioProcessor>();
    setPlain (*p, param::trackAlignOn, 1.0f); setPlain (*p, param::stereoOn, 0.0f); setPlain (*p, param::trackAlignFollow, 0.0f); setPlain (*p, param::bypass, 0.0f);
    setPlain (*p, param::trackAlignDelay, (float) delayMs); setPlain (*p, param::trackAlignInvert, invert ? 1.0f : 0.0f);
    setPlain (*p, param::trackAlignRotation, (float) rotDeg); setPlain (*p, param::trackAlignRotationHz, (float) rotHz);
    if (appliedDelay) *appliedDelay = p->getState().getRawParameterValue (param::trackAlignDelay)->load();
    p->prepareToPlay (sr, 512);
    return renderThrough (*p, bass, &kick);
}

static Stereo loadWav (const juce::File& f, double& sr)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
    if (rd == nullptr) throw std::runtime_error ("cannot read " + f.getFullPathName().toStdString());
    sr = rd->sampleRate;
    juce::AudioBuffer<float> b ((int) rd->numChannels, (int) rd->lengthInSamples);
    rd->read (&b, 0, (int) rd->lengthInSamples, 0, true, true);
    Stereo s { Vec ((size_t) b.getNumSamples()), Vec ((size_t) b.getNumSamples()) };
    for (int i = 0; i < b.getNumSamples(); ++i)
    { s.l[(size_t) i] = b.getSample (0, i); s.r[(size_t) i] = b.getSample (std::min (1, b.getNumChannels() - 1), i); }
    return s;
}

static void writeWav (const juce::File& f, const Stereo& s, double sr)
{
    f.getParentDirectory().createDirectory(); f.deleteFile();
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (32)
                                         .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (w == nullptr) throw std::runtime_error ("cannot write " + f.getFullPathName().toStdString());
    juce::AudioBuffer<float> b (2, (int) s.l.size());
    for (size_t i = 0; i < s.l.size(); ++i) { b.setSample (0, (int) i, (float) s.l[i]); b.setSample (1, (int) i, (float) s.r[i]); }
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

static Vec mono (const Stereo& s) { Vec m (s.l.size()); for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5 * (s.l[i] + s.r[i]); return m; }

static juce::String argU (char** argv, int i)
{
#if JUCE_WINDOWS
    int n = 0;
    if (auto** w = CommandLineToArgvW (GetCommandLineW(), &n); w != nullptr && i < n)
        return juce::String (w[i]);
#endif
    return juce::String::fromUTF8 (argv[i]);
}

// bench model of a candidate applied to the whole bass (mono): sign * AP_r(b)(t - s)
static Vec modelBass (const proto::Pair& P, const proto::Cand& c, const Vec& b)
{
    const Vec x = c.r == 0 ? b : proto::allpass (b, P.rotA[(size_t) c.r]);
    Vec y (x.size(), 0.0);
    for (long i = 0; i < (long) x.size(); ++i) { const long j = i - c.s; if (j >= 0 && j < (long) x.size()) y[(size_t) i] = c.sign * x[(size_t) j]; }
    return y;
}

static double relErrDb (const Vec& a, const Vec& ref, long from, long to)
{
    double e = 0, r = 0;
    for (long i = std::max (0L, from); i < std::min ((long) a.size(), to); ++i) { e += (a[(size_t) i] - ref[(size_t) i]) * (a[(size_t) i] - ref[(size_t) i]); r += ref[(size_t) i] * ref[(size_t) i]; }
    return db10 (e / r);
}

//==============================================================================
// Self-check on synthetic signals with known answers
struct Check { std::string id, what, expected, measured; bool pass; };
static std::vector<Check> checks;
static void check (const std::string& id, const std::string& what, const std::string& expected, const std::string& measured, bool pass)
{
    checks.push_back ({ id, what, expected, measured, pass });
    std::cout << (pass ? "PASS " : "FAIL ") << id << " " << what << ": expected " << expected << ", measured " << measured << std::endl;
}

// kick: 1 kHz click (2 ms) + 55 Hz decaying burst; bass: 55 / 41 Hz decaying notes starting at the hits (+ optional delay)
static void synth (double sr, double seconds, double bassDelayMs, Vec& kick, Vec& bass, double bassAttackMs = 0.0)
{
    const long n = (long) (seconds * sr);
    kick.assign ((size_t) n, 0.0); bass.assign ((size_t) n, 0.0);
    std::mt19937 rng (7);
    std::normal_distribution<double> nd (0.0, 1.0);
    for (int h = 0; h * 0.5 + 0.25 < seconds - 0.4; ++h)
    {
        const long o = (long) ((0.25 + 0.5 * h) * sr);
        const double f = (h % 3 == 2) ? 41.2 : 55.0;
        for (long i = 0; i < (long) (0.30 * sr) && o + i < n; ++i)
        {
            const double t = i / sr;
            kick[(size_t) (o + i)] += 0.6 * std::exp (-t / 0.06) * std::sin (2 * PI * 58.0 * t) + (t < 0.002 ? 0.3 * nd (rng) : 0.0);
        }
        const long ob = o + (long) std::lround (bassDelayMs * 0.001 * sr);
        for (long i = 0; i < (long) (0.45 * sr); ++i)
        {
            if (ob + i < 0 || ob + i >= n) continue;
            const double t = i / sr, ramp = bassAttackMs > 0 ? std::min (1.0, t / (bassAttackMs * 0.001)) : 1.0;
            bass[(size_t) (ob + i)] += 0.5 * ramp * std::exp (-t / 0.25) * std::sin (2 * PI * f * t + 0.3);
        }
    }
}

static int runSelfTest (const std::string& out)
{
    const double sr = 48000.0;
    // S1: attack figure on a linear 5 ms ramp (10-90 % of a linear ramp = 4 ms)
    {
        std::vector<double> env ((size_t) (0.05 * sr), 1.0);
        for (long i = 0; i < (long) (0.005 * sr); ++i) env[(size_t) i] = (double) i / (0.005 * sr);
        const double a = s2::attackMs (env, sr);
        check ("S1", "attack (10-90 %) of a linear 5 ms ramp, ms", "4.00 +- 0.05", num (a, 3), std::abs (a - 4.0) <= 0.05);
    }
    // S2..S5 on a synthetic pair, bass delayed by +5 ms against the reference
    Vec k, b, bref;
    synth (sr, 6.0, 5.0, k, b); synth (sr, 6.0, 0.0, k, bref);
    const auto P = proto::build (k, b, sr);
    const auto M = s2::build (P, &bref);
    std::vector<size_t> all; for (size_t h = 0; h < P.onset.size(); ++h) all.push_back (h);
    {
        double worst = 0;
        for (size_t h = 0; h < P.onset.size(); ++h) for (int f = 1; f < s2::nFig; ++f) worst = std::max (worst, std::abs (M.delta (h, 0, (s2::Fig) f)));
        check ("S2", "all deltas of candidate 0 (no correction)", "0 exactly", num (worst, 9), worst == 0.0);
    }
    {
        size_t best = 0; double bd = 1e9;
        for (size_t c = 0; c < M.cands.size(); ++c) { const double d = M.restorationDb (c, all); if (d < bd) { bd = d; best = c; } }
        const auto& c = M.cands[best];
        const bool ok = c.r == 0 && c.sign > 0 && std::abs (M.candDelayMs (best) + 5.0) <= 0.01;
        check ("S3", "known answer: candidate closest to the reference for bass +5 ms", "-5.00 ms / rot 0 / norm", M.candStr (best) + " (" + num (bd, 1) + " dB)", ok);
    }
    {
        // S4/S5 signals: kick = tiny 2 ms click (no LF part, so the LF sum is the bass alone and the full-band
        // envelope is dominated by the bass); bass = 55 Hz Hann-windowed burst of 40 ms starting 40 ms after the hit
        // (fully inside [o - 10, o + 150] ms for shifts of +-5 ms), or a 55 Hz tone with a 10 ms linear ramp vs an instant start.
        auto clickKick = [&] (Vec& kk)
        {
            kk.assign ((size_t) (6.0 * sr), 0.0);
            std::mt19937 rng (3); std::normal_distribution<double> nd (0, 1);
            for (int h = 0; h < 10; ++h) { const long o = (long) ((0.25 + 0.5 * h) * sr); for (long i = 0; i < (long) (0.002 * sr); ++i) kk[(size_t) (o + i)] = 0.002 * nd (rng); }
        };
        auto bassAt = [&] (Vec& bb, double startMs, double lenMs, double rampMs, bool hann)
        {
            bb.assign ((size_t) (6.0 * sr), 0.0);
            for (int h = 0; h < 10; ++h)
            {
                const long o = (long) ((0.25 + 0.5 * h) * sr) + (long) std::lround (startMs * 0.001 * sr), L = (long) std::lround (lenMs * 0.001 * sr);
                for (long i = 0; i < L; ++i)
                {
                    const double t = i / sr, w = hann ? 0.5 - 0.5 * std::cos (2 * PI * i / (L - 1)) : (rampMs > 0 ? std::min (1.0, t / (rampMs * 0.001)) : 1.0);
                    bb[(size_t) (o + i)] += 0.5 * w * std::sin (2 * PI * 55.0 * t);
                }
            }
        };
        Vec k2, b2; clickKick (k2); bassAt (b2, 40.0, 40.0, 0.0, true);
        const auto P2 = proto::build (k2, b2, sr);
        const auto M2 = s2::build (P2, nullptr);
        size_t cm2 = 0;
        for (size_t c = 0; c < M2.cands.size(); ++c) if (M2.cands[c].r == 0 && M2.cands[c].sign > 0 && M2.cands[c].s == -96) cm2 = c;
        Vec dc; for (size_t h = 0; h < P2.onset.size(); ++h) if (P2.valid[h]) dc.push_back (M2.delta (h, cm2, s2::fCentroid));
        const double md = median (dc);
        check ("S4", "centroid shift of a -2 ms candidate, LF sum = a 40 ms bass burst inside the window, ms", "-2.00 +- 0.05", num (md, 3), cm2 != 0 && std::abs (md + 2.0) <= 0.05);

        Vec bf, bs; bassAt (bf, 0.0, 300.0, 0.0, false); bassAt (bs, 0.0, 300.0, 10.0, false);
        const auto Pf = proto::build (k2, bf, sr); const auto Ps = proto::build (k2, bs, sr);
        const auto Mf = s2::build (Pf, nullptr); const auto Ms = s2::build (Ps, nullptr);
        Vec af, as; for (size_t h = 0; h < Pf.onset.size(); ++h) { af.push_back (Mf.fig[h][0][s2::fAttack]); as.push_back (Ms.fig[h][0][s2::fAttack]); }
        check ("S5", "attack: bass with a 10 ms ramp vs instant bass (kick click negligible), median ms", "ramp >= instant + 5 ms", num (median (af), 2) + " -> " + num (median (as), 2), median (as) >= median (af) + 5.0);
        // S5b: documents the regime switch of the attack figure (EXP-002 definition): with a strong kick click the envelope
        // peak can be the click (short attack) or the LF sum (long attack). Recorded, not a pass/fail on quality.
        Vec ka, bi, br; synth (sr, 6.0, 0.0, ka, bi, 0.0); synth (sr, 6.0, 0.0, ka, br, 10.0);
        const auto Pi = proto::build (ka, bi, sr); const auto Pr = proto::build (ka, br, sr);
        const auto Mi = s2::build (Pi, nullptr); const auto Mr = s2::build (Pr, nullptr);
        Vec ai, ar; for (size_t h = 0; h < Pi.onset.size(); ++h) { ai.push_back (Mi.fig[h][0][s2::fAttack]); ar.push_back (Mr.fig[h][0][s2::fAttack]); }
        check ("S5b", "INFO attack with a strong kick click: instant bass -> ramped bass, median ms", "recorded (regime switch possible)", num (median (ai), 2) + " -> " + num (median (ar), 2), true);
    }
    {
        // S6: structural identities - S-2 with only the LF weight == BASELINE; HYBRID with no limits == BASELINE
        const auto S = s2::scope (M, all);
        const auto dB = s2::decideBaseline (M, S);
        s2::Weights w; w.punch = w.click = w.attack = w.centroid = 0.0; w.name = "lf_only";
        const auto dS = s2::decideS2 (M, S, all, w);
        s2::Limits L; L.click = L.punch = L.attack = L.centroid = 1e9; L.name = "none";
        const auto dH = s2::decideHybrid (M, S, L);
        check ("S6a", "S-2 with LF weight only picks the BASELINE candidate", M.candStr (dB.pick), M.candStr (dS.pick), dS.pick == dB.pick);
        check ("S6b", "HYBRID without limits picks the BASELINE candidate", M.candStr (dB.pick), M.candStr (dH.pick), dH.pick == dB.pick);
        check ("S6c", "BASELINE on bass +5 ms restores the reference (restoration dB)", "< -10 dB", num (M.restorationDb (dB.applied, all), 1) + " (" + M.candStr (dB.applied) + ", " + dB.verdict + ")", M.restorationDb (dB.applied, all) < -10.0);
    }
    {
        // S7: determinism
        const auto M3 = s2::build (P, &bref);
        bool same = true;
        for (size_t h = 0; h < M.fig.size() && same; ++h) for (size_t c = 0; c < M.cands.size() && same; ++c) same = M.fig[h][c] == M3.fig[h][c];
        check ("S7", "two builds give identical figures", "identical", same ? "identical" : "different", same);
    }
    {
        // S8: the plugin render of a candidate equals the bench model (sign convention of DELAY, polarity, rotation and its centre)
        const Stereo bs { b, b }, ks { k, k };
        for (auto cc : { proto::Cand { 0, 144, 1 }, proto::Cand { 4, -96, -1 }, proto::Cand { 9, 480, 1 } })
        {
            float applied = 0;
            const auto out = renderCorrection (bs, ks, sr, cc.s * 1000.0 / sr, cc.sign < 0, cc.r * P.rotStep, P.fc, &applied);
            const Vec model = bandpass (modelBass (P, cc, b), sr, 20.0, 150.0), plug = bandpass (mono (out), sr, 20.0, 150.0);
            const double e = relErrDb (plug, model, (long) (0.5 * sr), (long) (5.5 * sr));
            std::ostringstream id; id << "S8 " << cc.s * 1000.0 / sr << " ms / rot " << cc.r * 15 << " / " << (cc.sign < 0 ? "inv" : "norm");
            check (id.str(), "plugin render vs bench model, 20-150 Hz, relative error dB", "< -40 dB", num (e, 1) + " (delay param " + num (applied, 3) + " ms)", e < -40.0);
        }
    }
    std::ofstream f (out + "/selftest_s2.csv");
    f << "id,check,expected,measured,pass\n";
    int fails = 0;
    for (const auto& c : checks) { f << c.id << ",\"" << c.what << "\",\"" << c.expected << "\",\"" << c.measured << "\"," << (c.pass ? "yes" : "no") << "\n"; if (! c.pass) ++fails; }
    std::cout << "TOTAL " << checks.size() << " checks, " << fails << " failed" << std::endl;
    return fails == 0 ? 0 : 1;
}

//==============================================================================
struct CaseDef { std::string name, group, ref, answer; };
static const std::vector<CaseDef> kCases {
    { "k3b_clean",        "K3b",    "k3b_gen/bass0_trim.wav",    "owner's reference: no change (blind series preferred bass -4 ms 7 of 9)" },
    { "k3b_inv",          "K3b",    "k3b_gen/bass0_trim.wav",    "invert back" },
    { "k3b_early5",       "K3b",    "k3b_gen/bass0_trim.wav",    "bass +5 ms" },
    { "k3b_late5",        "K3b",    "k3b_gen/bass0_trim.wav",    "bass -5 ms" },
    { "s808_clean",       "808",    "s808_src/bass 808 -0ms.wav", "owner's reference: no change" },
    { "s808_bass_m11",    "808",    "s808_src/bass 808 -0ms.wav", "bass +11 ms (back to the reference)" },
    { "moon_kick_bass",   "MOON",   "",                           "unknown (bass deliberately shifted to antiphase by the owner)" },
    { "bruhti_kick_bass", "BRUHTI", "",                           "unknown (note-dependent conflict)" },
};

static int runCases (const juce::File& inDir, const std::string& out, const juce::File& renders, const std::string& only, double step)
{
    juce::File (juce::String::fromUTF8 (out.c_str())).createDirectory();
    const bool first = ! juce::File (juce::String::fromUTF8 ((out + "/decisions.csv").c_str())).existsAsFile();
    std::ofstream dec (out + "/decisions.csv", std::ios::app), met (out + "/metrics.csv", std::ios::app), spr (out + "/spread.csv", std::ios::app),
                  ren (out + "/renders.csv", std::ios::app), kn (out + "/known.csv", std::ios::app);
    if (first)
    {
        dec << "case,group,scope,window_start_s,hits_in_scope,strategy,variant,verdict,picked,applied,applied_delay_ms,applied_inverted,applied_rotation_deg,centre_hz,"
               "scope_lf_dB,scope_punch_dB,scope_click_dB,scope_attack_ms,scope_centroid_ms,scope_early_pp,scope_shape,score,admissible,"
               "song_lf_dB,song_punch_dB,song_click_dB,song_attack_ms,song_centroid_ms,song_early_pp,song_shape,song_notes_better,song_notes_worse,song_conflict,"
               "song_share_hits_lf_worse,song_share_hits_attack_worse,song_share_hits_click_worse,restoration_dB,plugin_status,plugin_delay_ms,plugin_invert,plugin_rotation_deg,plugin_rotation_hz\n";
        met << "case,candidate,hit,onset_s,note,valid,lf_dB,punch_dB,click_dB,attack_ms,centroid_ms,early_pp,shape,attack_abs_ms,centroid_abs_ms\n";
        spr << "case,strategy,variant,windows,distinct_applied,refusals,results,delay_min_ms,delay_max_ms,inverted_windows,median_pairwise_effect_dB,share_pairs_effect_below_m20dB,share_windows_same_as_whole\n";
        ren << "case,strategy,candidate,verdict,delay_param_ms,inverted,rotation_deg,centre_hz,plugin_vs_model_lf_err_dB,file\n";
        kn << "case,answer,oracle_candidate,oracle_restoration_dB,uncorrected_restoration_dB\n";
    }
    const auto weights = s2::weightVariants(); const auto limits = s2::limitVariants();
    for (const auto& cd : kCases)
    {
        if (! only.empty() && cd.name != only) continue;
        const auto dir = inDir.getChildFile (juce::String::fromUTF8 (cd.name.c_str()));
        std::map<std::string, std::string> files;
        juce::StringArray lines; lines.addLines (dir.getChildFile ("case.txt").loadFileAsString());
        for (auto& l : lines) if (l.contains ("=") && ! l.startsWith ("#")) files[l.upToFirstOccurrenceOf ("=", false, false).trim().toStdString()] = l.fromFirstOccurrenceOf ("=", false, false).trim().toStdString();
        double sr = 0, sr2 = 0, sr3 = 0;
        const auto K = loadWav (dir.getChildFile (juce::String::fromUTF8 (files["kick"].c_str())), sr), B = loadWav (dir.getChildFile (juce::String::fromUTF8 (files["bass"].c_str())), sr2);
        const Vec k = mono (K), b = mono (B);
        Vec ref; if (! cd.ref.empty()) { const auto R = loadWav (inDir.getChildFile (juce::String::fromUTF8 (cd.ref.c_str())), sr3); ref = mono (R); ref.resize (b.size(), 0.0); }
        std::cout << cd.name << ": " << num (k.size() / sr, 1) << " s, building..." << std::endl;
        const auto P = proto::build (k, b, sr);
        const auto M = s2::build (P, ref.empty() ? nullptr : &ref);
        std::vector<size_t> all; for (size_t h = 0; h < P.onset.size(); ++h) all.push_back (h);
        const double dur = k.size() / sr;

        moonphase::TrackAlignAnalysisSettings st; st.sampleRate = sr; st.minDelayMs = -moonphase::config::lookaheadMs; st.maxDelayMs = moonphase::config::maxPositiveDelayMs;
        auto pluginOn = [&] (long a, long len)
        {
            std::vector<float> mm ((size_t) len), sc ((size_t) len);
            for (long i = 0; i < len; ++i) { mm[(size_t) i] = (float) b[(size_t) (a + i)]; sc[(size_t) i] = (float) k[(size_t) (a + i)]; }
            return moonphase::analyzeTrackAlign (mm.data(), sc.data(), (int) len, st);
        };
        std::vector<std::pair<std::string, std::pair<double, double>>> scopes;
        for (double t = 0.0; t + 5.0 <= dur + 1e-9; t += step) scopes.push_back ({ "window", { t, t + 5.0 } });
        scopes.push_back ({ "whole", { 0.0, dur + 1.0 } });

        std::set<size_t> used { 0 };
        std::map<std::string, std::vector<size_t>> appliedBy;       // strategy|variant -> applied per window
        std::map<std::string, size_t> wholeBy;
        std::map<std::string, std::string> wholeVerdict;
        const auto songBase = s2::aggregate (M, 0, all, true);
        for (auto& [kind, rg] : scopes)
        {
            std::vector<size_t> hs; for (size_t h = 0; h < P.onset.size(); ++h) if (P.onsetS[h] >= rg.first && P.onsetS[h] < rg.second) hs.push_back (h);
            const auto S = s2::scope (M, hs);
            std::vector<s2::Decision> ds;
            ds.push_back (s2::decideBaseline (M, S));
            for (const auto& w : weights) ds.push_back (s2::decideS2 (M, S, hs, w));
            for (const auto& L : limits) ds.push_back (s2::decideHybrid (M, S, L));
            const long a = (long) (rg.first * sr), len = kind == "whole" ? (long) k.size() : std::min ((long) (5.0 * sr), (long) k.size() - a);
            const auto pr = pluginOn (a, len);
            const std::string pcols = moonphase::config::lookaheadMs > 0 ? (std::string ("")) : "";
            auto statusName = [] (moonphase::AnalysisStatus s)
            {
                using A = moonphase::AnalysisStatus;
                switch (s) { case A::Result: return "Result"; case A::AlreadyAligned: return "AlreadyAligned"; case A::NoStableSolution: return "NoStableSolution";
                             case A::NoSafeImprovement: return "NoSafeImprovement"; case A::NoKickTransients: return "NoKickTransients"; case A::MainTooLow: return "MainTooLow";
                             case A::SidechainSilent: return "SidechainSilent"; default: return "other"; }
            };
            const std::string plug = std::string (statusName (pr.status)) + "," + num (pr.delayMs, 3) + "," + (pr.invert ? "1" : "0") + "," + num (pr.rotationDeg, 0) + "," + num (pr.rotationHz, 2);
            for (const auto& d : ds)
            {
                used.insert (d.applied);
                const auto& sa = S.agg[d.applied];
                const auto song = s2::aggregate (M, d.applied, all, true);
                int nb = 0, nw = 0;
                for (auto& [nn, v] : song.note) { if (v[0] > 0.5) ++nb; if (v[0] < -0.5) ++nw; }
                int lw = 0, aw = 0, cw = 0, nv = 0;
                for (size_t h : all) if (P.valid[h]) { ++nv; if (M.delta (h, d.applied, s2::fLf) < -0.5) ++lw; if (M.delta (h, d.applied, s2::fAttack) > 1.0) ++aw; if (M.delta (h, d.applied, s2::fClick) < -0.5) ++cw; }
                const std::string key = d.strategy + "|" + d.variant;
                if (kind == "window") appliedBy[key].push_back (d.applied); else { wholeBy[key] = d.applied; wholeVerdict[key] = d.verdict; }
                const auto& ac = M.cands[d.applied];
                dec << cd.name << "," << cd.group << "," << kind << "," << num (rg.first, 2) << "," << hs.size() << "," << d.strategy << "," << d.variant << "," << d.verdict << ","
                    << M.candStr (d.pick) << "," << M.candStr (d.applied) << "," << num (M.candDelayMs (d.applied), 3) << "," << (ac.sign < 0 ? 1 : 0) << "," << num (M.candRotDeg (d.applied), 0) << "," << num (P.fc, 2) << ","
                    << num (sa.G, 3) << "," << num (sa.punch, 3) << "," << num (sa.click, 3) << "," << num (sa.attack, 3) << "," << num (sa.centroid, 3) << "," << num (sa.early, 2) << "," << num (sa.shape, 4) << ","
                    << num (d.score, 3) << "," << d.admissible << ","
                    << num (song.G, 3) << "," << num (song.punch, 3) << "," << num (song.click, 3) << "," << num (song.attack, 3) << "," << num (song.centroid, 3) << "," << num (song.early, 2) << "," << num (song.shape, 4) << ","
                    << nb << "," << nw << "," << (nb > 0 && nw > 0 ? 1 : 0) << "," << num (nv ? (double) lw / nv : NaN, 3) << "," << num (nv ? (double) aw / nv : NaN, 3) << "," << num (nv ? (double) cw / nv : NaN, 3) << ","
                    << num (M.restorationDb (d.applied, all), 2) << "," << plug << "\n";
            }
            std::cout << "  " << kind << " " << num (rg.first, 1) << " s: " << hs.size() << " hits" << std::endl;
        }
        (void) songBase;
        // per-hit metrics of every applied candidate
        for (size_t c : used)
            for (size_t h = 0; h < P.onset.size(); ++h)
                met << cd.name << ",\"" << M.candStr (c) << "\"," << h << "," << num (P.onsetS[h], 4) << "," << P.note[h] << "," << (int) P.valid[h] << ","
                    << num (M.delta (h, c, s2::fLf), 3) << "," << num (M.delta (h, c, s2::fPunch), 3) << "," << num (M.delta (h, c, s2::fClick), 3) << ","
                    << num (M.delta (h, c, s2::fAttack), 3) << "," << num (M.delta (h, c, s2::fCentroid), 3) << "," << num (M.delta (h, c, s2::fEarly), 2) << "," << num (M.delta (h, c, s2::fShape), 4) << ","
                    << num (M.fig[h][c][s2::fAttack], 3) << "," << num (M.fig[h][c][s2::fCentroid], 3) << "\n";
        // spread of decisions over the windows (effect distance between the corrected basses, whole song)
        std::map<std::pair<size_t, size_t>, double> dist;
        auto D = [&] (size_t x, size_t y) { if (x == y) return -std::numeric_limits<double>::infinity(); auto kk = std::make_pair (std::min (x, y), std::max (x, y));
                                             auto it = dist.find (kk); if (it != dist.end()) return it->second; return dist[kk] = M.effectDistanceDb (kk.first, kk.second, all); };
        for (auto& [key, v] : appliedBy)
        {
            std::set<size_t> distinct (v.begin(), v.end());
            int ref0 = 0, inv = 0; double dmin = 1e9, dmax = -1e9;
            for (size_t c : v) { if (c == 0) ++ref0; if (M.cands[c].sign < 0) ++inv; dmin = std::min (dmin, M.candDelayMs (c)); dmax = std::max (dmax, M.candDelayMs (c)); }
            Vec pd; int below = 0, pairs = 0;
            for (size_t i = 0; i < v.size(); ++i) for (size_t j = i + 1; j < v.size(); ++j) { const double x = D (v[i], v[j]); pd.push_back (std::isinf (x) ? -200.0 : x); ++pairs; if (x < -20.0) ++below; }
            int same = 0; for (size_t c : v) if (c == wholeBy[key] || D (c, wholeBy[key]) < -20.0) ++same;
            const auto bar = key.find ('|');
            spr << cd.name << "," << key.substr (0, bar) << "," << key.substr (bar + 1) << "," << v.size() << "," << distinct.size() << "," << ref0 << "," << (v.size() - (size_t) ref0) << ","
                << num (dmin, 2) << "," << num (dmax, 2) << "," << inv << "," << num (pd.empty() ? NaN : median (pd), 2) << "," << num (pairs ? (double) below / pairs : NaN, 3) << "," << num (v.empty() ? NaN : (double) same / v.size(), 3) << "\n";
        }
        if (M.hasRef)
        {
            size_t best = 0; double bd = 1e9;
            for (size_t c = 0; c < M.cands.size(); ++c) { const double x = M.restorationDb (c, all); if (x < bd) { bd = x; best = c; } }
            kn << cd.name << ",\"" << cd.answer << "\",\"" << M.candStr (best) << "\"," << num (bd, 2) << "," << num (M.restorationDb (0, all), 2) << "\n";
        }
        // renders of the whole-file decisions (default variants) through the plugin, for listening
        const juce::File cdir = renders.getChildFile (juce::String::fromUTF8 (cd.name.c_str()));
        std::map<size_t, std::string> done;
        for (const std::string key : { "BASELINE|default", "S2|default", "HYBRID|default" })
        {
            const size_t c = wholeBy[key]; const auto& cc = M.cands[c];
            const std::string strat = key.substr (0, key.find ('|'));
            const auto fname = "mix_" + strat + ".wav";
            float applied = 0;
            const auto out = renderCorrection (B, K, sr, M.candDelayMs (c), cc.sign < 0, M.candRotDeg (c), P.fc, &applied);
            const Vec model = bandpass (modelBass (P, cc, b), sr, 20.0, 150.0), plug = bandpass (mono (out), sr, 20.0, 150.0);
            const double e = relErrDb (plug, model, (long) (0.5 * sr), (long) k.size() - (long) (0.5 * sr));
            const Stereo mix { add (K.l, out.l), add (K.r, out.r) };
            writeWav (cdir.getChildFile (fname), mix, sr);
            const Vec mm = mono (mix);
            writeWav (cdir.getChildFile ("mix_" + strat + "_mono.wav"), Stereo { mm, mm }, sr);
            ren << cd.name << "," << strat << ",\"" << M.candStr (c) << "\"," << wholeVerdict[key] << "," << num (applied, 3) << "," << (cc.sign < 0 ? 1 : 0) << "," << num (M.candRotDeg (c), 0) << ","
                << num (P.fc, 2) << "," << num (e, 1) << "," << fname << "\n";
        }
        dec.flush(); met.flush(); spr.flush(); ren.flush(); kn.flush();
    }
    return 0;
}

static int realMain (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    if (argc < 3) { std::cout << "usage: MoonPhaseS2 selftest <outDir> | run <inputDir> <outDir> <rendersDir> [--case name] [--step s]\n"; return 2; }
    const std::string mode = argv[1];
    if (mode == "selftest") { juce::File (juce::String::fromUTF8 (argv[2])).createDirectory(); return runSelfTest (argv[2]); }
    if (mode == "run" && argc >= 5)
    {
        std::string only; double step = 0.5;
        for (int i = 5; i < argc; ++i)
        {
            if (std::string (argv[i]) == "--case" && i + 1 < argc) only = argv[++i];
            else if (std::string (argv[i]) == "--step" && i + 1 < argc) step = std::atof (argv[++i]);
        }
        return runCases (juce::File (argU (argv, 2)), argv[3], juce::File (argU (argv, 4)), only, step);
    }
    std::cout << "unknown mode\n"; return 2;
}

int main (int argc, char** argv)
{
    try { return realMain (argc, argv); }
    catch (const std::exception& e) { std::cout << "ERROR: " << e.what() << "\n"; return 4; }
}
