// EXP-002 MoonPhaseValidate
//
//   MoonPhaseValidate selftest <outDir> [--save-signals]   bench self-check on synthetic signals with known answers
//   MoonPhaseValidate mutants  <outDir>                    the self-check must FAIL for each deliberately broken estimator
//   MoonPhaseValidate run      <inputDir> <outDir>         real-audio protocol (PROTOCOL.md); not to be run before the bench review
//
// The self-check verifies the MEASURING INSTRUMENT, not MOON PHASE. Synthetic results are never
// reported as evidence of the plugin's quality (BENCH_REPORT.md, "independence").
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Parameters.h"
#include "Criteria.h"

#include <fstream>
#include <iostream>
#include <map>
#include <set>

using namespace vb;
namespace param = moonphase::param;

//==============================================================================
// Result rows
struct Row { std::string suite, id, quantity, unit, truth, measured; double error = NaN, tol = NaN; bool pass = false; std::string note; };
static std::vector<Row> rows;
static std::string g_outDir;
static bool g_saveSignals = false;
static std::ofstream g_signals;

static std::string num (double v, int d = 6)
{
    if (std::isnan (v)) return "nan";
    if (std::isinf (v)) return v > 0 ? "inf" : "-inf";
    std::ostringstream o; o.setf (std::ios::fixed); o.precision (d); o << v; return o.str();
}

static void rec (const std::string& suite, const std::string& id, const std::string& q, const std::string& unit,
                 double truth, double meas, double tol, const std::string& note = {}, bool wrapDeg = false)
{
    double err = meas - truth;
    if (wrapDeg) err = std::remainder (err, 360.0);
    err = std::abs (err);
    if (std::isinf (truth) && std::isinf (meas) && (truth > 0) == (meas > 0)) err = 0.0;
    Row r { suite, id, q, unit, num (truth), num (meas), err, tol, std::isfinite (err) && err <= tol, note };
    rows.push_back (r);
}

static void recCat (const std::string& suite, const std::string& id, const std::string& q, const std::string& truth,
                    const std::string& meas, const std::string& note = {})
{
    rows.push_back ({ suite, id, q, "-", truth, meas, truth == meas ? 0.0 : 1.0, 0.0, truth == meas, note });
}

