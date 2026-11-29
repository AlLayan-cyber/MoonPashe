// EXP-002: pair metrics (M1-M8) and the verdict rules of PROTOCOL.md section 4.
// Thresholds live in one table (Thresholds) so that the report can print them verbatim.
#pragma once
#include "BenchExtra.h"
#include <map>
#include <sstream>

namespace vb
{
struct Thresholds
{
    // 4.1 improvement
    double minGainDb          = 1.0;   // M2, hit windows, 20-150 Hz
    double maxBandLossDb      = 1.0;   // M2 per third octave 20-250 Hz, hit and between
    double maxBassTimbreDb    = 0.5;   // M4 per third octave 20-250 Hz
    double maxPeakDropDb      = 0.5;   // M5 median
    double maxAttackSlowerMs  = 1.0;   // M5 median
    double maxPreRiseDb       = 1.0;   // M5 median rise of the -20..-1 ms energy (protocol v1.1, see BENCH_REPORT)
    double maxHfChangeDb      = 1.0;   // M6 S' vs S, bands > 250 Hz
    double bandFloorDb        = -60.0; // bands this far below the strongest band are not judged
    // 4.2 "practically unchanged"
    double unchangedM2Db      = 0.5, unchangedM4Db = 0.5, unchangedPeakDb = 0.3, unchangedAttackMs = 0.5;
    // 4.3 FOLLOW
    double followWorseDb      = 0.5, followMaxShareWorse = 0.10, followHardWorseDb = 2.0;
    double followMaxBetweenResidualDb = -30.0;   // v2 proposal (not in protocol v1)
    double followPhaseTolDeg  = 3.0, followDelayTolMs = 0.05;   // bench accuracy of perHitChange (v2)
    // 4.4 stereo
    double stereoMinGainDb    = 1.5, stereoProblemDb = -1.0, stereoMaxTimbreDb = 1.0, stereoMaxBalanceDb = 1.0,
           stereoMaxHfWidthDb = 1.0, stereoUnchangedDb = 0.2;
    // M10 stability
    double stabDelayMs        = 0.5, stabRotationDeg = 20.0;
};
inline const Thresholds& thr() { static Thresholds t; return t; }

//==============================================================================
struct PairMetrics
{
    int hits = 0;
    double idxHitBefore = NaN, idxHitAfter = NaN, idxBetweenBefore = NaN, idxBetweenAfter = NaN;
    double m3Lf = NaN, m3Broad = NaN;                                      // M3 (v2.3): RMS change of the mono sum, 20-150 Hz and broadband, whole file (report only)
    std::vector<double> bandFc, bandHitDelta, bandBetweenDelta;           // M2 per third octave 20-250 (NaN = not judged)
    std::vector<double> bassDelta;                                         // M4 per third octave 20-250
    std::vector<double> bassLevelRelDb, bassLevelDb;                       // M4 context (v1.2, F-3): band level before, re strongest band and absolute (dB re full-scale mean square)
    double peakDropDb = NaN, attackSlowerMs = NaN, preRiseDb = NaN;        // M5 medians (after - before; drop = before - after)
    double v1PreAbsDb = NaN;
    double attackSlowerHfMs = NaN, peakDropHfDb = NaN;                     // M5b (info only, proposal): the same on S above 200 Hz                                               // M5 protocol v1 rule: pre-energy re peak (kept for evidence)
    std::vector<double> hfFc, hfDelta;                                     // M6 S' vs S, bands > 250 Hz
    double maxHfDelta = 0.0;
    int newClicks = 0;                                                     // M8
    double bassShiftMs = NaN, bassThetaDeg = NaN;                          // what the processing did to the bass (info)
    std::vector<double> phaseFc, phaseBefore, phaseAfter, cohBefore;       // M1 30-300 Hz
    std::vector<double> perHitBefore, perHitAfter;                         // M9 per-hit index, 20-150 Hz
};

// Many bands from one forward FFT (same skirts as bandpass()).
inline std::vector<Vec> bandpassMany (const Vec& x, double sr, const std::vector<std::pair<double, double>>& bands)
{
    const size_t N = nextPow2 (2 * x.size() + (size_t) sr);
    const auto X = spectrum (x, N);
    const double skirt = std::pow (2.0, 1.0 / 6.0);
    auto edge = [] (double t) { return 0.5 - 0.5 * std::cos (PI * std::clamp (t, 0.0, 1.0)); };
    std::vector<Vec> out;
    for (const auto& [lo, hi] : bands)
    {
        auto Y = X;
        for (size_t k = 0; k <= N / 2; ++k)
        {
            const double f = (double) k * sr / (double) N;
            double g = f <= 0.0 ? 0.0 : 1.0;
            if (g > 0.0 && lo > 0.0 && f < lo) g *= edge (std::log2 (f / (lo / skirt)) / std::log2 (skirt));
            if (f > hi) g *= edge (std::log2 ((hi * skirt) / f) / std::log2 (skirt));
            Y[k] *= g;
            if (k != 0 && k != N / 2) Y[N - k] *= g;
        }
        out.push_back (realInverse (std::move (Y), x.size()));
    }
    return out;
}

// K = kick (reference, unprocessed), B = bass before, B2 = bass after (latency-compensated).
inline PairMetrics pairMetrics (const Vec& K, const Vec& B, const Vec& B2, double sr)
{
    PairMetrics m;
    const auto hits = detectHits (K, sr);
    m.hits = (int) hits.size();
    const auto mask = hitMask (K.size(), hits, sr);
    const auto S = add (K, B), S2 = add (K, B2);

    // M2 broadband 20-150
    {
        const auto k = bandpass (K, sr, 20.0, 150.0), b = bandpass (B, sr, 20.0, 150.0), b2 = bandpass (B2, sr, 20.0, 150.0);
        m.idxHitBefore = summationIndexDb (k, b, mask, 1);
        m.idxHitAfter = summationIndexDb (k, b2, mask, 1);
        m.idxBetweenBefore = summationIndexDb (k, b, mask, 0);
        m.idxBetweenAfter = summationIndexDb (k, b2, mask, 0);
        m.m3Lf = db10 (meanSquare (add (k, b2)) / std::max (meanSquare (add (k, b)), 1e-300));
        m.m3Broad = db10 (meanSquare (S2) / std::max (meanSquare (S), 1e-300));
        for (const auto& h : hits)
        {
            std::vector<char> one (K.size(), 0);
            for (long i = h.onset - (long) (0.010 * sr); i < h.onset + (long) ((mut ("hit_window_short") ? 0.100 : 0.150) * sr); ++i)
                if (i >= 0 && i < (long) K.size()) one[(size_t) i] = 1;
            m.perHitBefore.push_back (summationIndexDb (k, b, one, 1));
            m.perHitAfter.push_back (summationIndexDb (k, b2, one, 1));
        }
    }
    // M2 per third octave 20-250
    {
        const auto bands = thirdOctaves (20.0, 250.0);
        std::vector<std::pair<double, double>> e;
        for (const auto& b : bands) e.push_back ({ b.lo, b.hi });
        const auto kk = bandpassMany (K, sr, e), bb = bandpassMany (B, sr, e), b2 = bandpassMany (B2, sr, e);
        double strongest = 0.0;
        std::vector<double> energy;
        for (size_t i = 0; i < bands.size(); ++i) { energy.push_back (meanSquare (kk[i]) + meanSquare (bb[i])); strongest = std::max (strongest, energy.back()); }
        for (size_t i = 0; i < bands.size(); ++i)
        {
            m.bandFc.push_back (bands[i].fc);
            const bool judged = db10 (energy[i] / strongest) >= thr().bandFloorDb;
            m.bandHitDelta.push_back (judged ? summationIndexDb (kk[i], b2[i], mask, 1) - summationIndexDb (kk[i], bb[i], mask, 1) : NaN);
            m.bandBetweenDelta.push_back (judged ? summationIndexDb (kk[i], b2[i], mask, 0) - summationIndexDb (kk[i], bb[i], mask, 0) : NaN);
        }
    }
    // M4 bass timbre
    {
        const auto w = welch (B, B2, sr);
        const auto bands = thirdOctaves (20.0, 250.0);
        const auto lb = bandLevelsDb (w, bands, false), la = bandLevelsDb (w, bands, true);
        const double top = *std::max_element (lb.begin(), lb.end());
        for (size_t i = 0; i < bands.size(); ++i)
        {
            m.bassDelta.push_back (lb[i] - top >= thr().bandFloorDb ? la[i] - lb[i] : NaN);
            m.bassLevelRelDb.push_back (lb[i] - top);
            m.bassLevelDb.push_back (lb[i]);
        }
    }
    // M5 transients of the sum
    {
        const auto fb = hitFigures (S, hits, sr), fa = hitFigures (S2, hits, sr);
        Vec drop, slower, pre, preAbs;
        for (size_t i = 0; i < fb.size(); ++i)
        {
            drop.push_back (fb[i].peakDb - fa[i].peakDb);
            slower.push_back (fa[i].attackMs - fb[i].attackMs);
            if (std::isfinite (fb[i].preDb) && std::isfinite (fa[i].preDb)) pre.push_back (fa[i].preDb - fb[i].preDb);
            // v1 rule: mean-square energy of the -20..-1 ms window relative to the peak^2 (absolute)
            preAbs.push_back (fa[i].preDb - 10.0 * std::log10 (0.019 * sr) - 2.0 * fa[i].peakDb);
        }
        m.peakDropDb = median (drop); m.attackSlowerMs = median (slower);
        m.preRiseDb = pre.empty() ? 0.0 : median (pre);
        m.v1PreAbsDb = median (preAbs);
        const auto hb = hitFigures (bandpass (S, sr, 200.0, 0.45 * sr), hits, sr), ha = hitFigures (bandpass (S2, sr, 200.0, 0.45 * sr), hits, sr);
        Vec sl2, dr2;
        for (size_t i = 0; i < hb.size(); ++i) { sl2.push_back (ha[i].attackMs - hb[i].attackMs); dr2.push_back (hb[i].peakDb - ha[i].peakDb); }
        m.attackSlowerHfMs = median (sl2); m.peakDropHfDb = median (dr2);
    }
    // M6 spectrum of the sum above 250 Hz
    {
        const auto w = welch (S, S2, sr);
        const auto bands = thirdOctaves (315.0, 20000.0);
        const auto lb = bandLevelsDb (w, bands, false), la = bandLevelsDb (w, bands, true);
        double top = -1e9;
        for (double v : lb) top = std::max (top, v);
        const auto all = bandLevelsDb (w, thirdOctaves (20.0, 20000.0), false);
        for (double v : all) top = std::max (top, v);
        for (size_t i = 0; i < bands.size(); ++i)
        {
            if (bands[i].hi > 0.5 * sr) continue;
            const bool judged = std::isfinite (lb[i]) && lb[i] - top >= thr().bandFloorDb;
            m.hfFc.push_back (bands[i].fc);
            m.hfDelta.push_back (judged ? la[i] - lb[i] : NaN);
            if (judged) m.maxHfDelta = std::max (m.maxHfDelta, std::abs (la[i] - lb[i]));
        }
    }
    // what happened to the bass (info) and M8 clicks (compared after removing that shift)
    {
        const auto d = estimateDelay (B, B2, sr, 40.0, 20.0, 0.45 * sr);
        m.bassShiftMs = d.delaySamples / sr * 1000.0;
        m.bassThetaDeg = d.thetaDeg;
        const double shift = std::isfinite (d.delaySamples) ? d.delaySamples : 0.0;
        // v2.2: exact (fractional) shift. v2.1 rounded it to whole samples; on real audio the residual
        // 0.36-sample misalignment changed HF transient peaks near the threshold -> 14 false "new clicks".
        const auto Bs = ref::delay (B, mut ("click_integer_shift") ? std::round (shift) : shift, sr);
        m.newClicks = (int) newClicks (Bs, B2, sr).size();
    }
    // M1 phase K -> B per band 30-300
    {
        const auto wb = welch (K, B, sr), wa = welch (K, B2, sr);
        const auto bands = thirdOctaves (31.5, 315.0);
        const auto pb = bandPhases (wb, bands), pa = bandPhases (wa, bands);
        for (size_t i = 0; i < bands.size(); ++i)
        { m.phaseFc.push_back (bands[i].fc); m.phaseBefore.push_back (pb[i].deg); m.phaseAfter.push_back (pa[i].deg); m.cohBefore.push_back (pb[i].coherence); }
    }
    return m;
}

//==============================================================================
struct Verdict { std::string result; std::vector<std::string> reasons; };

inline std::string fmt (double v, int d = 2) { std::ostringstream o; o.setf (std::ios::fixed); o.precision (d); o << v; return o.str(); }

// 4.1 (improvement / no_improvement / degraded)
inline Verdict judgePair (const PairMetrics& m)
{
    const auto& t = thr();
    Verdict v;
    double gain = m.idxHitAfter - m.idxHitBefore;
    if (mut ("verdict_sign")) gain = -gain;
    auto worse = [&] (const std::vector<double>& d, const char* what)
    {
        for (size_t i = 0; i < d.size(); ++i)
            if (std::isfinite (d[i]) && d[i] < -t.maxBandLossDb)
                v.reasons.push_back (std::string (what) + " " + fmt (m.bandFc[i], 0) + " Hz " + fmt (d[i]) + " dB");
    };
    worse (m.bandHitDelta, "M2 hit band");
    worse (m.bandBetweenDelta, "M2 between band");
    for (size_t i = 0; i < m.bassDelta.size(); ++i)
        if (std::isfinite (m.bassDelta[i]) && std::abs (m.bassDelta[i]) > t.maxBassTimbreDb)
            v.reasons.push_back ("M4 bass timbre " + fmt (m.bandFc[i], 0) + " Hz " + fmt (m.bassDelta[i]) + " dB");
    if (m.peakDropDb > t.maxPeakDropDb) v.reasons.push_back ("M5 peak drop " + fmt (m.peakDropDb) + " dB");
    if (m.attackSlowerMs > t.maxAttackSlowerMs) v.reasons.push_back ("M5 attack slower " + fmt (m.attackSlowerMs) + " ms");
    if (m.preRiseDb > t.maxPreRiseDb) v.reasons.push_back ("M5 pre-energy rise " + fmt (m.preRiseDb) + " dB");
    if (m.maxHfDelta > t.maxHfChangeDb) v.reasons.push_back ("M6 spectrum > 250 Hz " + fmt (m.maxHfDelta) + " dB");
    if (m.newClicks > 0) v.reasons.push_back ("M8 new clicks " + std::to_string (m.newClicks));
    if (! v.reasons.empty()) v.result = "degraded";
    else if (gain >= t.minGainDb) v.result = "improvement";
    else v.result = "no_improvement";
    v.reasons.insert (v.reasons.begin(), "M2 hit gain " + fmt (gain) + " dB");
    return v;
}

// 4.2 practically unchanged
inline bool practicallyUnchanged (const PairMetrics& m)
{
    const auto& t = thr();
    for (double d : m.bandHitDelta) if (std::isfinite (d) && std::abs (d) > t.unchangedM2Db) return false;
    for (double d : m.bandBetweenDelta) if (std::isfinite (d) && std::abs (d) > t.unchangedM2Db) return false;
    for (double d : m.bassDelta) if (std::isfinite (d) && std::abs (d) > t.unchangedM4Db) return false;
    if (std::abs (m.peakDropDb) > t.unchangedPeakDb) return false;
    if (std::abs (m.attackSlowerMs) > t.unchangedAttackMs) return false;
    return m.newClicks == 0;
}

// v2 proposal: how much FOLLOW changes the track BETWEEN hits, measured against the static
// result T1: 10 log10( E[(B_follow - B_t1)^2] / E[B_t1^2] ) over the between-hits mask.
// (The between-hits summation index is blind to this: the kick is nearly silent there.)
inline double betweenResidualDb (const Vec& reference, const Vec& processed, const std::vector<char>& mask)
{
    double r = 0.0, e = 0.0;
    for (size_t i = 0; i < reference.size(); ++i)
        if (mask[i] == 0) { const double d = processed[i] - reference[i]; r += d * d; e += reference[i] * reference[i]; }
    return e > 0.0 ? db10 (r / e) : NaN;
}

// 4.3 FOLLOW (relative to the unprocessed pair) and vs static T1
struct FollowVerdict { double shareWorse = NaN, worstDb = NaN; bool pass = false, betterThanStatic = false, residualOk = true; };
inline FollowVerdict judgeFollow (const PairMetrics& follow, const PairMetrics* staticT1, double betweenResidual = NaN)
{
    const auto& t = thr();
    FollowVerdict f;
    int worse = 0, n = 0; double worst = 0.0;
    for (size_t i = 0; i < follow.perHitBefore.size(); ++i)
    {
        const double d = follow.perHitAfter[i] - follow.perHitBefore[i];
        if (! std::isfinite (d)) continue;
        ++n; if (d < -t.followWorseDb) ++worse;
        worst = std::min (worst, d);
    }
    f.shareWorse = n > 0 ? (double) worse / n : NaN;
    f.worstDb = worst;
    bool between = std::abs (follow.idxBetweenAfter - follow.idxBetweenBefore) <= t.unchangedM2Db;
    for (double d : follow.bassDelta) if (std::isfinite (d) && std::abs (d) > t.unchangedM4Db) between = false;
    f.residualOk = ! std::isfinite (betweenResidual) || betweenResidual <= t.followMaxBetweenResidualDb;
    f.pass = n > 0 && f.shareWorse <= t.followMaxShareWorse && worst >= -t.followHardWorseDb && between && f.residualOk;
    if (staticT1 != nullptr)
        f.betterThanStatic = median (follow.perHitAfter) > median (staticT1->perHitAfter);
    return f;
}

//==============================================================================
// 4.4 stereo: per third octave 20 Hz - 20 kHz.
struct StereoMetrics
{
    std::vector<double> fc, mlBefore, mlAfter, widthBefore, widthAfter, lDelta, rDelta, balDelta;
    std::vector<char> judged;
};

inline StereoMetrics stereoMetrics (const Vec& L, const Vec& R, const Vec& L2, const Vec& R2, double sr)
{
    StereoMetrics s;
    auto bands = thirdOctaves (20.0, 20000.0);
    bands.erase (std::remove_if (bands.begin(), bands.end(), [sr] (const Band& b) { return b.hi > 0.5 * sr; }), bands.end());
    std::vector<std::pair<double, double>> e;
    for (const auto& b : bands) e.push_back ({ b.lo, b.hi });
    const auto l = bandpassMany (L, sr, e), r = bandpassMany (R, sr, e), l2 = bandpassMany (L2, sr, e), r2 = bandpassMany (R2, sr, e);
    double top = 0.0;
    for (size_t i = 0; i < bands.size(); ++i) top = std::max (top, meanSquare (l[i]) + meanSquare (r[i]));
    for (size_t i = 0; i < bands.size(); ++i)
    {
        const auto a = stereoFigures (l[i], r[i]), b = stereoFigures (l2[i], r2[i]);
        s.fc.push_back (bands[i].fc);
        s.mlBefore.push_back (a.monoLossDb); s.mlAfter.push_back (b.monoLossDb);
        s.widthBefore.push_back (a.widthDb); s.widthAfter.push_back (b.widthDb);
        s.lDelta.push_back (db10 (meanSquare (l2[i]) / std::max (meanSquare (l[i]), 1e-300)));
        s.rDelta.push_back (db10 (meanSquare (r2[i]) / std::max (meanSquare (r[i]), 1e-300)));
        s.balDelta.push_back (b.balanceDb - a.balanceDb);
        s.judged.push_back (db10 ((meanSquare (l[i]) + meanSquare (r[i])) / std::max (top, 1e-300)) >= thr().bandFloorDb ? 1 : 0);
    }
    return s;
}

// improved / unchanged / unnecessary_change / no_gain / degraded
inline Verdict judgeStereo (const StereoMetrics& s)
{
    const auto& t = thr();
    Verdict v;
    bool problem = false, gained = false, changed = false;
    auto finiteOr = [] (double x, double f) { return std::isfinite (x) ? x : f; };
    for (size_t i = 0; i < s.fc.size(); ++i)
    {
        if (! s.judged[i]) continue;
        const double mb = finiteOr (s.mlBefore[i], -120.0), ma = finiteOr (s.mlAfter[i], -120.0);
        const double wb = finiteOr (s.widthBefore[i], -120.0), wa = finiteOr (s.widthAfter[i], -120.0);
        if (mb <= t.stereoProblemDb) problem = true;
        if (mb <= t.stereoProblemDb && ma - mb >= t.stereoMinGainDb) gained = true;
        const double dmax = std::max ({ std::abs (ma - mb), std::abs (wa - wb), std::abs (s.lDelta[i]), std::abs (s.rDelta[i]) });
        if (dmax > t.stereoUnchangedDb) changed = true;
        if (std::abs (s.lDelta[i]) > t.stereoMaxTimbreDb || std::abs (s.rDelta[i]) > t.stereoMaxTimbreDb)
            v.reasons.push_back ("timbre " + fmt (s.fc[i], 0) + " Hz L " + fmt (s.lDelta[i]) + " R " + fmt (s.rDelta[i]) + " dB");
        if (std::abs (s.balDelta[i]) > t.stereoMaxBalanceDb)
            v.reasons.push_back ("L/R balance " + fmt (s.fc[i], 0) + " Hz " + fmt (s.balDelta[i]) + " dB");
        if (s.fc[i] > 250.0 && std::abs (wa - wb) > t.stereoMaxHfWidthDb)
            v.reasons.push_back ("width > 250 Hz: " + fmt (s.fc[i], 0) + " Hz " + fmt (wa - wb) + " dB");
        if (ma - mb < -t.stereoMinGainDb)
            v.reasons.push_back ("mono loss worse " + fmt (s.fc[i], 0) + " Hz " + fmt (ma - mb) + " dB");
    }
    if (! v.reasons.empty()) v.result = "degraded";
    else if (! changed) v.result = "unchanged";
    else if (! problem) v.result = "unnecessary_change";
    else if (gained) v.result = "improved";
    else v.result = "no_gain";
    return v;
}

//==============================================================================
// M10 stability of three analyses
struct TaSolution { bool valid = false, invert = false; double delayMs = 0.0, rotationDeg = 0.0; };
inline bool stable (const std::vector<TaSolution>& s, std::string& why)
{
    const auto& t = thr();
    if (s.empty()) { why = "no analyses"; return false; }
    for (const auto& x : s) if (x.valid != s[0].valid) { why = "valid/invalid mix"; return false; }
    if (! s[0].valid) { why = "no recommendation in any window"; return true; }
    double dmin = 1e9, dmax = -1e9, rmin = 1e9, rmax = -1e9;
    for (const auto& x : s)
    {
        if (x.invert != s[0].invert) { why = "polarity differs"; return false; }
        dmin = std::min (dmin, x.delayMs); dmax = std::max (dmax, x.delayMs);
        rmin = std::min (rmin, x.rotationDeg); rmax = std::max (rmax, x.rotationDeg);
    }
    if (dmax - dmin > t.stabDelayMs) { why = "delay spread " + fmt (dmax - dmin, 3) + " ms"; return false; }
    if (rmax - rmin > t.stabRotationDeg) { why = "rotation spread " + fmt (rmax - rmin, 1) + " deg"; return false; }
    why = "ok";
    return true;
}
} // namespace vb