static void saveSignal (const std::string& name, const Vec& x, double sr, const std::string& params)
{
    if (g_signals.is_open())
        g_signals << name << "," << sha256Signal (x) << "," << x.size() << "," << sr << ",\"" << params << "\"\n";
    if (! g_saveSignals) return;
    juce::File f (juce::String (g_outDir) + "/signals/" + name + ".wav");
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
    juce::WavAudioFormat wav;
    auto opts = juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (32)
                    .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    auto w = wav.createWriterFor (os, opts);
    if (w == nullptr) return;
    juce::AudioBuffer<float> b (1, (int) x.size());
    for (size_t i = 0; i < x.size(); ++i) b.setSample (0, (int) i, (float) x[i]);
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

//==============================================================================
// Synthetic "music" for the bench: kick pattern + bass line (bench-only models and seeds).
struct Pair { Vec kick, bass; std::vector<long> onsets; };
static Pair makePair (double sr, double seconds, unsigned seed, double kickClick = 0.4, double bassAmp = 0.25)
{
    const size_t n = (size_t) (seconds * sr);
    Pair p;
    p.kick.assign (n, 0.0);
    p.onsets = gen::onsets (n, sr, 0.30, 0.50, 3.0, seed);
    gen::KickSpec k; k.click = kickClick;
    std::mt19937_64 rng (seed * 7 + 1);
    std::uniform_real_distribution<double> lev (-6.0, 0.0);
    for (size_t i = 0; i < p.onsets.size(); ++i)
        gen::addKick (p.kick, sr, p.onsets[i], 0.5 * std::pow (10.0, lev (rng) / 20.0), k, seed + (unsigned) i);
    std::vector<std::pair<long, double>> notes;
    const double scale[] = { 41.2, 43.65, 49.0, 55.0, 61.74, 65.41 };
    std::uniform_int_distribution<int> pick (0, 5);
    for (size_t i = 0; i < p.onsets.size(); i += 2)
        notes.push_back ({ p.onsets[i] - (long) (0.02 * sr), scale[pick (rng)] });
    if (notes.empty() || notes[0].first > 0) notes.insert (notes.begin(), { 0L, 41.2 });
    notes[0].first = std::max (0L, notes[0].first);
    p.bass = gen::bass (n, sr, notes, bassAmp);
    return p;
}

//==============================================================================
// Suite D: delay estimator
static void suiteDelay (double sr)
{
    const std::string S = "D";
    const auto noise = gen::white ((size_t) (4.0 * sr), 0.1, 1001);
    saveSignal ("D_white_seed1001", noise, sr, "white rms 0.1, 4 s");
    const double tolBroad = 0.1;      // samples
    for (double d : { 0.0, 1.0, -1.0, 0.5, -0.5, 0.001, 0.999, 13.37, -0.005 * sr - 0.25, 0.010 * sr - 0.1 })
        for (bool inv : { false, true })
        {
            auto y = ref::delay (noise, d, sr);
            if (inv) y = scale (y, -1.0);
            const auto e = estimateDelay (noise, y, sr, 12.0);
            const std::string id = "white d=" + num (d, 3) + (inv ? " inv" : "");
            rec (S, id, "delay", "samples", d, e.delaySamples, tolBroad);
            recCat (S, id, "polarity", inv ? "inverted" : "normal", e.inverted ? "inverted" : "normal");
            recCat (S, id, "status", "ok", statusName (e.status));
        }
    // LF music (kick+bass mix), band 20-300 Hz
    const auto p = makePair (sr, 12.0, 2002);
    const auto mix = add (p.kick, p.bass);
    saveSignal ("D_mix_seed2002", mix, sr, "kick+bass 12 s");
    for (double ms : { 0.0, 0.3, -2.1, 4.7, 9.5 })
        for (bool inv : { false, true })
        {
            auto y = ref::delay (mix, ms * 0.001 * sr, sr);
            if (inv) y = scale (y, -1.0);
            const auto e = estimateDelay (mix, y, sr, 12.0, 20.0, 300.0);
            const std::string id = "LF mix d=" + num (ms, 2) + " ms" + (inv ? " inv" : "");
            rec (S, id, "delay", "ms", ms, e.delaySamples / sr * 1000.0, 0.02);
            recCat (S, id, "polarity", inv ? "inverted" : "normal", e.inverted ? "inverted" : "normal");
        }
    // noise on the output (SNR 10 dB)
    for (unsigned seed = 0; seed < 5; ++seed)
    {
        auto y = add (ref::delay (noise, 7.25, sr), gen::white (noise.size(), 0.1 * 0.316, 3000 + seed));
        const auto e = estimateDelay (noise, y, sr, 12.0);
        rec (S, "white SNR10 d=7.25 seed " + std::to_string (3000 + seed), "delay", "samples", 7.25, e.delaySamples, 0.25);
    }
    // edge / fail cases: the estimator must SAY it cannot answer
    {
        const auto e = estimateDelay (noise, ref::delay (noise, 0.015 * sr, sr), sr, 10.0);
        recCat (S, "beyond range (15 ms, max 10)", "status", "out_of_range", statusName (e.status));
        const auto z = Vec (noise.size(), 0.0);
        recCat (S, "silent output", "status", "silent", statusName (estimateDelay (noise, z, sr, 10.0).status));
        recCat (S, "silent input", "status", "silent", statusName (estimateDelay (z, noise, sr, 10.0).status));
        const auto s = gen::sine ((size_t) (4.0 * sr), sr, 55.0, 0.3);
        const auto es = estimateDelay (s, ref::delay (s, 0.003 * sr, sr), sr, 25.0, 20.0, 300.0);
        recCat (S, "pure 55 Hz sine, 3 ms (period 18.2 ms)", "status", "ambiguous", statusName (es.status),
                "peak ratio " + num (es.peakRatio, 3));
    }
}

// Suite P: per-band phase; suite F: frequency of the -90 deg point
static void suitePhaseFreq (double sr)
{
    const auto x = gen::white ((size_t) (12.0 * sr), 0.1, 4004);
    saveSignal ("P_white_seed4004", x, sr, "white rms 0.1, 12 s");
    const auto bands = thirdOctaves (31.5, 315.0);
    for (double th : { 0.0, 30.0, 90.0, -90.0, 179.0, -179.0, 180.0 })
    {
        const auto y = ref::rotate (x, th * PI / 180.0, sr);
        const auto ph = bandPhases (welch (x, y, sr), bands);
        double worst = 0.0, worstFc = 0.0, meas = 0.0;
        for (const auto& b : ph) { const double e = std::abs (std::remainder (b.deg - th, 360.0)); if (e >= worst) { worst = e; worstFc = b.fc; meas = b.deg; } }
        rec ("P", "rotation " + num (th, 0) + " deg, worst band " + num (worstFc, 1) + " Hz", "phase", "deg", th, meas, 0.5, {}, true);
    }
    for (unsigned seed = 0; seed < 3; ++seed)
    {
        const double th = 60.0;
        auto y = add (ref::rotate (x, th * PI / 180.0, sr), gen::white (x.size(), 0.01, 5000 + seed));   // SNR 20 dB
        const auto ph = bandPhases (welch (x, y, sr), bands);
        double worst = 0.0, meas = th, coh = 1.0;
        for (const auto& b : ph) { const double e = std::abs (std::remainder (b.deg - th, 360.0)); if (e >= worst) { worst = e; meas = b.deg; coh = b.coherence; } }
        rec ("P", "rotation 60 deg + noise SNR 20 dB seed " + std::to_string (5000 + seed), "phase", "deg", th, meas, 3.0,
             "coherence " + num (coh, 3), true);
    }
    for (double fc : { 30.0, 47.3, 100.0, 250.0, 1000.0 })
    {
        const auto y = ref::allpass1 (x, fc, sr);
        const double f = frequencyAtPhase (welch (x, y, sr), -90.0, 10.0, 0.45 * sr);
        rec ("F", "1st-order all-pass fc " + num (fc, 1) + " Hz", "frequency", "Hz", fc, f, 0.005 * fc);
    }
}

// Suite L: levels
static void suiteLevels (double sr)
{
    const size_t n = (size_t) (12.0 * sr);
    const auto bands = thirdOctaves (20.0, 16000.0);
    // sines at band centres, each with its own level
    Vec x (n, 0.0); std::vector<double> amps;
    for (size_t i = 0; i < bands.size(); ++i)
    {
        const double a = std::pow (10.0, (-6.0 - 3.0 * (double) (i % 19)) / 20.0);
        amps.push_back (a);
        const auto s = gen::sine (n, sr, bands[i].fc, a, 0.3 * (double) i);
        for (size_t k = 0; k < n; ++k) x[k] += s[k];
    }
    saveSignal ("L_sines", x, sr, "one sine per third-octave centre");
    const auto w = welch (x, x, sr);
    const auto lev = bandLevelsDb (w, bands);
    for (size_t i = 0; i < bands.size(); ++i)
        rec ("L", "sine " + num (bands[i].fc, 1) + " Hz", "band level", "dB", db20 (amps[i] / std::sqrt (2.0)), lev[i], 0.02);
    // white noise: statistical tolerance 3 sigma
    for (unsigned seed : { 6001u, 6002u, 6003u })
    {
        const double rms = 0.05;
        const auto z = gen::white (n, rms, seed);
        const auto wz = welch (z, z, sr);
        for (const auto& b : thirdOctaves (25.0, 16000.0))
        {
            const bool pick = std::abs (b.fc - 24.8) < 1.0 || std::abs (b.fc - 99.2) < 1.0 || std::abs (b.fc - 1000.0) < 1.0 || std::abs (b.fc - 8063.0) < 5.0;
            if (! pick) continue;
            const auto s = bandSums (wz, b.lo, b.hi);
            const double truth = db10 (rms * rms * (double) s.bins * wz.binHz() / (0.5 * sr));
            const double sigma = std::sqrt (1.5 * 1.05 / ((double) s.bins * (double) wz.frames));
            rec ("L", "white seed " + std::to_string (seed) + " band " + num (b.fc, 0) + " Hz", "band level", "dB", truth, db10 (s.xx),
                 4.343 * 3.0 * sigma, "3 sigma, " + std::to_string (s.bins) + " bins x " + std::to_string (wz.frames) + " frames");
        }
    }
    // v1.1: is the noise-level estimator unbiased, and is the 3-sigma tolerance formula realistic?
    // 100 seeds; bias must be <= max(0.05 dB, 3 sd / sqrt(100)); measured sd <= 1.2 x formula sigma.
    {
        const double rms = 0.05;
        const std::vector<double> centres { 24.8, 99.2, 1000.0 };
        std::vector<Vec> errs (centres.size());
        std::vector<double> sigmaTh (centres.size());
        for (unsigned seed = 0; seed < 100; ++seed)
        {
            const auto z = gen::white (n, rms, 20000 + seed);
            const auto wz = welch (z, z, sr);
            for (size_t c = 0; c < centres.size(); ++c)
                for (const auto& b : thirdOctaves (20.0, 2000.0))
                    if (std::abs (b.fc - centres[c]) < 1.0)
                    {
                        const auto s = bandSums (wz, b.lo, b.hi);
                        errs[c].push_back (db10 (s.xx) - db10 (rms * rms * (double) s.bins * wz.binHz() / (0.5 * sr)));
                        sigmaTh[c] = 4.343 * std::sqrt (1.5 * 1.05 / ((double) s.bins * (double) wz.frames));
                    }
        }
        for (size_t c = 0; c < centres.size(); ++c)
        {
            double mean = 0.0, var = 0.0;
            for (double e : errs[c]) mean += e;
            mean /= (double) errs[c].size();
            for (double e : errs[c]) var += (e - mean) * (e - mean);
            const double sd = std::sqrt (var / (double) (errs[c].size() - 1));
            rec ("L", "white 100 seeds band " + num (centres[c], 0) + " Hz", "mean bias", "dB", 0.0, mean,
                 std::max (0.05, 3.0 * sd / 10.0), "sd " + num (sd, 3) + " dB");
            rec ("L", "white 100 seeds band " + num (centres[c], 0) + " Hz", "sd vs 1.2 x formula sigma", "dB", 0.0, sd,
                 1.2 * sigmaTh[c], "formula sigma " + num (sigmaTh[c], 3) + " dB");
        }
    }
    // known change: bell +1.5 dB at 63 Hz measured through M4 on sines at 40 / 63 / 100 Hz
    {
        Vec b0 (n, 0.0);
        for (double f : { 40.0, 63.0, 100.0, 200.0 }) { const auto s = gen::sine (n, sr, f, 0.1); for (size_t k = 0; k < n; ++k) b0[k] += s[k]; }
        const auto b1 = ref::bellZeroPhase (b0, sr, 63.0, 1.5, 1.0);
        const auto wb = welch (b0, b1, sr);
        const auto tb = thirdOctaves (20.0, 250.0);
        const auto lb = bandLevelsDb (wb, tb, false), la = bandLevelsDb (wb, tb, true);
        for (double f : { 40.0, 63.0, 100.0, 200.0 })
            for (size_t i = 0; i < tb.size(); ++i)
                if (f >= tb[i].lo && f < tb[i].hi)
                {
                    const double o = std::log2 (f / 63.0) / 0.5;
                    const double truth = 1.5 * std::exp (-0.5 * o * o * 4.0);
                    rec ("L", "bell +1.5 dB @63, sine " + num (f, 0) + " Hz", "level change", "dB", truth, la[i] - lb[i], 0.02);
                }
    }
    // v2 (v1 mutant band_edge survived): band edges against the NOMINAL definition fc * 2^(+-1/6).
    // A sine 3 % inside an edge must be counted in the band, a sine 3 % outside must not.
    for (double fcNom : { 125.0, 1000.0, 4000.0 })
    {
        const double lo = fcNom * std::pow (2.0, -1.0 / 6.0), hi = fcNom * std::pow (2.0, 1.0 / 6.0);
        for (const auto& b : thirdOctaves (100.0, 5000.0))
        {
            if (std::abs (b.fc / fcNom - 1.0) > 0.02) continue;
            for (auto [f, inside] : { std::pair<double, bool> { lo * 1.03, true }, { lo * 0.97, false }, { hi * 0.97, true }, { hi * 1.03, false } })
            {
                const auto s = gen::sine (n, sr, f, 0.1);
                const auto l = bandLevelsDb (welch (s, s, sr), { b })[0];
                const double full = db20 (0.1 / std::sqrt (2.0));
                recCat ("L", "band " + num (fcNom, 0) + " Hz: sine at " + num (f, 1) + " Hz (" + (inside ? "inside" : "outside") + " nominal edge by 3 %)",
                        "counted in band", inside ? "yes" : "no", l > full - 1.0 ? "yes" : (l < full - 20.0 ? "no" : "partly (" + num (l - full, 1) + " dB)"));
            }
        }
    }
    // edges: digital silence and full scale
    {
        const auto z = Vec (n, 0.0);
        const auto l = bandLevelsDb (welch (z, z, sr), thirdOctaves (63.0, 63.0));
        recCat ("L", "digital silence", "band level", "-inf", std::isinf (l[0]) && l[0] < 0 ? "-inf" : num (l[0]));
        const auto s = gen::sine (n, sr, 1000.0 * std::pow (2.0, 0.0), 1.0);
        const auto lf = bandLevelsDb (welch (s, s, sr), thirdOctaves (1000.0, 1000.0));
        rec ("L", "full-scale sine 1 kHz", "band level", "dB", db20 (1.0 / std::sqrt (2.0)), lf[0], 0.02);
    }
}

// Suite I: summation index (analytic truth)
static void suiteIndex (double sr)
{
    const size_t n = (size_t) (6.0 * sr);
    const std::vector<char> all (n, 1);
    for (double a2 : { 1.0, 0.5 })
        for (double phi : { 0.0, 60.0, 90.0, 120.0, 179.0, 180.0 })
        {
            const auto k = gen::sine (n, sr, 60.0, 0.3), b = gen::sine (n, sr, 60.0, 0.3 * a2, phi * PI / 180.0);
            const double c = std::cos (phi * PI / 180.0);
            const double truthLin = (1.0 + a2 * a2 + 2.0 * a2 * c) / (1.0 + a2 * a2);
            const double truth = truthLin < 1e-8 ? -80.0 : db10 (truthLin);
            const auto kb = bandpass (k, sr, 20.0, 150.0), bb = bandpass (b, sr, 20.0, 150.0);
            double meas = summationIndexDb (kb, bb, all, 1);
            if (meas < -80.0) meas = -80.0;
            rec ("I", "60 Hz sines a2=" + num (a2, 1) + " phi=" + num (phi, 0), "index", "dB", truth, meas, 0.05,
                 truthLin < 1e-8 ? "both clamped at -80 dB" : "");
        }
    // v2 (v1 mutant index_nowindow survived): aggregated hit-window and between-hits index vs truth
    // from the clean components over the generator's windows (no detection, no filtering)
    for (unsigned seed : { 7101u, 7102u })
    {
        const auto p = makePair (sr, 12.0, seed, 0.0);
        const auto m = pairMetrics (p.kick, p.bass, p.bass, sr);
        std::vector<char> mask (p.kick.size(), 0);
        for (long on : p.onsets)
            for (long i = on - (long) (0.010 * sr); i < on + (long) (0.150 * sr); ++i)
                if (i >= 0 && i < (long) mask.size()) mask[(size_t) i] = 1;
        double hs = 0, hk = 0, hb = 0, bs = 0, bk = 0, bb = 0;
        for (size_t i = 0; i < mask.size(); ++i)
        {
            const double k = p.kick[i], b = p.bass[i], s = k + b;
            if (mask[i]) { hs += s * s; hk += k * k; hb += b * b; } else { bs += s * s; bk += k * k; bb += b * b; }
        }
        rec ("I", "seed " + std::to_string (seed) + " hit windows (all hits)", "index", "dB", db10 (hs / (hk + hb)), m.idxHitBefore, 0.1,
             "truth: unfiltered components, generator windows");
        rec ("I", "seed " + std::to_string (seed) + " between hits", "index", "dB", db10 (bs / (bk + bb)), m.idxBetweenBefore, 0.1,
             "truth: unfiltered components, generator windows");
    }
    // per-hit index through detection + band filter vs. truth from the clean components over true windows
    for (unsigned seed : { 7001u, 7002u })
    {
        const auto p = makePair (sr, 12.0, seed, 0.0);
        const auto bassShifted = ref::delay (p.bass, 0.004 * sr, sr);
        saveSignal ("I_pair_kick_" + std::to_string (seed), p.kick, sr, "makePair seed, click 0");
        const auto m = pairMetrics (p.kick, p.bass, bassShifted, sr);
        recCat ("I", "seed " + std::to_string (seed), "hit count", std::to_string (p.onsets.size()), std::to_string (m.hits));
        const size_t nh = std::min ((size_t) m.hits, p.onsets.size());
        double worst = 0.0, wt = 0.0, wm = 0.0;
        for (size_t h = 0; h < nh; ++h)
        {
            double ss = 0, kk = 0, bb = 0;
            for (long i = p.onsets[h] - (long) (0.010 * sr); i < p.onsets[h] + (long) (0.150 * sr); ++i)
            {
                if (i < 0 || i >= (long) p.kick.size()) continue;
                const double s = p.kick[(size_t) i] + p.bass[(size_t) i];
                ss += s * s; kk += p.kick[(size_t) i] * p.kick[(size_t) i]; bb += p.bass[(size_t) i] * p.bass[(size_t) i];
            }
            const double truth = db10 (ss / (kk + bb));
            const double e = std::abs (m.perHitBefore[h] - truth);
            if (e >= worst) { worst = e; wt = truth; wm = m.perHitBefore[h]; }
        }
        rec ("I", "seed " + std::to_string (seed) + " worst hit", "per-hit index", "dB", wt, wm, 0.1,
             "truth: unfiltered components over generator windows; measured: detected onsets + 20-150 Hz filter");
    }
}

// Suite O: onsets; suite A: transient figures; suite T: local timing shift
static void suiteTransients (double sr)
{
    for (unsigned seed : { 8001u, 8002u, 8003u })
        for (double click : { 0.0, 0.5 })
        {
            const auto p = makePair (sr, 12.0, seed, click);
            const auto hits = detectHits (p.kick, sr);
            const std::string id = "seed " + std::to_string (seed) + (click > 0 ? " click" : " no click");
            recCat ("O", id, "hit count", std::to_string (p.onsets.size()), std::to_string (hits.size()));
            double worst = 0.0, wt = 0.0, wm = 0.0;
            for (size_t i = 0; i < std::min (hits.size(), p.onsets.size()); ++i)
            {
                const double e = std::abs ((double) (hits[i].onset - p.onsets[i])) / sr * 1000.0;
                if (e >= worst) { worst = e; wt = p.onsets[i] / sr * 1000.0; wm = hits[i].onset / sr * 1000.0; }
            }
            rec ("O", id + " worst onset", "onset", "ms", wt, wm, 1.0);
        }
    // edges: no kick, hits 100 ms apart, a hit at the very start, a hit cut by the end, level steps around -30 dB
    {
        const size_t n = (size_t) (4.0 * sr);
        gen::KickSpec k;
        rows.push_back ({ "O", "bass stem fed to the detector (info)", "hit count", "-", "-", std::to_string (detectHits (makePair (sr, 4.0, 8100).bass, sr).size()),
                          NaN, NaN, true, "dev1 expected 0; contract: the detector runs on the KICK stem - note onsets of other instruments are onsets too (limitation L-3)" });
        Vec x (n, 0.0);
        gen::addKick (x, sr, (long) (1.0 * sr), 0.5, k, 1); gen::addKick (x, sr, (long) (1.1 * sr), 0.5, k, 2);
        recCat ("O", "two hits 100 ms apart", "hit count", "2", std::to_string (detectHits (x, sr).size()));
        Vec y (n, 0.0); gen::addKick (y, sr, 0, 0.5, k, 3); gen::addKick (y, sr, n - (long) (0.1 * sr), 0.5, k, 4);
        recCat ("O", "hit at sample 0 + hit cut by the end", "hit count", "2", std::to_string (detectHits (y, sr).size()));
        for (double rel : { -29.0, -31.0 })
        {
            Vec z (n, 0.0); gen::addKick (z, sr, (long) (0.5 * sr), 0.5, k, 5); gen::addKick (z, sr, (long) (2.0 * sr), 0.5 * std::pow (10.0, rel / 20.0), k, 6);
            recCat ("O", "second hit at " + num (rel, 0) + " dB (threshold -30)", "hit count", rel > -30.0 ? "2" : "1", std::to_string (detectHits (z, sr).size()));
        }
    }
    // attack time on a 1 kHz carrier with a linear ramp T: 10-90 % = 0.8 T
    for (double T : { 2.0, 5.0, 10.0 })
    {
        const size_t n = (size_t) (1.0 * sr);
        Vec x (n, 0.0);
        const long on = (long) (0.2 * sr), L = (long) (T * 0.001 * sr);
        for (long i = on; i < on + (long) (0.3 * sr); ++i)
        {
            const double g = i - on < L ? (double) (i - on) / (double) L : 1.0;
            x[(size_t) i] = 0.5 * g * std::sin (2.0 * PI * 1000.0 * (double) (i - on) / sr);
        }
        const auto f = hitFigures (x, { { on, on + L, 0.5 } }, sr);
        rec ("A", "linear ramp " + num (T, 0) + " ms", "attack 10-90%", "ms", 0.8 * T, f[0].attackMs, 0.2);
    }
    {
        const size_t n = (size_t) (1.0 * sr);
        const long on = (long) (0.2 * sr);
        Vec x (n, 0.0);
        for (long i = on; i < on + (long) (0.1 * sr); ++i) x[(size_t) i] = 0.4 * std::sin (2.0 * PI * 1000.0 * (double) (i - on) / sr);
        // pre-signal: 5 ms burst of 1 kHz at amplitude 0.01 starting 15 ms before the onset
        for (long i = on - (long) (0.015 * sr); i < on - (long) (0.010 * sr); ++i) x[(size_t) i] = 0.01 * std::sin (2.0 * PI * 1000.0 * (double) i / sr);
        const auto f = hitFigures (x, { { on, on, 0.4 } }, sr);
        rec ("A", "1 kHz sine 0.4", "peak", "dB", db20 (0.4), f[0].peakDb, 0.02);
        rec ("A", "1 kHz sine, 50 ms window", "crest factor", "dB", db20 (std::sqrt (2.0)), f[0].crestDb, 0.02);
        rec ("A", "pre-burst 5 ms of 0.01 amplitude", "pre energy", "dB", db10 (0.01 * 0.01 / 2.0 * 0.005 * sr), f[0].preDb, 0.05);
    }
    // local timing shift of the sum inside hit windows
    const auto p = makePair (sr, 6.0, 8200);
    const auto s = add (p.kick, p.bass);
    for (double ms : { 0.0, 0.1, -0.37, 1.0 })
    {
        const auto s2 = ref::delay (s, ms * 0.001 * sr, sr);
        const long a = p.onsets[2] - (long) (0.010 * sr), b = p.onsets[2] + (long) (0.150 * sr);
        rec ("T", "sum shifted " + num (ms, 2) + " ms", "local shift", "ms", ms, localShiftSamples (s, s2, a, b, (long) (0.002 * sr)) / sr * 1000.0, 0.02);
    }
}

// Suite C: clicks
static void suiteClicks (double sr)
{
    const auto p = makePair (sr, 6.0, 9001, 0.4);
    const double hfRms = 1.0e-4;                   // -80 dBFS white floor (hi-hat-like air)
    const auto base = add (add (p.kick, p.bass), gen::white (p.kick.size(), hfRms, 9002));
    saveSignal ("C_base", base, sr, "kick+bass+white -80 dBFS");
    recCat ("C", "clean vs itself", "new clicks", "0", std::to_string (newClicks (base, base, sr).size()));
    // the same material shifted by 3 ms (as TRACK ALIGN would) - after removing the shift: no clicks
    {
        const auto sh = ref::delay (base, std::round (0.003 * sr), sr);
        const auto e = estimateDelay (base, sh, sr, 40.0);
        recCat ("C", "3 ms shifted copy, shift removed", "new clicks", "0",
                std::to_string (newClicks (ref::delay (base, std::round (e.delaySamples), sr), sh, sr).size()));
        recCat ("C", "3 ms shifted copy, shift NOT removed (shows why it must be)", "new clicks", ">0",
                newClicks (base, sh, sr).empty() ? "0" : ">0", "expected failure mode of a naive comparison");
    }
    // v2.2 (found on real audio): material with HF transients moved by a FRACTIONAL shift, compared through
    // pairMetrics (which removes the estimated shift) -> no new clicks expected
    {
        Vec hf = base;
        std::mt19937_64 rng (9003);
        std::uniform_real_distribution<double> u (-1.0, 1.0);
        // short (0.3 ms) broadband transients every 50 ms, levels stepping 0.5 dB through +18 ... +34 dB re the
        // HF floor rms, so that some of them sit right at the detector threshold (on real audio the false
        // clicks came from transients close to the threshold)
        size_t q = 0;
        for (long on = (long) (0.1 * sr); on < (long) hf.size() - (long) (0.01 * sr); on += (long) (0.05 * sr))
        {
            const double amp = hfRms * std::pow (10.0, (18.0 + 0.5 * (double) (q++ % 33)) / 20.0);
            for (long i = on; i < on + (long) (0.0003 * sr); ++i) hf[(size_t) i] += amp * u (rng);
        }
        const auto moved = ref::delay (hf, -0.0061817 * sr, sr);       // -296.72 samples, like the real case
        const auto m = pairMetrics (p.kick, hf, moved, sr);
        recCat ("C", "HF transients moved by a fractional shift (-6.1817 ms), via pairMetrics", "new clicks", "0", std::to_string (m.newClicks),
                "v2.1 rounded the shift to whole samples and reported false clicks on real audio");
    }
    for (double relDb : { 50.0, 40.0, 30.0, 20.0 })
    {
        auto x = base;
        const std::vector<long> pos { (long) (0.77 * sr), (long) (2.31 * sr), (long) (4.05 * sr) };
        for (long q : pos) x[(size_t) q] += hfRms * std::pow (10.0, relDb / 20.0);
        const auto c = newClicks (base, x, sr);
        int found = 0;
        for (long q : pos) for (long f : c) if (std::abs (f - q) <= (long) (0.001 * sr)) { ++found; break; }
        const std::string id = "3 single-sample clicks at +" + num (relDb, 0) + " dB re HF rms";
        if (relDb >= 40.0)
        {
            recCat ("C", id, "detected", "3", std::to_string (found));
            recCat ("C", id, "false", "0", std::to_string ((int) c.size() - found));
        }
        else
            rows.push_back ({ "C", id, "detected (grey zone, info)", "-", "-", std::to_string (found) + "/3", NaN, NaN, true, "below the declared +40 dB guarantee" });
    }
}

// Suite S: stereo figures
static void suiteStereo (double sr)
{
    const auto l = bandpass (gen::white ((size_t) (8.0 * sr), 0.1, 9101), sr, 40.0, 4000.0);
    for (double th : { 0.0, 45.0, 90.0, 150.0, 180.0 })
        for (double a : { 1.0, 0.5 })
        {
            const auto r = scale (ref::rotate (l, th * PI / 180.0, sr), a);
            const auto f = stereoFigures (l, r);
            const double c = std::cos (th * PI / 180.0);
            const std::string id = "theta " + num (th, 0) + " a " + num (a, 1);
            rec ("S", id, "ICC", "-", c, f.icc, 0.002);
            const double ml = (1.0 + a * a + 2.0 * a * c) / (2.0 * (1.0 + a * a));
            rec ("S", id, "mono loss", "dB", ml < 1e-9 ? -90.0 : db10 (ml), std::max (f.monoLossDb, -90.0), 0.02, ml < 1e-9 ? "clamped -90" : "");
            const double wid = (1.0 + a * a - 2.0 * a * c) / (1.0 + a * a + 2.0 * a * c);
            if (wid > 1e-9 && wid < 1e9) rec ("S", id, "width S/M", "dB", db10 (wid), f.widthDb, 0.02);
            rec ("S", id, "balance R/L", "dB", db20 (a), f.balanceDb, 0.02);
        }
    const auto f = stereoFigures (l, Vec (l.size(), 0.0));
    recCat ("S", "right channel silent", "ICC", "nan", std::isnan (f.icc) ? "nan" : num (f.icc));
}

//==============================================================================
// Suite V: verdict rules. (1) logic at the thresholds with fabricated metrics,
// (2) end-to-end on fabricated renders with KNOWN degradations (fail cases).
static PairMetrics neutralMetrics()
{
    PairMetrics m;
    m.hits = 10; m.idxHitBefore = -3.0; m.idxHitAfter = -3.0; m.idxBetweenBefore = 0.0; m.idxBetweenAfter = 0.0;
    m.bandFc = { 40, 50, 63 }; m.bandHitDelta = { 0, 0, 0 }; m.bandBetweenDelta = { 0, 0, 0 }; m.bassDelta = { 0, 0, 0 };
    m.peakDropDb = 0; m.attackSlowerMs = 0; m.preRiseDb = 0; m.maxHfDelta = 0; m.newClicks = 0;
    m.perHitBefore.assign (10, -3.0); m.perHitAfter.assign (10, -3.0);
    return m;
}

static void suiteVerdictLogic()
{
    const auto& t = thr();
    const double e = 0.01;
    auto check = [] (const std::string& id, const PairMetrics& m, const std::string& want)
    { recCat ("V", id, "verdict", want, judgePair (m).result); };
    { auto m = neutralMetrics(); check ("identity", m, "no_improvement"); }
    { auto m = neutralMetrics(); m.idxHitAfter = m.idxHitBefore + t.minGainDb + e; check ("gain thr+0.01", m, "improvement"); }
    { auto m = neutralMetrics(); m.idxHitAfter = m.idxHitBefore + t.minGainDb - e; check ("gain thr-0.01", m, "no_improvement"); }
    auto withGain = [&] { auto m = neutralMetrics(); m.idxHitAfter = m.idxHitBefore + 3.0; return m; };
    { auto m = withGain(); m.bandHitDelta[1] = -t.maxBandLossDb - e; check ("band loss (hit) thr+0.01", m, "degraded"); }
    { auto m = withGain(); m.bandHitDelta[1] = -t.maxBandLossDb + e; check ("band loss (hit) thr-0.01", m, "improvement"); }
    { auto m = withGain(); m.bandBetweenDelta[0] = -t.maxBandLossDb - e; check ("band loss (between) thr+0.01", m, "degraded"); }
    { auto m = withGain(); m.bassDelta[2] = t.maxBassTimbreDb + e; check ("bass timbre +thr+0.01", m, "degraded"); }
    { auto m = withGain(); m.bassDelta[2] = -(t.maxBassTimbreDb + e); check ("bass timbre -thr-0.01", m, "degraded"); }
    { auto m = withGain(); m.bassDelta[2] = t.maxBassTimbreDb - e; check ("bass timbre thr-0.01", m, "improvement"); }
    { auto m = withGain(); m.peakDropDb = t.maxPeakDropDb + e; check ("peak drop thr+0.01", m, "degraded"); }
    { auto m = withGain(); m.peakDropDb = t.maxPeakDropDb - e; check ("peak drop thr-0.01", m, "improvement"); }
    { auto m = withGain(); m.attackSlowerMs = t.maxAttackSlowerMs + e; check ("attack slower thr+0.01", m, "degraded"); }
    { auto m = withGain(); m.preRiseDb = t.maxPreRiseDb + e; check ("pre rise thr+0.01", m, "degraded"); }
    { auto m = withGain(); m.maxHfDelta = t.maxHfChangeDb + e; check ("HF change thr+0.01", m, "degraded"); }
    { auto m = withGain(); m.newClicks = 1; check ("one new click", m, "degraded"); }
    { auto m = withGain(); m.bandHitDelta[0] = NaN; m.bassDelta[0] = NaN; check ("bands below floor are not judged", m, "improvement"); }
    // 4.2
    { auto m = neutralMetrics(); recCat ("V", "4.2 identity", "unchanged", "yes", practicallyUnchanged (m) ? "yes" : "no"); }
    { auto m = neutralMetrics(); m.bandHitDelta[0] = t.unchangedM2Db + e; recCat ("V", "4.2 M2 thr+0.01", "unchanged", "no", practicallyUnchanged (m) ? "yes" : "no"); }
    { auto m = neutralMetrics(); m.peakDropDb = -(t.unchangedPeakDb + e); recCat ("V", "4.2 peak rise thr+0.01", "unchanged", "no", practicallyUnchanged (m) ? "yes" : "no"); }
    // 4.3 FOLLOW
    {
        auto m = neutralMetrics();
        m.perHitAfter = m.perHitBefore; m.perHitAfter[0] -= 0.6;                         // 1 of 10 worse: 10 % -> pass
        recCat ("V", "FOLLOW 10 % hits worse", "pass", "yes", judgeFollow (m, nullptr).pass ? "yes" : "no");
        m.perHitAfter[1] -= 0.6;                                                          // 20 % -> fail
        recCat ("V", "FOLLOW 20 % hits worse", "pass", "no", judgeFollow (m, nullptr).pass ? "yes" : "no");
        auto m2 = neutralMetrics(); m2.perHitAfter[3] -= 2.01;
        recCat ("V", "FOLLOW one hit -2.01 dB", "pass", "no", judgeFollow (m2, nullptr).pass ? "yes" : "no");
        auto m3 = neutralMetrics(); m3.idxBetweenAfter += 0.51;
        recCat ("V", "FOLLOW between-hits change 0.51 dB", "pass", "no", judgeFollow (m3, nullptr).pass ? "yes" : "no");
    }
    // M10
    {
        std::string why;
        recCat ("V", "M10 identical", "stable", "yes", stable ({ { true, false, -2.0, 30 }, { true, false, -2.0, 30 }, { true, false, -2.0, 30 } }, why) ? "yes" : "no");
        recCat ("V", "M10 delay spread 0.49", "stable", "yes", stable ({ { true, false, -2.0, 30 }, { true, false, -1.51, 30 }, { true, false, -2.0, 30 } }, why) ? "yes" : "no");
        recCat ("V", "M10 delay spread 0.51", "stable", "no", stable ({ { true, false, -2.0, 30 }, { true, false, -1.49, 30 }, { true, false, -2.0, 30 } }, why) ? "yes" : "no");
        recCat ("V", "M10 polarity differs", "stable", "no", stable ({ { true, false, -2.0, 30 }, { true, true, -2.0, 30 }, { true, false, -2.0, 30 } }, why) ? "yes" : "no");
        recCat ("V", "M10 rotation spread 21", "stable", "no", stable ({ { true, false, -2.0, 30 }, { true, false, -2.0, 51 }, { true, false, -2.0, 40 } }, why) ? "yes" : "no");
    }
}

static void suiteVerdictRenders (double sr)
{
    // ideal pair: bass phase-coherent with the kick body; "conflict": bass inverted and 2 ms late
    const auto p = makePair (sr, 12.0, 9301, 0.4);
    const auto good = p.bass;
    const auto conflict = scale (ref::delay (p.bass, 0.002 * sr, sr), -1.0);
    auto judge = [&] (const Vec& before, const Vec& after) { return judgePair (pairMetrics (p.kick, before, after, sr)); };

    {
        const auto m = pairMetrics (p.kick, good, good, sr);
        recCat ("V", "render: identity on a good pair", "verdict", "no_improvement", judgePair (m).result);
        recCat ("V", "render: identity on a good pair", "4.2 unchanged", "yes", practicallyUnchanged (m) ? "yes" : "no");
        // protocol v1 absolute pre-echo rule (-30 dB re peak) on UNCHANGED material: shows why v1.1 uses the relative rule
        rows.push_back ({ "V", "render: identity, protocol v1 pre-echo rule", "pre energy re peak (info)", "dB", "<= -30 (v1 rule)",
                          num (m.v1PreAbsDb, 2), NaN, NaN, true, m.v1PreAbsDb > -30.0 ? "v1 rule would FAIL unchanged material -> replaced (v1.1)" : "v1 rule passes here" });
        const auto m2 = pairMetrics (p.kick, good, ref::delay (good, 0.00005 * sr, sr), sr);
        recCat ("V", "render: good pair, bass moved 0.05 ms", "4.2 unchanged", "yes", practicallyUnchanged (m2) ? "yes" : "no");
    }
    {
        const auto v = judge (conflict, good);
        std::string why; for (auto& r : v.reasons) why += r + "; ";
        rows.push_back ({ "V", "render: random-phase bass, polarity+2 ms undone (info)", "verdict", "-", "-", v.result, NaN, NaN, true,
                          "dev1 expected improvement, but the generator's bass is NOT phase-aligned to the kick: " + why });
    }
    // known-better pair: the bass contains a phase-coherent copy of the kick body (in phase by construction)
    const auto coherent = add (scale (bandpass (p.kick, sr, 0.0, 120.0), 0.8), scale (p.bass, 0.5));
    const auto cConflict = scale (coherent, -1.0);
    {
        const auto v = judge (cConflict, coherent);
        std::string why; for (auto& r : v.reasons) why += r + "; ";
        recCat ("V", "render: coherent bass, polarity conflict undone", "verdict", "improvement", v.result,
                "OPEN F-1 (criteria, not bench): " + why);
        const auto mm = pairMetrics (p.kick, cConflict, coherent, sr);
        rows.push_back ({ "V", "render: coherent bass, polarity undone - M5b above 200 Hz (info, proposal)", "attack slower / peak drop", "ms / dB", "-",
                          num (mm.attackSlowerHfMs, 2) + " / " + num (mm.peakDropHfDb, 2), NaN, NaN, true, "full-band M5: " + num (mm.attackSlowerMs, 2) + " ms" });
        const auto w = judge (coherent, cConflict);
        recCat ("V", "render: coherent bass made inverted", "verdict", "degraded", w.result);
    }
    recCat ("V", "render: random-phase bass made inverted+2 ms (made worse or not improved)", "verdict", "not improvement",
            judge (good, conflict).result == "improvement" ? "improvement" : "not improvement");
    recCat ("V", "render: fix + bass bell +1.5 dB @63 Hz", "verdict", "degraded", judge (conflict, ref::bellZeroPhase (good, sr, 63.0, 1.5, 1.0)).result);
    {
        auto c = good;
        for (double t : { 1.13, 4.71, 8.22 }) c[(size_t) (t * sr)] += 0.05;
        recCat ("V", "render: fix + 3 clicks", "verdict", "degraded", judge (conflict, c).result);
    }
    recCat ("V", "render: fix + broadband noise -40 dBFS", "verdict", "degraded", judge (conflict, add (good, gen::white (good.size(), 0.01, 9302))).result);
    {
        auto c = good;   // pre-echo: kick body copy 15 ms early at -6 dB, added to the processed bass
        const auto adv = ref::delay (p.kick, -0.015 * sr, sr);
        for (size_t i = 0; i < c.size(); ++i) c[i] += 0.5 * adv[i];
        recCat ("V", "render: fix + pre-echo of the kick 15 ms early", "verdict", "degraded", judge (conflict, c).result);
    }
    // stereo rules
    {
        const auto base = bandpass (gen::white ((size_t) (8.0 * sr), 0.1, 9401), sr, 30.0, 8000.0);
        const auto side = bandpass (gen::white (base.size(), 0.03, 9402), sr, 300.0, 8000.0);       // intended width above 300 Hz
        Vec L = add (base, side), R = add (base, scale (side, -1.0));
        auto lfRot = [&] (const Vec& x, double deg) { const auto lf = bandpass (x, sr, 0.0, 120.0); return add (add (x, scale (lf, -1.0)), ref::rotate (lf, deg * PI / 180.0, sr)); };
        const auto Rbad = lfRot (R, 150.0);                                                        // LF phase problem
        auto sj = [&] (const Vec& a, const Vec& b, const Vec& c, const Vec& d) { return judgeStereo (stereoMetrics (a, b, c, d, sr)).result; };
        recCat ("V", "stereo: LF problem fixed", "verdict", "improved", sj (L, Rbad, L, R));
        recCat ("V", "stereo: LF problem left as is", "verdict", "unchanged", sj (L, Rbad, L, Rbad));
        recCat ("V", "stereo: no problem, untouched", "verdict", "unchanged", sj (L, R, L, R));
        {
            const auto Lc = add (base, scale (side, 0.6)), Rc = add (base, scale (side, -0.6));
            recCat ("V", "stereo: LF fixed but width > 300 Hz narrowed 4.4 dB", "verdict", "degraded", sj (L, Rbad, Lc, Rc));
        }
        {
            const auto mid = bandpass (R, sr, 800.0, 1250.0);
            const auto R2 = add (add (R, scale (mid, -1.0)), ref::rotate (mid, 40.0 * PI / 180.0, sr));
            recCat ("V", "stereo: no problem, 1 kHz band rotated 40 deg (width changes > 1 dB)", "verdict", "degraded", sj (L, R, L, R2),
                    "dev1 expected unnecessary_change; by rule 4.4 a width change > 1 dB above 250 Hz is a degradation");
            const auto L3 = add (add (L, scale (bandpass (L, sr, 800.0, 1250.0), -0.0559)), Vec (L.size(), 0.0));
            const auto R3 = add (R, scale (bandpass (R, sr, 800.0, 1250.0), -0.0559));
            recCat ("V", "stereo: no problem, 1 kHz band -0.5 dB on both channels", "verdict", "unnecessary_change", sj (L, R, L3, R3));
        }
    }
}

//==============================================================================
// Rendering through an AudioProcessor exactly like a host: blocks of 512, sidechain on bus 1,
// output compensated by the reported latency.
struct Stereo { Vec l, r; };

struct FakeProcessor final : juce::AudioProcessor
{
    int latency, extra; bool invert;
    FakeProcessor (int lat, int ex, bool inv)
        : juce::AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                                 .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                                 .withInput ("Sidechain", juce::AudioChannelSet::stereo(), true)),
          latency (lat), extra (ex), invert (inv) {}
    std::vector<std::vector<float>> hist;
    long pos = 0;
    const juce::String getName() const override { return "fake"; }
    void prepareToPlay (double, int) override { setLatencySamples (latency); hist.assign (2, std::vector<float> (1 << 16, 0.0f)); pos = 0; }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        const int d = latency + extra;
        for (int i = 0; i < b.getNumSamples(); ++i, ++pos)
            for (int c = 0; c < 2; ++c)
            {
                hist[(size_t) c][(size_t) (pos & 0xFFFF)] = b.getSample (c, i);
                const float v = hist[(size_t) c][(size_t) ((pos - d) & 0xFFFF)];
                b.setSample (c, i, invert ? -v : v);
            }
    }
    bool isBusesLayoutSupported (const BusesLayout&) const override { return true; }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
};

static Stereo renderThrough (juce::AudioProcessor& p, const Stereo& in, const Stereo* sc, double sr, long from = 0, long count = -1, bool compensate = true)
{
    const long n = (long) in.l.size();
    if (count < 0) count = n - from;
    const int lat = p.getLatencySamples() + (mut ("latency_off") ? 1 : 0);
    const long total = count + (compensate ? lat : 0);
    Stereo out { Vec ((size_t) count, 0.0), Vec ((size_t) count, 0.0) };
    juce::MidiBuffer midi;
    const int chans = std::max (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
    for (long pos = 0; pos < total; pos += 512)
    {
        const int len = (int) std::min (512L, total - pos);
        juce::AudioBuffer<float> b (chans, len);
        b.clear();
        for (int i = 0; i < len; ++i)
        {
            const long src = from + pos + i;
            if (src < from + count && src < n)
            {
                b.setSample (0, i, (float) in.l[(size_t) src]); b.setSample (1, i, (float) in.r[(size_t) src]);
                if (sc != nullptr && chans >= 4) { b.setSample (2, i, (float) sc->l[(size_t) src]); b.setSample (3, i, (float) sc->r[(size_t) src]); }
            }
        }
        p.processBlock (b, midi);
        for (int i = 0; i < len; ++i)
        {
            const long dst = pos + i - (compensate ? lat : 0);
            if (dst >= 0 && dst < count) { out.l[(size_t) dst] = b.getSample (0, i); out.r[(size_t) dst] = b.getSample (1, i); }
        }
    }
    (void) sr;
    return out;
}

struct PluginSetup
{
    bool ta = false, sc = false, follow = false, bypass = false, sidechain = true;
    std::vector<std::pair<juce::String, float>> params;      // plain values
    bool analyseTA = false, analyseSC = false;
    long analysisFrom = 0;
};

struct PluginResult
{
    Stereo out; int latency = 0;
    std::string taStatus = "-", scStatus = "-";
    TaSolution ta; double taRotHz = 0.0;
    double analysisFedSeconds = 0.0;      // v2.4: how much material the analysis actually received
    std::vector<double> scRot;
};

static void setPlain (MoonPhaseAudioProcessor& p, const juce::String& id, float v)
{
    auto* prm = p.getState().getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

static std::unique_ptr<MoonPhaseAudioProcessor> makePlugin (const PluginSetup& s, double sr)
{
    auto p = std::make_unique<MoonPhaseAudioProcessor>();
    auto layout = p->getBusesLayout();
    if (! s.sidechain) layout.inputBuses.getReference (1) = juce::AudioChannelSet::disabled();
    p->setBusesLayout (layout);
    setPlain (*p, param::trackAlignOn, s.ta ? 1.0f : 0.0f);
    setPlain (*p, param::stereoOn, s.sc ? 1.0f : 0.0f);
    setPlain (*p, param::trackAlignFollow, s.follow ? 1.0f : 0.0f);
    setPlain (*p, param::bypass, s.bypass ? 1.0f : 0.0f);
    for (const auto& [id, v] : s.params) setPlain (*p, id, v);
    p->prepareToPlay (sr, 512);
    return p;
}

static std::string taStatusName (moonphase::AnalysisStatus s)
{
    using A = moonphase::AnalysisStatus;
    switch (s)
    {
        case A::Result: return "Result"; case A::AlreadyAligned: return "AlreadyAligned"; case A::NoStableSolution: return "NoStableSolution";
        case A::NoSafeImprovement: return "NoSafeImprovement"; case A::NoKickTransients: return "NoKickTransients";
        case A::SidechainNotConnected: return "SidechainNotConnected"; case A::SidechainSilent: return "SidechainSilent";
        case A::MainTooLow: return "MainTooLow"; case A::Capturing: return "Capturing(unfinished)"; case A::Calculating: return "Calculating";
        case A::WaitingForAudio: return "WaitingForAudio"; case A::Idle: return "Idle"; case A::BlockOff: return "BlockOff";
    }
    return "?";
}
static std::string scStatusName (moonphase::StereoAnalysisStatus s)
{
    using S = moonphase::StereoAnalysisStatus;
    switch (s)
    {
        case S::Corrected: return "Corrected"; case S::NoSafeImprovement: return "NoSafeImprovement"; case S::NoProblems: return "NoProblems";
        case S::ProblemsFound: return "ProblemsFound"; case S::SignalTooLow: return "SignalTooLow"; case S::NeedsStereo: return "NeedsStereo";
        case S::Capturing: return "Capturing(unfinished)"; case S::Calculating: return "Calculating"; case S::WaitingForAudio: return "WaitingForAudio";
        case S::Idle: return "Idle"; case S::BlockOff: return "BlockOff";
    }
    return "?";
}

static PluginResult runPlugin (const PluginSetup& s, const Stereo& main, const Stereo* sc, double sr, bool render = true)
{
    PluginResult r;
    auto p = makePlugin (s, sr);
    if (s.analyseTA || s.analyseSC)
    {
        if (s.analyseTA) p->requestTrackAlignAnalysis();
        if (s.analyseSC) p->requestStereoAnalysis();
        const long len = std::min ((long) main.l.size() - s.analysisFrom, (long) (5.6 * sr));
        renderThrough (*p, main, sc, sr, s.analysisFrom, len, false);
        // v2.4: like a host that keeps playing - while a capture is still running, feed the following
        // material in 0.5 s portions up to the end of the file (v2.3 stopped after 5.6 s and reported
        // "Capturing(unfinished)" when the capture had paused, e.g. 4.96 of 5.0 s on bruhti_kick_tuba)
        long fed = len;
        auto capturing = [&]
        {
            return (s.analyseTA && p->getTrackAlignAnalysis().status == moonphase::AnalysisStatus::Capturing)
                || (s.analyseSC && p->getStereoAnalysis().status == moonphase::StereoAnalysisStatus::Capturing);
        };
        while (capturing() && s.analysisFrom + fed < (long) main.l.size())
        {
            const long more = std::min ((long) (0.5 * sr), (long) main.l.size() - s.analysisFrom - fed);
            renderThrough (*p, main, sc, sr, s.analysisFrom + fed, more, false);
            fed += more;
        }
        r.analysisFedSeconds = (double) fed / sr;
        for (int i = 0; i < 600; ++i)
        {
            p->runPendingAnalysis();
            const auto ta = p->getTrackAlignAnalysis().status;
            const auto st = p->getStereoAnalysis().status;
            const bool busy = (s.analyseTA && (ta == moonphase::AnalysisStatus::Calculating))
                           || (s.analyseSC && (st == moonphase::StereoAnalysisStatus::Calculating));
            if (! busy) break;
            juce::Thread::sleep (10);
        }
        if (s.analyseTA)
        {
            const auto v = p->getTrackAlignAnalysis();
            r.taStatus = taStatusName (v.status);
            if (v.status == moonphase::AnalysisStatus::Capturing || v.status == moonphase::AnalysisStatus::WaitingForAudio)
                r.taStatus += " captured " + num (v.capturedSeconds, 2) + " of " + num (v.totalSeconds, 1) + " s";
            r.ta.valid = v.status == moonphase::AnalysisStatus::Result;
            r.ta.delayMs = v.result.delayMs; r.ta.invert = v.result.invert; r.ta.rotationDeg = v.result.rotationDeg; r.taRotHz = v.result.rotationHz;
            p->applyTrackAlignResult();
        }
        if (s.analyseSC)
        {
            r.scStatus = scStatusName (p->getStereoAnalysis().status);
            p->applyPendingStereoSolution();
            r.scStatus = scStatusName (p->getStereoAnalysis().status);
            for (int b = 0; b < 6; ++b) r.scRot.push_back (p->getState().getRawParameterValue (param::stereoBandRotation (b))->load());
        }
        p->prepareToPlay (sr, 512);      // a fresh pass over the whole file with the applied settings
    }
    r.latency = p->getLatencySamples();
    if (render) r.out = renderThrough (*p, main, sc, sr);
    return r;
}

static double maxAbsDiff (const Stereo& a, const Stereo& b)
{
    double m = 0.0;
    for (size_t i = 0; i < a.l.size(); ++i) m = std::max ({ m, std::abs (a.l[i] - b.l[i]), std::abs (a.r[i] - b.r[i]) });
    return m;
}

static Vec toFloatPrecision (const Vec& x) { Vec y (x); for (auto& v : y) v = (double) (float) v; return y; }

// Suite H: the harness path (fake processor with KNOWN latency/delay) and the real plugin with KNOWN parameters
static void suiteHarness (double sr)
{
    const auto noise = toFloatPrecision (gen::white ((size_t) (3.0 * sr), 0.1, 9501));
    const Stereo in { noise, noise };
    for (int lat : { 0, 1, 511, 512, 513, 4000 })
        for (int ex : { 0, 7 })
            for (bool inv : { false, true })
            {
                FakeProcessor f (lat, ex, inv);
                f.prepareToPlay (sr, 512);
                const auto out = renderThrough (f, in, nullptr, sr);
                const auto e = estimateDelay (in.l, out.l, sr, 5.0);
                const std::string id = "fake latency " + std::to_string (lat) + " extra " + std::to_string (ex) + (inv ? " inv" : "");
                rec ("H", id, "residual delay (estimator)", "samples", ex, e.delaySamples, 0.1,
                     "dev1 used 1e-6 here: below the estimator's own resolution; exactness is checked by the null below");
                {
                    double m = 0.0;
                    for (size_t i = (size_t) ex; i < noise.size(); ++i) m = std::max (m, std::abs (out.l[i] - (inv ? -noise[i - (size_t) ex] : noise[i - (size_t) ex])));
                    rec ("H", id, "null vs input shifted by extra", "abs", 0.0, m, 0.0);
                }
                recCat ("H", id, "polarity", inv ? "inverted" : "normal", e.inverted ? "inverted" : "normal");
            }

    // real plugin: neutral null, and KNOWN manual delay / polarity (truth = the parameter, not the analysis)
    const auto p = makePair (sr, 8.0, 9601);
    const Stereo bass { toFloatPrecision (p.bass), toFloatPrecision (p.bass) }, kick { toFloatPrecision (p.kick), toFloatPrecision (p.kick) };
    const Stereo wn { noise, toFloatPrecision (gen::white (noise.size(), 0.1, 9502)) };
    {
        PluginSetup s; s.ta = true; s.sc = true;
        const auto r = runPlugin (s, wn, &kick, sr);
        rows.push_back ({ "H", "plugin TA+SC on, neutral, white noise", "null max|y-x| (info)", "abs", "0", num (maxAbsDiff (r.out, wn), 12), NaN, NaN, true,
                          "latency " + std::to_string (r.latency) + "; protocol N0 limit 1e-6" });
        rec ("H", "plugin TA+SC on, neutral", "null vs N0 limit", "abs", 0.0, maxAbsDiff (r.out, wn), 1e-6);
        PluginSetup b; b.bypass = true; b.ta = true; b.sc = true;
        rec ("H", "plugin bypass", "null", "abs", 0.0, maxAbsDiff (runPlugin (b, wn, &kick, sr).out, wn), 1e-6);
    }
    for (double ms : { 0.0, 0.5, -3.0, 7.3, 1000.0 * 0.5 / sr, 30.0, -15.0 })
        for (bool inv : { false, true })
        {
            PluginSetup s; s.ta = true; s.params = { { param::trackAlignDelay, (float) ms }, { param::trackAlignInvert, inv ? 1.0f : 0.0f } };
            const auto r = runPlugin (s, wn, &kick, sr);
            const auto e = estimateDelay (wn.l, r.out.l, sr, 40.0);
            const auto* prm = s.params[0].first.toRawUTF8(); (void) prm;
            auto pl = makePlugin (s, sr);
            const double actual = pl->getState().getRawParameterValue (param::trackAlignDelay)->load();     // after parameter snapping
            const std::string id = "plugin manual delay " + num (ms, 4) + " ms" + (inv ? " inv" : "");
            rec ("H", id, "delay (truth = parameter value " + num (actual, 4) + ")", "ms", actual, e.delaySamples / sr * 1000.0, 0.002);
            recCat ("H", id, "polarity", inv ? "inverted" : "normal", e.inverted ? "inverted" : "normal");
        }
    // repeatability: the full analysis -> apply -> render path twice
    {
        PluginSetup s; s.ta = true; s.analyseTA = true;
        const auto conflict = Stereo { toFloatPrecision (scale (ref::delay (p.bass, 0.002 * sr, sr), -1.0)), {} };
        const Stereo c2 { conflict.l, conflict.l };
        const auto a = runPlugin (s, c2, &kick, sr), b = runPlugin (s, c2, &kick, sr);
        recCat ("H", "analysis->apply->render twice", "bit-identical", "yes", fnv1a (a.out.l) == fnv1a (b.out.l) && fnv1a (a.out.r) == fnv1a (b.out.r) ? "yes" : "no",
                "TA status " + a.taStatus + " (smoke test only, not a quality result)");
    }
}

//==============================================================================
#include "SuitesV2.h"
#include <iomanip>
#include "GroupPrototype.h"
#include "DiagData.h"
#include "S13.h"

static void writeRows (const std::string& path)
{
    std::ofstream f (path);
    f << "suite,id,quantity,unit,truth,measured,abs_error,tolerance,pass,note\n";
    for (const auto& r : rows)
        f << r.suite << ",\"" << r.id << "\",\"" << r.quantity << "\"," << r.unit << "," << r.truth << "," << r.measured << ","
          << num (r.error, 9) << "," << num (r.tol, 9) << "," << (r.pass ? "PASS" : "FAIL") << ",\"" << r.note << "\"\n";
}

static std::string g_only;      // --only <suites>: development aid; final runs always run everything
static int runSelfTest (double sr, bool quiet)
{
    rows.clear();
    auto on = [] (const char* s) { return g_only.empty() || g_only.find (s) != std::string::npos; };
    if (on ("D")) suiteDelay (sr);
    if (on ("P") || on ("F")) suitePhaseFreq (sr);
    if (on ("L")) suiteLevels (sr);
    if (on ("I")) suiteIndex (sr);
    if (on ("O") || on ("A") || on ("T")) suiteTransients (sr);
    if (on ("C")) suiteClicks (sr);
    if (on ("S")) suiteStereo (sr);
    if (on ("V")) { suiteVerdictLogic(); suiteVerdictRenders (sr); }
    if (on ("H")) suiteHarness (sr);
    if (on ("R")) suiteReferences (sr);
    if (on ("W")) suiteFollow (sr);
    int fails = 0;
    for (const auto& r : rows) if (! r.pass) ++fails;
    if (! quiet)
        for (const auto& r : rows)
            std::cout << (r.pass ? "  ok   " : "  FAIL ") << r.suite << " | " << r.id << " | " << r.quantity << " | truth " << r.truth
                      << " | measured " << r.measured << " | err " << num (r.error, 6) << " / tol " << num (r.tol, 6) << (r.note.empty() ? "" : " | " + r.note) << "\n";
    return fails;
}

//==============================================================================
// Real-audio protocol (PROTOCOL.md). Each case folder holds case.txt with lines
//   kick=<file>   bass=<file>   stereo=<file>   (any subset)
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

static void writeWav (const std::string& path, const Stereo& s, double sr)
{
    juce::File f (path); f.getParentDirectory().createDirectory(); f.deleteFile();
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (32)
                                         .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (w == nullptr) return;
    juce::AudioBuffer<float> b (2, (int) s.l.size());
    for (size_t i = 0; i < s.l.size(); ++i) { b.setSample (0, (int) i, (float) s.l[i]); b.setSample (1, (int) i, (float) s.r[i]); }
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

static Vec mono (const Stereo& s) { Vec m (s.l.size()); for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5 * (s.l[i] + s.r[i]); return m; }

static void writePairJson (const std::string& path, const std::string& config, const PairMetrics& m, const Verdict& v, const std::string& extra)
{
    std::ofstream f (path);
    auto arr = [&] (const std::vector<double>& a) { std::string s = "["; for (size_t i = 0; i < a.size(); ++i) s += (i ? "," : "") + (std::isfinite (a[i]) ? num (a[i], 4) : std::string ("null")); return s + "]"; };
    f << "{\n \"config\": \"" << config << "\",\n \"hits\": " << m.hits
      << ",\n \"M2_hit_before_dB\": " << num (m.idxHitBefore, 4) << ", \"M2_hit_after_dB\": " << num (m.idxHitAfter, 4)
      << ",\n \"M2_between_before_dB\": " << num (m.idxBetweenBefore, 4) << ", \"M2_between_after_dB\": " << num (m.idxBetweenAfter, 4)
      << ",\n \"M3_rms_20_150_dB\": " << num (m.m3Lf, 4) << ", \"M3_rms_broadband_dB\": " << num (m.m3Broad, 4)
      << ",\n \"band_fc\": " << arr (m.bandFc) << ",\n \"M2_band_hit_delta_dB\": " << arr (m.bandHitDelta)
      << ",\n \"M2_band_between_delta_dB\": " << arr (m.bandBetweenDelta) << ",\n \"M4_bass_delta_dB\": " << arr (m.bassDelta)
      << ",\n \"M4_band_level_re_strongest_dB\": " << arr (m.bassLevelRelDb) << ",\n \"M4_band_level_dB\": " << arr (m.bassLevelDb)
      << ",\n \"M5b_attack_slower_above200Hz_ms\": " << num (m.attackSlowerHfMs, 4) << ", \"M5b_peak_drop_above200Hz_dB\": " << num (m.peakDropHfDb, 4)
      << ",\n \"M5_peak_drop_dB\": " << num (m.peakDropDb, 4) << ", \"M5_attack_slower_ms\": " << num (m.attackSlowerMs, 4) << ", \"M5_pre_rise_dB\": " << num (m.preRiseDb, 4)
      << ",\n \"M6_fc\": " << arr (m.hfFc) << ",\n \"M6_delta_dB\": " << arr (m.hfDelta) << ",\n \"M8_new_clicks\": " << m.newClicks
      << ",\n \"bass_shift_ms\": " << num (m.bassShiftMs, 4) << ", \"bass_theta_deg\": " << num (m.bassThetaDeg, 2)
      << ",\n \"M1_fc\": " << arr (m.phaseFc) << ",\n \"M1_phase_before_deg\": " << arr (m.phaseBefore) << ",\n \"M1_phase_after_deg\": " << arr (m.phaseAfter)
      << ",\n \"M1_coherence_before\": " << arr (m.cohBefore)
      << ",\n \"M9_per_hit_before_dB\": " << arr (m.perHitBefore) << ",\n \"M9_per_hit_after_dB\": " << arr (m.perHitAfter)
      << ",\n \"verdict\": \"" << v.result << "\",\n \"reasons\": [";
    for (size_t i = 0; i < v.reasons.size(); ++i) f << (i ? "," : "") << "\"" << v.reasons[i] << "\"";
    f << "],\n \"extra\": \"" << extra << "\"\n}\n";
}

// Profile of one processed version: three axes reported SEPARATELY (protocol v1.2, F-1).
// The v1 verdict is kept as one more field, never as the conclusion.
struct Profile
{
    // summation
    double gainHit = NaN, gainBetween = NaN, worstBandHit = NaN, bestBandHit = NaN, shareHitsBetter = NaN, shareHitsWorse = NaN;
    // transients
    double peakDrop = NaN, attackSlower = NaN, attackSlowerHf = NaN, peakDropHf = NaN, preRise = NaN;
    // spectral side effects
    double maxM4 = 0.0, maxM4Fc = NaN, maxM4Rel = NaN, maxM4Abs = NaN, maxM6 = 0.0; int clicks = 0;
    int m4Over = 0, m4OverWeak = 0;                 // M4 bands over 0.5 dB, and how many of them are weak (< -40 dB re strongest) - F-3
    double m3Lf = NaN, m3Broad = NaN;
    std::string verdictV1; bool unchanged42 = false;
};

static Profile profileOf (const PairMetrics& m)
{
    Profile p;
    p.gainHit = m.idxHitAfter - m.idxHitBefore;
    p.gainBetween = m.idxBetweenAfter - m.idxBetweenBefore;
    p.worstBandHit = 1e9; p.bestBandHit = -1e9;
    for (double v : m.bandHitDelta) if (std::isfinite (v)) { p.worstBandHit = std::min (p.worstBandHit, v); p.bestBandHit = std::max (p.bestBandHit, v); }
    int better = 0, worse = 0, n = 0;
    for (size_t i = 0; i < m.perHitBefore.size(); ++i)
    {
        const double dlt = m.perHitAfter[i] - m.perHitBefore[i];
        if (! std::isfinite (dlt)) continue;
        ++n; if (dlt > 0.5) ++better; if (dlt < -0.5) ++worse;
    }
    if (n > 0) { p.shareHitsBetter = (double) better / n; p.shareHitsWorse = (double) worse / n; }
    p.peakDrop = m.peakDropDb; p.attackSlower = m.attackSlowerMs; p.attackSlowerHf = m.attackSlowerHfMs; p.peakDropHf = m.peakDropHfDb; p.preRise = m.preRiseDb;
    for (size_t i = 0; i < m.bassDelta.size(); ++i)
        if (std::isfinite (m.bassDelta[i]) && std::abs (m.bassDelta[i]) > std::abs (p.maxM4))
        { p.maxM4 = m.bassDelta[i]; p.maxM4Fc = m.bandFc[i]; p.maxM4Rel = m.bassLevelRelDb[i]; p.maxM4Abs = m.bassLevelDb[i]; }
    p.maxM6 = m.maxHfDelta; p.clicks = m.newClicks;
    for (size_t i = 0; i < m.bassDelta.size(); ++i)
        if (std::isfinite (m.bassDelta[i]) && std::abs (m.bassDelta[i]) > thr().maxBassTimbreDb)
        { ++p.m4Over; if (m.bassLevelRelDb[i] < -40.0) ++p.m4OverWeak; }
    p.m3Lf = m.m3Lf; p.m3Broad = m.m3Broad;
    p.verdictV1 = judgePair (m).result; p.unchanged42 = practicallyUnchanged (m);
    return p;
}

static void profileHeader (std::ofstream& f)
{
    f << "case,config,analysis_window_s,plugin_status,applied,candidate_delay_ms,candidate_invert,candidate_rotation_deg,candidate_rotation_hz,"
         "SUM_gain_hit_dB,SUM_gain_between_dB,SUM_worst_band_hit_dB,SUM_best_band_hit_dB,SUM_share_hits_better,SUM_share_hits_worse,M3_rms_20_150_dB,M3_rms_broadband_dB,"
         "TR_peak_drop_dB,TR_attack_slower_ms,TR_attack_slower_above200Hz_ms,TR_peak_drop_above200Hz_dB,TR_pre_rise_dB,"
         "SP_max_M4_dB,SP_max_M4_band_Hz,SP_max_M4_band_re_strongest_dB,SP_max_M4_band_level_dB,SP_M4_bands_over_0.5dB,SP_M4_over_in_weak_bands,SP_max_M6_dB,SP_new_clicks,"
         "v1_verdict,v1_unchanged_4_2,notes\n";
}

static void profileRow (std::ofstream& f, const std::string& cs, const std::string& cfg, double winS, const std::string& status,
                        const TaSolution* ta, double rotHz, const Profile& p, const std::string& notes)
{
    const bool applied = status == "Result" || status == "baseline";
    f << cs << "," << cfg << "," << (std::isfinite (winS) ? num (winS, 2) : "") << "," << status << "," << (ta ? (applied ? "yes" : "no") : "") << ","
      << (ta ? num (ta->delayMs, 4) : "") << "," << (ta ? (ta->invert ? "1" : "0") : "") << "," << (ta ? num (ta->rotationDeg, 2) : "") << "," << (ta ? num (rotHz, 2) : "") << ","
      << num (p.gainHit, 3) << "," << num (p.gainBetween, 3) << "," << num (p.worstBandHit, 3) << "," << num (p.bestBandHit, 3) << ","
      << num (p.shareHitsBetter, 3) << "," << num (p.shareHitsWorse, 3) << "," << num (p.m3Lf, 3) << "," << num (p.m3Broad, 3) << ","
      << num (p.peakDrop, 3) << "," << num (p.attackSlower, 3) << "," << num (p.attackSlowerHf, 3) << "," << num (p.peakDropHf, 3) << "," << num (p.preRise, 3) << ","
      << num (p.maxM4, 3) << "," << num (p.maxM4Fc, 1) << "," << num (p.maxM4Rel, 1) << "," << num (p.maxM4Abs, 1) << "," << p.m4Over << "," << p.m4OverWeak << ","
      << num (p.maxM6, 3) << "," << p.clicks << ","
      << p.verdictV1 << "," << (p.unchanged42 ? "yes" : "no") << ",\"" << notes << "\"\n";
}

static void writePerHit (const std::string& path, const PairMetrics& m, const std::vector<Hit>& hits, double sr)
{
    std::ofstream f (path);
    f << "hit,onset_s,index_before_dB,index_after_dB,delta_dB\n";
    for (size_t h = 0; h < m.perHitBefore.size() && h < hits.size(); ++h)
        f << h << "," << num (hits[h].onset / sr, 4) << "," << num (m.perHitBefore[h], 3) << "," << num (m.perHitAfter[h], 3) << "," << num (m.perHitAfter[h] - m.perHitBefore[h], 3) << "\n";
}

static Stereo sumOf (const Stereo& a, const Stereo& b) { return { add (a.l, b.l), add (a.r, b.r) }; }

// Stages (protocol v1.2): TA = TRACK ALIGN without FOLLOW (+ N0, baselines); FOLLOW = T2 against T1; STEREO separately.
static int runReal (const juce::File& inDir, const std::string& outDir, const std::string& stage, const std::string& onlyCase)
{
    std::ofstream summary (outDir + "/profile_" + stage + ".csv");
    profileHeader (summary);
    std::ofstream log (outDir + "/log_" + stage + ".txt");
    for (const auto& dir : inDir.findChildFiles (juce::File::findDirectories, false))
    {
        const std::string name = dir.getFileName().toStdString();
        if (! onlyCase.empty() && name != onlyCase) continue;
        const auto cfg = dir.getChildFile ("case.txt");
        if (! cfg.existsAsFile()) { log << "skip " << name << " (no case.txt)\n"; continue; }
        std::map<std::string, std::string> files;
        juce::StringArray lines; lines.addLines (cfg.loadFileAsString());
        for (auto& l : lines) if (l.contains ("=")) files[l.upToFirstOccurrenceOf ("=", false, false).trim().toStdString()] = l.fromFirstOccurrenceOf ("=", false, false).trim().toStdString();
        const std::string base = outDir + "/" + name;
        juce::File (base).createDirectory();
        double sr = 0.0, sr2 = 0.0;

        if ((stage == "TA" || stage == "FOLLOW") && files.count ("kick") && files.count ("bass"))
        {
            const auto K = loadWav (dir.getChildFile (files["kick"]), sr), B = loadWav (dir.getChildFile (files["bass"]), sr2);
            log << name << ": kick " << files["kick"] << " sha256 " << sha256Signal (mono (K)) << "\n" << name << ": bass " << files["bass"] << " sha256 " << sha256Signal (mono (B)) << "\n";
            if (sr != sr2 || K.l.size() != B.l.size()) { log << name << ": kick/bass differ in rate or length - not run\n"; continue; }
            const long n = (long) K.l.size(), W = (long) (5.6 * sr);
            const Vec k = mono (K), b = mono (B);
            const auto hits = detectHits (k, sr);
            log << name << ": " << num (n / sr, 3) << " s, " << sr << " Hz, hits detected " << hits.size() << "\n";
            if (n < W) { log << name << ": shorter than one analysis window - not run\n"; continue; }
            const std::vector<long> windows { 0, (n - W) / 2, n - W };

            // T1 for each analysis window (the stage-TA result and the input of stage FOLLOW)
            std::vector<PluginResult> t1 (windows.size());
            for (size_t w = 0; w < windows.size(); ++w)
            {
                PluginSetup s; s.ta = true; s.analyseTA = true; s.analysisFrom = windows[w];
                t1[w] = runPlugin (s, B, &K, sr, true);
            }
            std::vector<TaSolution> sols; for (auto& r : t1) sols.push_back (r.ta);
            std::string why; const bool st = stable (sols, why);

            if (stage == "TA")
            {
                writeWav (base + "/in_bass.wav", B, sr);
                writeWav (base + "/in_sum.wav", sumOf (K, B), sr);
                {
                    PluginSetup s; s.ta = true;
                    const auto r = runPlugin (s, B, &K, sr);
                    profileRow (summary, name, "N0", NaN, "neutral", nullptr, NaN, profileOf (pairMetrics (k, b, mono (r.out), sr)),
                                "null max|y-x| " + num (maxAbsDiff (r.out, B), 9));
                }
                for (size_t w = 0; w < windows.size(); ++w)
                {
                    const auto m = pairMetrics (k, b, mono (t1[w].out), sr);
                    const std::string cfgName = "T1_w" + std::to_string (w + 1);
                    writePairJson (base + "/" + cfgName + "_metrics.json", cfgName, m, judgePair (m), "status " + t1[w].taStatus);
                    writePerHit (base + "/" + cfgName + "_per_hit.csv", m, hits, sr);
                    writeWav (base + "/" + cfgName + "_bass.wav", t1[w].out, sr);
                    writeWav (base + "/" + cfgName + "_sum.wav", sumOf (K, t1[w].out), sr);
                    profileRow (summary, name, cfgName, windows[w] / sr, t1[w].taStatus, &t1[w].ta, t1[w].taRotHz, profileOf (m),
                                "analysis fed " + num (t1[w].analysisFedSeconds, 1) + " s; stability of the 3 analyses: " + std::string (st ? "stable" : "NOT stable") + " (" + why + ")");
                }
                {
                    const auto m = pairMetrics (k, b, scale (b, -1.0), sr);
                    profileRow (summary, name, "B-pol", NaN, "baseline", nullptr, NaN, profileOf (m), "polarity of the bass flipped (reference only)");
                }
                {
                    double bestG = -1e9, bestD = 0; bool bestInv = false;
                    const auto mask = hitMask (k.size(), hits, sr);
                    const auto kb = bandpass (k, sr, 20.0, 150.0), bb = bandpass (b, sr, 20.0, 150.0);
                    auto gainAt = [&] (double ms, bool inv) { auto y = ref::delay (bb, ms * 0.001 * sr, sr); if (inv) y = scale (y, -1.0); return summationIndexDb (kb, y, mask, 1); };
                    for (double ms = -10.0; ms <= 10.0001; ms += 0.5) for (bool inv : { false, true }) { const double g = gainAt (ms, inv); if (g > bestG) { bestG = g; bestD = ms; bestInv = inv; } }
                    for (double ms = bestD - 0.5; ms <= bestD + 0.5001; ms += 0.05) { const double g = gainAt (ms, bestInv); if (g > bestG) { bestG = g; bestD = ms; } }
                    auto y = ref::delay (b, bestD * 0.001 * sr, sr); if (bestInv) y = scale (y, -1.0);
                    const TaSolution orc { true, bestInv, bestD, 0.0 };
                    profileRow (summary, name, "B-orc", NaN, "baseline", &orc, NaN, profileOf (pairMetrics (k, b, y, sr)), "static delay+polarity maximising M2 only (ceiling for M2, not a target)");
                }
            }
            else   // FOLLOW: T2 against T1 of the same analysis window
            {
                PluginSetup s; s.ta = true; s.follow = true; s.analyseTA = true; s.analysisFrom = windows[0];
                const auto t2 = runPlugin (s, B, &K, sr, true);
                const auto t1out = mono (t1[0].out), t2out = mono (t2.out);
                const auto mT1 = pairMetrics (k, b, t1out, sr), mT2 = pairMetrics (k, b, t2out, sr);
                const auto mVsT1 = pairMetrics (k, t1out, t2out, sr);       // what FOLLOW adds on top of T1
                const double resid = betweenResidualDb (t1out, t2out, guardedBetweenMask (k.size(), hits, sr, 30.0));
                const auto fv = judgeFollow (mT2, &mT1);                    // binding 4.3 rules (protocol v1.3); residual reported separately
                const bool residOk = std::isfinite (resid) && resid <= thr().followMaxBetweenResidualDb;
                writePairJson (base + "/T2_metrics.json", "T2", mT2, judgePair (mT2), "status " + t2.taStatus);
                writePairJson (base + "/T2_vs_T1_metrics.json", "T2 vs T1", mVsT1, judgePair (mVsT1), "reference = T1 output");
                writeWav (base + "/T2_bass.wav", t2.out, sr);
                // v2.5 (kit): the FOLLOW folder is self-contained for listening and per-note analysis
                writeWav (base + "/in_bass.wav", B, sr);
                writeWav (base + "/in_sum.wav", sumOf (K, B), sr);
                writeWav (base + "/T1_w1_bass.wav", t1[0].out, sr);
                writeWav (base + "/T1_w1_sum.wav", sumOf (K, t1[0].out), sr);
                writeWav (base + "/T2_sum.wav", sumOf (K, t2.out), sr);
                std::ofstream ph (base + "/T2_follow_per_hit.csv");
                ph << "hit,onset_s,delay_vs_T1_ms,phase_vs_T1_deg,level_vs_T1_dB,index_original_dB,index_T1_dB,index_T2_dB,T2_minus_T1_dB,at_search_limit\n";
                const auto ch = perHitChange (t1out, t2out, hits, sr);
                for (size_t h = 0; h < ch.size(); ++h)
                    ph << h << "," << num (ch[h].onset / sr, 4) << "," << num (ch[h].delayMs, 4) << "," << num (ch[h].phaseDeg, 2) << "," << num (ch[h].levelDb, 3) << ","
                       << (h < mT1.perHitBefore.size() ? num (mT1.perHitBefore[h], 3) : "") << "," << (h < mT1.perHitAfter.size() ? num (mT1.perHitAfter[h], 3) : "") << ","
                       << (h < mT2.perHitAfter.size() ? num (mT2.perHitAfter[h], 3) : "") << ","
                       << (h < mT2.perHitAfter.size() && h < mT1.perHitAfter.size() ? num (mT2.perHitAfter[h] - mT1.perHitAfter[h], 3) : "") << ","
                       << (std::abs (ch[h].delayMs) >= 3.0 - 0.03 ? "yes" : "no") << "\n";
                profileRow (summary, name, "T1_w1", windows[0] / sr, t1[0].taStatus, &t1[0].ta, t1[0].taRotHz, profileOf (mT1), "reference for FOLLOW");
                profileRow (summary, name, "T2", windows[0] / sr, t2.taStatus, &t2.ta, t2.taRotHz, profileOf (mT2),
                            "4.3 " + std::string (fv.pass ? "pass" : "FAIL") + "; share worse " + num (fv.shareWorse, 3) + "; worst " + num (fv.worstDb, 2)
                            + " dB; better than T1 (median per hit): " + (fv.betterThanStatic ? "yes" : "no") + "; F-4 (info, not part of 4.3): between-hit residual vs T1 "
                            + num (resid, 1) + " dB, " + (residOk ? "<= -30" : "> -30"));
                profileRow (summary, name, "T2_vs_T1", NaN, "difference", nullptr, NaN, profileOf (mVsT1), "metrics with T1 output as the 'before' (what FOLLOW adds)");
            }
        }
        if (stage == "STEREO" && files.count ("stereo"))
        {
            const auto X = loadWav (dir.getChildFile (files["stereo"]), sr);
            const long n = (long) X.l.size(), W = (long) (5.6 * sr);
            if (n < W) { log << name << ": stereo shorter than one analysis window - not run\n"; continue; }
            PluginSetup s; s.sc = true; s.sidechain = false; s.analyseSC = true;
            const auto r = runPlugin (s, X, nullptr, sr);
            const auto sm = stereoMetrics (X.l, X.r, r.out.l, r.out.r, sr);
            const auto v = judgeStereo (sm);
            writeWav (base + "/S1_output.wav", r.out, sr);
            log << name << ": S1 " << r.scStatus << " verdict " << v.result << "\n";
            for (auto& q : v.reasons) log << "   " << q << "\n";
        }
    }
    return 0;
}

//==============================================================================
#if JUCE_WINDOWS
extern "C" __declspec(dllimport) wchar_t* __stdcall GetCommandLineW();
extern "C" __declspec(dllimport) wchar_t** __stdcall CommandLineToArgvW (const wchar_t*, int*);
#endif
// v2.5 (kit): command-line arguments as Unicode. On Windows main() receives them in the ANSI code page,
// so a path like "0019 - бочка.wav" was garbled and the program aborted.
static juce::String argU (char** argv, int i)
{
#if JUCE_WINDOWS
    int n = 0;
    if (auto** w = CommandLineToArgvW (GetCommandLineW(), &n); w != nullptr && i < n)
        return juce::String (w[i]);
#endif
    return juce::String::fromUTF8 (argv[i]);
}

static int realMain (int argc, char** argv);
int main (int argc, char** argv)
{
    try { return realMain (argc, argv); }
    catch (const std::exception& e) { std::cout << "ERROR: " << e.what() << "\n"; return 4; }
}

static int realMain (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    if (argc < 3) { std::cout << "usage: MoonPhaseValidate selftest <outDir> [--save-signals] | mutants <outDir> [names] | stat <outDir> | run <inputDir> <outDir> --stage TA|FOLLOW|STEREO [--case name]\n"; return 2; }
    const std::string mode = argv[1];
    const double sr = 48000.0;

    if (mode == "selftest")
    {
        g_outDir = argv[2];
        for (int i = 3; i < argc; ++i)
        {
            if (std::string (argv[i]) == "--save-signals") g_saveSignals = true;
            if (std::string (argv[i]) == "--only" && i + 1 < argc) g_only = argv[++i];
            if (std::string (argv[i]) == "--mutant" && i + 1 < argc) mutant() = argv[++i];      // development aid
        }
        juce::File (g_outDir).createDirectory();
        g_signals.open (g_outDir + "/signals.csv");
        g_signals << "name,sha256_float32le,samples,rate,params\n";
        const int fails = runSelfTest (sr, false);
        writeRows (g_outDir + "/selftest_results.csv");
        std::map<std::string, std::pair<int, int>> bySuite;
        for (const auto& r : rows) { auto& c = bySuite[r.suite]; ++c.first; if (! r.pass) ++c.second; }
        std::cout << "\nsummary by suite (checks / failed):\n";
        for (const auto& [s, c] : bySuite) std::cout << "  " << s << ": " << c.first << " / " << c.second << "\n";
        std::cout << "TOTAL " << rows.size() << " checks, " << fails << " failed\n";
        return fails == 0 ? 0 : 1;
    }
    if (mode == "s13" && argc >= 6)
    {
        // v2.10: S-1 / S-3 study data (S13.h). s13 <inputDir> <case> <outDir> <stepSeconds>
        const juce::File dir = juce::File (argU (argv, 2)).getChildFile (juce::String::fromUTF8 (argv[3]));
        std::map<std::string, std::string> files;
        juce::StringArray lines; lines.addLines (dir.getChildFile ("case.txt").loadFileAsString());
        for (auto& l : lines) if (l.contains ("=") && ! l.startsWith ("#")) files[l.upToFirstOccurrenceOf ("=", false, false).trim().toStdString()] = l.fromFirstOccurrenceOf ("=", false, false).trim().toStdString();
        double sr = 0, sr2 = 0;
        const auto K = loadWav (dir.getChildFile (juce::String::fromUTF8 (files["kick"].c_str())), sr), B = loadWav (dir.getChildFile (juce::String::fromUTF8 (files["bass"].c_str())), sr2);
        const std::string out = argv[4]; juce::File (juce::String::fromUTF8 (out.c_str())).createDirectory();
        s13::run (mono (K), mono (B), sr, out + "/" + std::string (argv[3]), std::atof (argv[5]));
        std::cout << "done " << argv[3] << std::endl;
        return 0;
    }
    if (mode == "landscape" && argc >= 6)
    {
        // v2.9: the plugin's OWN analyzer (moonphase::analyzeTrackAlign, read-only call) on 5 s segments every <step> s
        // and on the whole file; prints the choice and the landscape of near-best candidates.
        //   landscape <inputDir> <case> <outDir> <stepSeconds>
        const juce::File dir = juce::File (argU (argv, 2)).getChildFile (juce::String::fromUTF8 (argv[3]));
        std::map<std::string, std::string> files;
        juce::StringArray lines; lines.addLines (dir.getChildFile ("case.txt").loadFileAsString());
        for (auto& l : lines) if (l.contains ("=") && ! l.startsWith ("#")) files[l.upToFirstOccurrenceOf ("=", false, false).trim().toStdString()] = l.fromFirstOccurrenceOf ("=", false, false).trim().toStdString();
        double sr = 0, sr2 = 0;
        const auto K = loadWav (dir.getChildFile (juce::String::fromUTF8 (files["kick"].c_str())), sr), B = loadWav (dir.getChildFile (juce::String::fromUTF8 (files["bass"].c_str())), sr2);
        const Vec k = mono (K), b = mono (B);
        const std::string out = argv[4]; juce::File (juce::String::fromUTF8 (out.c_str())).createDirectory();
        const double step = std::atof (argv[5]);
        moonphase::TrackAlignAnalysisSettings st; st.sampleRate = sr; st.minDelayMs = -moonphase::config::lookaheadMs; st.maxDelayMs = moonphase::config::maxPositiveDelayMs;
        std::ofstream f (out + "/" + std::string (argv[3]) + "_landscape.csv");
        f << "scope_start_s,scope_len_s,status,delay_ms,invert,rotation_deg,rotation_hz,sum_gain_dB,consistency,onsets,best_grid_gain_dB,peaks_within_0.3dB,peaks_within_1dB,top_peaks" << std::endl;
        auto run = [&] (long a, long len, const std::string& label)
        {
            std::vector<float> m ((size_t) len), sc ((size_t) len);
            for (long i = 0; i < len; ++i) { m[(size_t) i] = (float) b[(size_t) (a + i)]; sc[(size_t) i] = (float) k[(size_t) (a + i)]; }
            const auto r = moonphase::analyzeTrackAlign (m.data(), sc.data(), (int) len, st);
            struct Pk { double g, d; int rot, sign; };
            std::vector<Pk> pk; double best = -1e9;
            const int nj = r.numShifts, nr = r.numRotations;
            for (int sign = 0; sign < 2 && nj > 2; ++sign)
                for (int rr = 0; rr < nr; ++rr)
                {
                    const auto& g = sign == 0 ? r.gainNormalDb : r.gainInvertedDb;
                    for (int j = 1; j < nj - 1; ++j)
                    {
                        const float v = g[(size_t) (rr * nj + j)];
                        best = std::max (best, (double) v);
                        if (v >= g[(size_t) (rr * nj + j - 1)] && v > g[(size_t) (rr * nj + j + 1)])
                            pk.push_back ({ v, r.minDelayMs + j * (r.maxDelayMs - r.minDelayMs) / (nj - 1), rr, sign });
                    }
                }
            std::sort (pk.begin(), pk.end(), [] (const Pk& x, const Pk& y) { return x.g > y.g; });
            int w03 = 0, w1 = 0; for (auto& p : pk) { if (p.g >= best - 0.3) ++w03; if (p.g >= best - 1.0) ++w1; }
            std::string top;
            for (size_t i = 0; i < std::min<size_t> (6, pk.size()); ++i)
                top += num (pk[i].d, 2) + "ms/" + std::to_string ((int) (pk[i].rot * r.rotationStepDeg)) + "deg/" + (pk[i].sign ? "inv" : "nor") + "=" + num (pk[i].g, 2) + "; ";
            f << label << "," << num (len / sr, 2) << "," << taStatusName (r.status) << "," << num (r.delayMs, 3) << "," << (r.invert ? 1 : 0) << "," << num (r.rotationDeg, 1) << ","
              << num (r.rotationHz, 2) << "," << num (r.sumGainDb, 3) << "," << num (r.consistency, 2) << "," << r.numOnsets << "," << num (best, 3) << "," << w03 << "," << w1 << ",\"" << top << "\"" << std::endl;
        };
        const long n = (long) k.size(), L = (long) (moonphase::config::analysisSeconds * sr);
        for (double t = 0.0; (long) (t * sr) + L <= n; t += step) run ((long) (t * sr), L, num (t, 2));
        run (0, n, "whole");
        std::cout << "written " << out << std::endl;
        return 0;
    }
    if (mode == "sweep" && argc >= 6)
    {
        // v2.8: stability of the plugin's own ANALYZE over many window positions (plugin unchanged, analysis only)
        //   sweep <inputDir> <case> <out.csv> <stepSeconds>
        const juce::File dir = juce::File (argU (argv, 2)).getChildFile (juce::String::fromUTF8 (argv[3]));
        std::map<std::string, std::string> files;
        juce::StringArray lines; lines.addLines (dir.getChildFile ("case.txt").loadFileAsString());
        for (auto& l : lines) if (l.contains ("=") && ! l.startsWith ("#")) files[l.upToFirstOccurrenceOf ("=", false, false).trim().toStdString()] = l.fromFirstOccurrenceOf ("=", false, false).trim().toStdString();
        double sr = 0, sr2 = 0;
        const auto K = loadWav (dir.getChildFile (juce::String::fromUTF8 (files["kick"].c_str())), sr), B = loadWav (dir.getChildFile (juce::String::fromUTF8 (files["bass"].c_str())), sr2);
        const double step = std::atof (argv[5]);
        const long n = (long) K.l.size(), W = (long) (5.6 * sr);
        std::ofstream f (argv[4]);
        f << "window_start_s,status,applied,delay_ms,invert,rotation_deg,rotation_hz,sum_gain_dB_plugin" << std::endl;
        for (double t = 0.0; (long) (t * sr) + W <= n; t += step)
        {
            PluginSetup ps; ps.ta = true; ps.analyseTA = true; ps.analysisFrom = (long) (t * sr);
            const auto r = runPlugin (ps, B, &K, sr, false);
            f << num (t, 2) << "," << r.taStatus << "," << (r.ta.valid ? "yes" : "no") << "," << num (r.ta.delayMs, 3) << "," << (r.ta.invert ? 1 : 0) << ","
              << num (r.ta.rotationDeg, 1) << "," << num (r.taRotHz, 2) << "," << std::endl;
            std::cout << num (t, 2) << " " << r.taStatus << std::endl;
        }
        return 0;
    }
    if (mode == "diagdata" && argc >= 4)
    {
        // v2.7: data for the I-1 / I-2 diagnostic study (DiagData.h); plugin not used
        const juce::File inDir (argU (argv, 2));
        const std::string out = argv[3];
        juce::File (juce::String::fromUTF8 (out.c_str())).createDirectory();
        for (const auto& dir : inDir.findChildFiles (juce::File::findDirectories, false))
        {
            const std::string name = dir.getFileName().toStdString();
            bool wanted = argc < 5;
            for (int i = 4; i < argc; ++i) if (name == argv[i]) wanted = true;
            if (! wanted) continue;
            const auto cfg = dir.getChildFile ("case.txt");
            if (! cfg.existsAsFile()) continue;
            std::map<std::string, std::string> files;
            juce::StringArray lines; lines.addLines (cfg.loadFileAsString());
            for (auto& l : lines) if (l.contains ("=") && ! l.startsWith ("#")) files[l.upToFirstOccurrenceOf ("=", false, false).trim().toStdString()] = l.fromFirstOccurrenceOf ("=", false, false).trim().toStdString();
            if (! files.count ("kick") || ! files.count ("bass")) continue;
            double sr = 0, sr2 = 0;
            const auto K = loadWav (dir.getChildFile (juce::String::fromUTF8 (files["kick"].c_str())), sr), B = loadWav (dir.getChildFile (juce::String::fromUTF8 (files["bass"].c_str())), sr2);
            std::cout << name << " ..." << std::endl;
            diagdata::write (mono (K), mono (B), sr, out + "/" + name);
        }
        return 0;
    }
    if (mode == "groupproto" && argc >= 4)
    {
        // v2.6: corrective plan step 1 - prototype of group-based decisions (GroupPrototype.h). Plugin not used.
        const juce::File inDir (argU (argv, 2));
        const std::string out = argv[3];
        juce::File (juce::String::fromUTF8 (out.c_str())).createDirectory();
        std::ofstream csv (out + "/groupproto.csv");
        csv << "case,scope,scope_hits,rule,verdict,correction,scope_gain_dB,scope_worst_note,scope_worst_note_dB,song_gain_dB,song_worst_note,song_worst_note_dB,song_share_hits_worse,song_click_drop_dB,song_punch_drop_dB,song_attack_slower_ms,song_transients_ok,song_transient_worst_note,song_per_note,notes\n";
        for (const auto& dir : inDir.findChildFiles (juce::File::findDirectories, false))
        {
            const std::string name = dir.getFileName().toStdString();
            if (argc >= 5 && name.find (argv[4]) == std::string::npos) continue;
            const auto cfg = dir.getChildFile ("case.txt");
            if (! cfg.existsAsFile()) continue;
            std::map<std::string, std::string> files;
            juce::StringArray lines; lines.addLines (cfg.loadFileAsString());
            for (auto& l : lines) if (l.contains ("=") && ! l.startsWith ("#")) files[l.upToFirstOccurrenceOf ("=", false, false).trim().toStdString()] = l.fromFirstOccurrenceOf ("=", false, false).trim().toStdString();
            if (! files.count ("kick") || ! files.count ("bass")) continue;
            double sr = 0, sr2 = 0;
            const auto K = loadWav (dir.getChildFile (juce::String::fromUTF8 (files["kick"].c_str())), sr), B = loadWav (dir.getChildFile (juce::String::fromUTF8 (files["bass"].c_str())), sr2);
            const Vec k = mono (K), b = mono (B);
            std::cout << name << ": building (" << num (k.size() / sr, 1) << " s)..." << std::endl;
            const auto P = proto::build (k, b, sr);
            proto::Transients TR;
            const double n = k.size() / sr, W = 5.6;
            std::vector<std::pair<std::string, std::pair<double, double>>> scopes { { "w1", { 0.0, W } }, { "w2", { (n - W) / 2, (n - W) / 2 + W } }, { "w3", { n - W, n } }, { "song", { 0.0, n + 1 } } };
            std::vector<size_t> all; for (size_t h = 0; h < P.onsetS.size(); ++h) all.push_back (h);
            for (auto& [sc, rg] : scopes)
            {
                std::vector<size_t> hs; for (size_t h = 0; h < P.onsetS.size(); ++h) if (P.onsetS[h] >= rg.first && P.onsetS[h] < rg.second) hs.push_back (h);
                for (int rule = 0; rule < 3; ++rule)
                {
                    std::string why;
                    const auto d = rule == 0 ? proto::decideCurrent (P, hs) : rule == 1 ? proto::decideProposed (P, hs) : proto::decideProposedT (P, hs, TR, why);
                    const auto song = proto::evaluate (P, all, d.c);
                    const auto tsong = TR.check (P, all, d.c);
                    std::string per; for (auto& [nn, v] : song.group) per += nn + " " + num (v, 2) + "; ";
                    csv << name << "," << sc << "," << hs.size() << "," << (rule == 0 ? "current-like" : rule == 1 ? "proposed" : "proposed+transients") << "," << d.verdict << ",\"" << proto::candStr (P, d.c) << "\","
                        << num (d.inScope.total, 3) << "," << d.inScope.worstNote << "," << num (d.inScope.worstGroup, 3) << ","
                        << num (song.total, 3) << "," << song.worstNote << "," << num (song.worstGroup, 3) << "," << num (song.shareWorse, 3) << ","
                        << num (-tsong.clickDrop, 3) << "," << num (-tsong.punchDrop, 3) << "," << num (tsong.attackSlower, 3) << "," << (tsong.ok ? "yes" : "no") << ",\"" << tsong.worst << "\",\""
                        << per << "\",\"" << why << "\"\n";
                }
            }
            // baseline per-note index of the song (what conflicts exist)
            std::ofstream nf (out + "/" + name + "_notes.csv");
            nf << "hit,onset_s,note,valid,index_baseline_dB\n";
            for (size_t h = 0; h < P.onsetS.size(); ++h) nf << h << "," << num (P.onsetS[h], 4) << "," << P.note[h] << "," << (int) P.valid[h] << "," << num (P.idx (h, proto::Cand {}), 3) << "\n";
        }
        std::cout << "written " << out << "/groupproto.csv" << std::endl;
        return 0;
    }
    if (mode == "measure" && argc >= 6)
    {
        // v2.5 (kit): measure a render made OUTSIDE the bench (e.g. bounced from a DAW) with the same metrics:
        //   measure <kick.wav> <bass_before.wav> <bass_after.wav> <outDir> [label]
        // Writes <outDir>/measure_<label>_metrics.json, _per_hit.csv and profile_measure.csv (three axes).
        double r1 = 0, r2 = 0, r3 = 0;
        const auto K = loadWav (juce::File (argU (argv, 2)), r1);
        const auto B = loadWav (juce::File (argU (argv, 3)), r2);
        const auto B2 = loadWav (juce::File (argU (argv, 4)), r3);
        const std::string out = argv[5], label = argc >= 7 ? argv[6] : "daw";
        juce::File (juce::String::fromUTF8 (out.c_str())).createDirectory();
        std::ofstream log (out + "/measure_" + label + "_log.txt");
        log << "kick   " << argv[2] << " sha256(float32 mono) " << sha256Signal (mono (K)) << "\n";
        log << "before " << argv[3] << " sha256(float32 mono) " << sha256Signal (mono (B)) << "\n";
        log << "after  " << argv[4] << " sha256(float32 mono) " << sha256Signal (mono (B2)) << "\n";
        if (r1 != r2 || r1 != r3) { log << "ERROR: sample rates differ\n"; std::cout << "ERROR: sample rates differ\n"; return 3; }
        size_t n = std::min ({ K.l.size(), B.l.size(), B2.l.size() });
        const size_t nMax = std::max ({ K.l.size(), B.l.size(), B2.l.size() });
        if (nMax - n > (size_t) (0.01 * r1)) log << "WARNING: lengths differ by " << num ((nMax - n) / r1, 3) << " s; measured over the common " << num (n / r1, 3) << " s\n";
        auto cut = [n] (Vec v) { v.resize (n); return v; };
        const Vec k = cut (mono (K)), b = cut (mono (B)), b2 = cut (mono (B2));
        const auto m = pairMetrics (k, b, b2, r1);
        // alignment sanity: a DAW bounce without delay compensation shows up as a large global shift
        std::string note = "bass after vs before: global shift " + num (m.bassShiftMs, 3) + " ms";
        if (std::abs (m.bassShiftMs) > 25.0)
            note += " - WARNING: larger than any TRACK ALIGN correction (+-15/30 ms); check that the DAW compensated the plugin latency and that both files start at the same point";
        log << note << "\n";
        const auto hits = detectHits (k, r1);
        log << "hits detected " << hits.size() << ", " << num (n / r1, 3) << " s, " << r1 << " Hz\n";
        writePairJson (out + "/measure_" + label + "_metrics.json", "measure " + label, m, judgePair (m), note);
        writePerHit (out + "/measure_" + label + "_per_hit.csv", m, hits, r1);
        std::ofstream prof (out + "/profile_measure_" + label + ".csv");
        profileHeader (prof);
        profileRow (prof, label, "external render", NaN, "external", nullptr, NaN, profileOf (m), note);
        std::cout << "measured: " << out << "\n" << note << "\n";
        return 0;
    }
    if (mode == "clickdiag" && argc >= 4)
    {
        // clickdiag <before.wav> <after.wav> : every "new click" of after vs before (after removing the global shift),
        // with the frame level of after and of before at the same place, relative to their local medians.
        double r1 = 0, r2 = 0;
        const auto A = loadWav (juce::File (argU (argv, 2)), r1), Bw = loadWav (juce::File (argU (argv, 3)), r2);
        const Vec a = mono (A), b = mono (Bw);
        const auto d = estimateDelay (a, b, r1, 40.0);
        const auto as = ref::delay (a, d.delaySamples, r1);          // fractional, exact shift for the comparison
        auto frameInfo = [&] (const Vec& x, long pos)
        {
            const auto h = bandpass (x, r1, 5000.0, 0.49 * r1);
            const long fl = (long) (0.0005 * r1), half = (long) (0.1 * r1);
            auto lev = [&] (long f0) { double m = 0; for (long i = f0; i < f0 + fl && i < (long) h.size(); ++i) m = std::max (m, std::abs (h[(size_t) i])); return m; };
            Vec around;
            for (long f = std::max (0L, pos - half); f < std::min ((long) h.size() - fl, pos + half); f += fl) around.push_back (lev (f));
            return std::pair<double, double> { lev (pos), median (around) };
        };
        std::cout << "global shift " << num (d.delaySamples, 3) << " samples (" << statusName (d.status) << ")\n";
        std::cout << "flagged frames: before " << flaggedFrames (as, r1).size() << ", after " << flaggedFrames (b, r1).size() << "\n";
        for (long pos : newClicks (as, b, r1))
        {
            const auto fa = frameInfo (b, pos), fb = frameInfo (as, pos);
            std::cout << "t " << num (pos / r1, 4) << " s: after " << num (db20 (fa.first / fa.second), 1) << " dB re median (" << num (db20 (fa.first), 1)
                      << " dBFS), before " << num (db20 (fb.first / fb.second), 1) << " dB re median (" << num (db20 (fb.first), 1) << " dBFS)\n";
        }
        return 0;
    }
    if (mode == "stat")
    {
        juce::File (argv[2]).createDirectory();
        return runStat (argv[2], sr);
    }
    if (mode == "mutants")
    {
        g_outDir = argv[2];
        juce::File (g_outDir).createDirectory();
        // optional: a subset of mutants (to run several processes in parallel); files get a suffix
        std::vector<std::string> all { "delay_sign", "phase_offset", "level_bias", "band_edge", "onset_late", "index_nowindow",
                                       "click_thresh", "icc_abs", "freq_bias", "latency_off", "verdict_sign",
                                       "welch_norm", "window_rect", "hit_window_short", "follow_delay_sign", "follow_phase_window", "click_integer_shift" };
        std::vector<std::string> pick;
        for (int i = 3; i < argc; ++i) pick.push_back (argv[i]);
        if (pick.empty()) pick = all;
        const std::string suffix = (int) pick.size() == (int) all.size() ? "" : "_" + pick.front();
        std::ofstream f (g_outDir + "/mutants" + suffix + ".csv");
        f << "mutant,checks,failed,killed,first_failures\n";
        std::ofstream detail (g_outDir + "/mutants_detail" + suffix + ".csv");
        detail << "mutant,suite,check,quantity,truth,measured\n";
        runSelfTest (sr, true);
        std::set<std::string> baseFail;
        for (const auto& r : rows) if (! r.pass) baseFail.insert (r.suite + "|" + r.id + "|" + r.quantity);
        f << "baseline,," << baseFail.size() << ",-,\"checks failing without any mutant (excluded from kill counting)\"" << std::endl;
        int survived = 0;
        for (const auto& mName : pick)
        {
            const char* m = mName.c_str();
            mutant() = m;
            runSelfTest (sr, true);
            int fails = 0;
            std::string first;
            int shown = 0;
            for (const auto& r : rows)
                if (! r.pass && ! baseFail.count (r.suite + "|" + r.id + "|" + r.quantity))
                {
                    ++fails; detail << m << "," << r.suite << ",\"" << r.id << "\",\"" << r.quantity << "\"," << r.truth << "," << r.measured << "\n";
                    if (shown < 3) { first += r.suite + ":" + r.id + " / " + r.quantity + "; "; ++shown; }
                }
            f << m << "," << rows.size() << "," << fails << "," << (fails > 0 ? "yes" : "NO") << ",\"" << first << "\"\n";
            std::cout << "mutant " << m << ": " << fails << " failed checks -> " << (fails > 0 ? "killed" : "SURVIVED") << "\n";
            if (fails == 0) ++survived;
        }
        mutant().clear();
        std::cout << (survived == 0 ? "all mutants killed\n" : "SOME MUTANTS SURVIVED\n");
        return survived == 0 ? 0 : 1;
    }
    if (mode == "run" && argc >= 4)
    {
        std::string stage = "TA", only;
        for (int i = 4; i < argc; ++i)
        {
            if (std::string (argv[i]) == "--stage" && i + 1 < argc) stage = argv[++i];
            else if (std::string (argv[i]) == "--case" && i + 1 < argc) only = argv[++i];
        }
        juce::File (argv[3]).createDirectory();
        return runReal (juce::File (argU (argv, 2)), argv[3], stage, only);
    }
    std::cout << "unknown mode\n";
    return 2;
}
