// EXP-003: S-2 study - choosing the TRACK ALIGN correction by LF summation, kick attack and hit timing. RESEARCH ONLY.
// Nothing in source/ is changed; the plugin's analyzer is called read-only (PLUGIN reference rows) and the plugin is
// used only to render the chosen corrections for listening.
//
// Candidate family = the TRACK ALIGN family on the bench model of EXP-002 (GroupPrototype.h): bass heard as
// sign * AP_r(b)(t - s), s on a 12-sample grid that includes 0 (0.25 ms at 48 kHz), polarity +-1, first-order all-pass
// rotation r * 15 deg (0..165) at ONE centre frequency per file (median dominant bass frequency of the hits).
//
// Per hit h (onset o) and candidate c, on the sum kick + corrected bass:
//   lf       energy of the 20-150 Hz sum in [o - 10 ms, o + 150 ms]             (the M2 window of the plugin)
//   punch    peak |20-150 Hz sum| in [o, o + 50 ms]
//   click    peak |> 200 Hz sum| in [o, o + 50 ms]
//   attack   10-90 % rise time of the full-band envelope in [o, o + 50 ms]       (same definition as EXP-002 v2.6b)
//   centroid energy centre of the 20-150 Hz sum in [o - 10, o + 150 ms], ms after the onset
//   early    share of that energy in [o, o + 30 ms]                               (shape of the first 30 ms)
//   shape    correlation of the full-band envelope with the kick's own envelope in [o, o + 50 ms] (shape of the first 50 ms)
// Deltas are against candidate 0 (no correction). None of these figures is taken as proof of musical correctness.
#pragma once

namespace s2
{
using namespace vb;

enum Fig { fLf, fPunch, fClick, fAttack, fCentroid, fEarly, fShape, nFig };

// S-2 score weights (pre-registered 2026-12-05, before any real-audio run):
//   J = g * G_lf[dB] + punch * med dPunch[dB] + click * med dClick[dB] - attack * max(0, med dAttack[ms]) - centroid * |med dCentroid[ms]|
struct Weights { double g = 1.0, punch = 1.0, click = 1.0, attack = 1.0, centroid = 0.5; std::string name = "default"; };
// HYBRID admissibility limits (pre-registered; click/punch/attack = EXP-002 corrective plan 2.4 transient check, centroid new):
//   scope medians and every note group's medians: click drop <= click dB, punch drop <= punch dB, attack slower <= attack ms;
//   scope median |centroid shift| <= centroid ms
struct Limits { double click = 0.5, punch = 0.5, attack = 1.0, centroid = 2.0; std::string name = "default"; };

inline double attackMs (const std::vector<double>& env, double sr)
{
    double epk = 0; long ipk = 0;
    for (long i = 0; i < (long) env.size(); ++i) if (env[(size_t) i] > epk) { epk = env[(size_t) i]; ipk = i; }
    long t10 = ipk, t90 = ipk;
    while (t10 > 0 && env[(size_t) t10] > 0.1 * epk) --t10;
    while (t90 > 0 && env[(size_t) t90] > 0.9 * epk) --t90;
    return (double) (t90 - t10) / sr * 1000.0;
}

// analytic signal of x[a, b) computed on [a - g, b + g) (zero outside the signal), returned for [a, b)
inline std::vector<cd> localAnalytic (const Vec& x, long a, long b, long g)
{
    const long A = a - g, L = (b + g) - A, n = (long) x.size();
    const size_t N = nextPow2 ((size_t) (2 * L));
    std::vector<cd> X (N, cd (0, 0));
    for (long i = 0; i < L; ++i) { const long t = A + i; X[(size_t) i] = (t >= 0 && t < n) ? x[(size_t) t] : 0.0; }
    fft (X, false); X[0] = 0.0;
    for (size_t q = 1; q < N / 2; ++q) X[q] *= 2.0;
    for (size_t q = N / 2 + 1; q < N; ++q) X[q] = 0.0;
    fft (X, true);
    return std::vector<cd> (X.begin() + g, X.begin() + g + (b - a));
}

struct Model
{
    const proto::Pair* P = nullptr;
    double sr = 48000;
    long pre = 0, post = 0, w50 = 0, w30 = 0, Llf = 0;
    std::vector<proto::Cand> cands;                          // index 0 = no correction
    std::vector<std::vector<std::array<float, nFig>>> fig;   // [hit][cand]
    std::vector<std::vector<std::vector<float>>> bL;         // [hit][rotation] 20-150 Hz bass segment [o - pre - sMax, o + post - sMin)
    std::vector<std::vector<float>> refL;                    // [hit] reference bass 20-150 Hz in [o - pre, o + post) (known-answer pairs)
    bool hasRef = false;

    double delta (size_t h, size_t c, Fig f) const
    {
        const auto& a = fig[h][c]; const auto& z = fig[h][0];
        switch (f)
        {
            case fLf:       return db10 (a[fLf] / std::max (z[fLf], 1e-30f));
            case fPunch:    return db20 (a[fPunch] / std::max (z[fPunch], 1e-30f));
            case fClick:    return db20 (a[fClick] / std::max (z[fClick], 1e-30f));
            case fEarly:    return 100.0 * (a[fEarly] - z[fEarly]);      // percentage points
            default:        return (double) a[f] - (double) z[f];        // attack ms, centroid ms, shape (correlation)
        }
    }
    double candDelayMs (size_t c) const { return cands[c].s * 1000.0 / sr; }
    double candRotDeg (size_t c) const { return cands[c].r * P->rotStep; }
    double cost (size_t c) const { return std::abs (cands[c].s) * 1000.0 / sr + cands[c].r * P->rotStep / 30.0; }
    std::string candStr (size_t c) const
    {
        std::ostringstream o; o.setf (std::ios::fixed); o.precision (2);
        o << candDelayMs (c) << " ms / rot " << (int) candRotDeg (c) << " / " << (cands[c].sign < 0 ? "inv" : "norm");
        return o.str();
    }
    // LF energy of the bass difference between two candidates over the given hits, relative to the uncorrected bass (dB)
    double effectDistanceDb (size_t c1, size_t c2, const std::vector<size_t>& hs) const
    {
        const auto& a = cands[c1]; const auto& b = cands[c2];
        const long span = pre + post; double num = 0, den = 0;
        for (size_t h : hs)
        {
            if (! P->valid[h]) continue;
            const auto& x1 = bL[h][(size_t) a.r]; const auto& x2 = bL[h][(size_t) b.r]; const auto& x0 = bL[h][0];
            for (long i = 0; i < span; ++i)
            {
                const double v1 = a.sign * x1[(size_t) (i + P->sMax - a.s)], v2 = b.sign * x2[(size_t) (i + P->sMax - b.s)], v0 = x0[(size_t) (i + P->sMax)];
                num += (v1 - v2) * (v1 - v2); den += v0 * v0;
            }
        }
        return den > 0 ? db10 (num / den) : NaN;
    }
    // known-answer pairs: LF energy of (corrected bass - reference bass) relative to the reference (dB); -inf = exact
    double restorationDb (size_t c, const std::vector<size_t>& hs) const
    {
        if (! hasRef) return NaN;
        const auto& a = cands[c]; const long span = pre + post; double num = 0, den = 0;
        for (size_t h : hs)
        {
            if (! P->valid[h]) continue;
            const auto& x = bL[h][(size_t) a.r];
            for (long i = 0; i < span; ++i) { const double v = a.sign * x[(size_t) (i + P->sMax - a.s)], r = refL[h][(size_t) i]; num += (v - r) * (v - r); den += r * r; }
        }
        return den > 0 ? db10 (num / den) : NaN;
    }
};

// K, B: kick and bass (mono, full band) - the same signals that built P. ref: optional reference bass (mono).
inline Model build (const proto::Pair& P, const Vec* ref)
{
    Model m; m.P = &P; m.sr = P.sr;
    const double sr = P.sr;
    m.pre = std::lround (0.010 * sr); m.post = std::lround (0.150 * sr); m.w50 = std::lround (0.050 * sr); m.w30 = std::lround (0.030 * sr);
    m.Llf = m.pre + m.post + P.sMax - P.sMin;
    // candidates: (0, 0, +1) first, then the full family on a 12-sample grid that contains 0
    m.cands.push_back (proto::Cand {});
    const int k0 = (int) std::ceil (P.sMin / 12.0), k1 = (int) std::floor (P.sMax / 12.0);
    for (int r = 0; r < P.nRot; ++r) for (int sign : { 1, -1 }) for (int k = k0; k <= k1; ++k)
        if (! (r == 0 && sign == 1 && k == 0)) m.cands.push_back (proto::Cand { r, 12 * k, sign });
    const size_t nh = P.onset.size(), nc = m.cands.size();
    m.fig.assign (nh, std::vector<std::array<float, nFig>> (nc));
    m.bL.assign (nh, std::vector<std::vector<float>> ((size_t) P.nRot));
    const long n = (long) P.Kfull.size();
    const Vec bLF = bandpass (P.Bfull, sr, 20.0, 150.0), bHP = bandpass (P.Bfull, sr, 200.0, 0.45 * sr);
    if (ref != nullptr)
    {
        m.hasRef = true;
        const Vec rLF = bandpass (*ref, sr, 20.0, 150.0);
        m.refL.assign (nh, std::vector<float> ((size_t) (m.pre + m.post), 0.0f));
        for (size_t h = 0; h < nh; ++h)
            for (long i = 0; i < m.pre + m.post; ++i) { const long t = P.onset[h] - m.pre + i; m.refL[h][(size_t) i] = (t >= 0 && t < (long) rLF.size()) ? (float) rLF[(size_t) t] : 0.0f; }
    }
    // kick parts per hit
    std::vector<Vec> kL (nh), kH (nh); std::vector<std::vector<cd>> kA (nh);
    for (size_t h = 0; h < nh; ++h)
    {
        const long o = P.onset[h];
        kL[h].assign ((size_t) (m.pre + m.post), 0.0); kH[h].assign ((size_t) m.w50, 0.0);
        for (long i = 0; i < m.pre + m.post; ++i) { const long t = o - m.pre + i; if (t >= 0 && t < n) kL[h][(size_t) i] = P.Klp[(size_t) t]; }
        for (long i = 0; i < m.w50; ++i) { const long t = o + i; if (t >= 0 && t < n) kH[h][(size_t) i] = P.Khp[(size_t) t]; }
        kA[h] = localAnalytic (P.Kfull, o, o + m.w50, m.w50);
    }
    // index of each candidate per (r, sign) row
    std::vector<std::vector<size_t>> rowCands ((size_t) (2 * P.nRot));
    for (size_t c = 0; c < nc; ++c) rowCands[(size_t) (2 * m.cands[c].r + (m.cands[c].sign < 0 ? 1 : 0))].push_back (c);
    const long Lhp = m.w50 + P.sMax - P.sMin;
    std::vector<double> env ((size_t) m.w50), kenv ((size_t) m.w50);
    for (int r = 0; r < P.nRot; ++r)
    {
        const double a = P.rotA[(size_t) r];
        const Vec Bf = r == 0 ? P.Bfull : proto::allpass (P.Bfull, a), BL = r == 0 ? bLF : proto::allpass (bLF, a), BH = r == 0 ? bHP : proto::allpass (bHP, a);
        for (size_t h = 0; h < nh; ++h)
        {
            const long o = P.onset[h];
            auto& seg = m.bL[h][(size_t) r]; seg.assign ((size_t) m.Llf, 0.0f);
            for (long i = 0; i < m.Llf; ++i) { const long t = o - m.pre - P.sMax + i; if (t >= 0 && t < n) seg[(size_t) i] = (float) BL[(size_t) t]; }
            Vec hp ((size_t) Lhp, 0.0);
            for (long i = 0; i < Lhp; ++i) { const long t = o - P.sMax + i; if (t >= 0 && t < n) hp[(size_t) i] = BH[(size_t) t]; }
            const auto bA = localAnalytic (Bf, o - P.sMax, o + m.w50 - P.sMin, m.w50);
            for (long q = 0; q < m.w50; ++q) kenv[(size_t) q] = std::abs (kA[h][(size_t) q]);
            for (int sg = 0; sg < 2; ++sg)
                for (size_t c : rowCands[(size_t) (2 * r + sg)])
                {
                    const auto& cc = m.cands[c]; const double sign = cc.sign;
                    const long off = P.sMax - cc.s;
                    double E = 0, Ec = 0, E30 = 0, punch = 0;
                    for (long i = 0; i < m.pre + m.post; ++i)
                    {
                        const double v = kL[h][(size_t) i] + sign * seg[(size_t) (i + off)], e = v * v;
                        E += e; Ec += e * (double) (i - m.pre);
                        if (i >= m.pre && i < m.pre + m.w50) { punch = std::max (punch, std::abs (v)); if (i < m.pre + m.w30) E30 += e; }
                    }
                    double click = 0;
                    for (long q = 0; q < m.w50; ++q) click = std::max (click, std::abs (kH[h][(size_t) q] + sign * hp[(size_t) (q + off)]));
                    double se = 0, sk = 0, see = 0, skk = 0, sek = 0;
                    for (long q = 0; q < m.w50; ++q)
                    {
                        const double e = std::abs (kA[h][(size_t) q] + sign * bA[(size_t) (q + off)]); env[(size_t) q] = e;
                        const double kk = kenv[(size_t) q]; se += e; sk += kk; see += e * e; skk += kk * kk; sek += e * kk;
                    }
                    const double N = (double) m.w50, cov = sek - se * sk / N, ve = see - se * se / N, vk = skk - sk * sk / N;
                    auto& f = m.fig[h][c];
                    f[fLf] = (float) E; f[fPunch] = (float) punch; f[fClick] = (float) click; f[fAttack] = (float) attackMs (env, sr);
                    f[fCentroid] = (float) (E > 0 ? Ec / E / sr * 1000.0 : 0.0); f[fEarly] = (float) (E > 0 ? E30 / E : 0.0);
                    f[fShape] = (float) (ve > 0 && vk > 0 ? cov / std::sqrt (ve * vk) : 0.0);
                }
        }
    }
    return m;
}

//==============================================================================
struct Agg
{
    double G = NaN, punch = NaN, click = NaN, attack = NaN, centroid = NaN, early = NaN, shape = NaN, shareLfBetter = NaN;
    int n = 0;
    std::map<std::string, std::array<double, 4>> note;   // pooled LF dB, median dPunch, dClick, dAttack
};

inline Agg aggregate (const Model& m, size_t c, const std::vector<size_t>& hs, bool withNotes)
{
    Agg a; double ec = 0, e0 = 0; int better = 0;
    std::array<Vec, nFig> d; std::map<std::string, std::array<Vec, 3>> g; std::map<std::string, std::pair<double, double>> ge;
    for (size_t h : hs)
    {
        if (! m.P->valid[h]) continue;
        ++a.n; ec += m.fig[h][c][fLf]; e0 += m.fig[h][0][fLf];
        if (m.fig[h][c][fLf] > m.fig[h][0][fLf]) ++better;
        for (int f = 1; f < nFig; ++f) d[(size_t) f].push_back (m.delta (h, c, (Fig) f));
        if (withNotes)
        {
            const auto& nn = m.P->note[h];
            g[nn][0].push_back (d[fPunch].back()); g[nn][1].push_back (d[fClick].back()); g[nn][2].push_back (d[fAttack].back());
            ge[nn].first += m.fig[h][c][fLf]; ge[nn].second += m.fig[h][0][fLf];
        }
    }
    if (a.n == 0) return a;
    a.G = db10 (ec / e0); a.shareLfBetter = (double) better / a.n;
    a.punch = median (d[fPunch]); a.click = median (d[fClick]); a.attack = median (d[fAttack]);
    a.centroid = median (d[fCentroid]); a.early = median (d[fEarly]); a.shape = median (d[fShape]);
    for (auto& [nn, v] : g) a.note[nn] = { db10 (ge[nn].first / ge[nn].second), median (v[0]), median (v[1]), median (v[2]) };
    return a;
}

struct Decision { std::string strategy, variant, verdict; size_t pick = 0, applied = 0; double score = NaN; int admissible = -1; };

// common tie-break of TrackAlignAnalyzer (emulated): within `tol` of the best score, normal polarity first, then the
// smallest intervention (|shift| ms + rotation / 30 deg per ms)
inline size_t simplest (const Model& m, const std::vector<double>& score, const std::vector<char>& ok, double tol)
{
    double best = -1e18; for (size_t c = 0; c < score.size(); ++c) if (ok[c] && std::isfinite (score[c])) best = std::max (best, score[c]);
    size_t pick = 0; bool have = false;
    for (size_t c = 0; c < score.size(); ++c)
    {
        if (! ok[c] || ! std::isfinite (score[c]) || score[c] < best - tol) continue;
        if (! have) { pick = c; have = true; continue; }
        const auto& a = m.cands[c]; const auto& p = m.cands[pick];
        if ((a.sign > 0 && p.sign < 0) || (a.sign == p.sign && m.cost (c) < m.cost (pick))) pick = c;
    }
    return pick;
}

inline std::string verdictOf (const Model& m, size_t pick, double gain, double share)
{
    const auto& c = m.cands[pick];
    const bool base = c.r == 0 && c.sign > 0 && std::abs (c.s) * 1000.0 / m.sr < 0.05;
    return base ? "AlreadyAligned" : gain < 0.5 ? "NoSafeImprovement" : share < 0.6 ? "NoStableSolution" : "Result";
}

struct ScopeCache { std::vector<Agg> agg; };

inline ScopeCache scope (const Model& m, const std::vector<size_t>& hs)
{
    ScopeCache s; s.agg.resize (m.cands.size());
    for (size_t c = 0; c < m.cands.size(); ++c) s.agg[c] = aggregate (m, c, hs, true);
    return s;
}

// A. BASELINE: max pooled LF energy, simplest within 0.3 dB, verdict rules minGain 0.5 dB / minConsistency 0.6
inline Decision decideBaseline (const Model& m, const ScopeCache& S)
{
    Decision d; d.strategy = "BASELINE"; d.variant = "default";
    std::vector<double> sc (m.cands.size()); std::vector<char> ok (m.cands.size(), 1);
    for (size_t c = 0; c < sc.size(); ++c) sc[c] = S.agg[c].G;
    if (S.agg[0].n == 0) { d.verdict = "NoHits"; return d; }
    d.pick = simplest (m, sc, ok, 0.3); d.score = sc[d.pick];
    d.verdict = verdictOf (m, d.pick, S.agg[d.pick].G, S.agg[d.pick].shareLfBetter);
    d.applied = d.verdict == "Result" ? d.pick : 0;
    return d;
}

// B. S-2: maximise J (weights above); simplest within 0.3 of J; verdict: J gain < 0.5 -> NoSafeImprovement,
// share of hits with per-hit J > 0 below 0.6 -> NoStableSolution
inline Decision decideS2 (const Model& m, const ScopeCache& S, const std::vector<size_t>& hs, const Weights& w)
{
    Decision d; d.strategy = "S2"; d.variant = w.name;
    if (S.agg[0].n == 0) { d.verdict = "NoHits"; return d; }
    std::vector<double> sc (m.cands.size()); std::vector<char> ok (m.cands.size(), 1);
    for (size_t c = 0; c < sc.size(); ++c)
    {
        const auto& a = S.agg[c];
        sc[c] = w.g * a.G + w.punch * a.punch + w.click * a.click - w.attack * std::max (0.0, a.attack) - w.centroid * std::abs (a.centroid);
    }
    d.pick = simplest (m, sc, ok, 0.3); d.score = sc[d.pick];
    int pos = 0, n = 0;
    for (size_t h : hs)
    {
        if (! m.P->valid[h]) continue;
        ++n;
        const double j = w.g * m.delta (h, d.pick, fLf) + w.punch * m.delta (h, d.pick, fPunch) + w.click * m.delta (h, d.pick, fClick)
                       - w.attack * std::max (0.0, m.delta (h, d.pick, fAttack)) - w.centroid * std::abs (m.delta (h, d.pick, fCentroid));
        if (j > 0) ++pos;
    }
    d.verdict = verdictOf (m, d.pick, d.score, n ? (double) pos / n : 0.0);
    d.applied = d.verdict == "Result" ? d.pick : 0;
    return d;
}

inline bool admissible (const Agg& a, const Limits& L)
{
    if (a.n == 0) return false;
    if (a.click < -L.click || a.punch < -L.punch || a.attack > L.attack || std::abs (a.centroid) > L.centroid) return false;
    for (auto& [nn, v] : a.note) if (v[1] < -L.punch || v[2] < -L.click || v[3] > L.attack) return false;
    return true;
}

// C. HYBRID: drop candidates with a clear attack / timing loss (scope or any note group), then BASELINE among the rest
inline Decision decideHybrid (const Model& m, const ScopeCache& S, const Limits& L)
{
    Decision d; d.strategy = "HYBRID"; d.variant = L.name;
    if (S.agg[0].n == 0) { d.verdict = "NoHits"; return d; }
    std::vector<double> sc (m.cands.size()); std::vector<char> ok (m.cands.size(), 0);
    int nOk = 0;
    for (size_t c = 0; c < sc.size(); ++c) { sc[c] = S.agg[c].G; ok[c] = (c == 0 || admissible (S.agg[c], L)) ? 1 : 0; nOk += ok[c]; }
    d.admissible = nOk;
    d.pick = simplest (m, sc, ok, 0.3); d.score = sc[d.pick];
    d.verdict = verdictOf (m, d.pick, S.agg[d.pick].G, S.agg[d.pick].shareLfBetter);
    d.applied = d.verdict == "Result" ? d.pick : 0;
    return d;
}

inline std::vector<Weights> weightVariants()
{
    std::vector<Weights> v; v.push_back (Weights {});
    const char* names[] = { "g", "punch", "click", "attack", "centroid" };
    for (int k = 0; k < 5; ++k)
        for (double f : { 0.0, 0.5, 2.0 })
        {
            Weights w; double* p[] = { &w.g, &w.punch, &w.click, &w.attack, &w.centroid };
            *p[k] *= f;
            std::ostringstream o; o << names[k] << "x" << f; w.name = o.str();
            v.push_back (w);
        }
    return v;
}
inline std::vector<Limits> limitVariants()
{
    std::vector<Limits> v; v.push_back (Limits {});
    Limits a; a.click *= 0.5; a.punch *= 0.5; a.attack *= 0.5; a.centroid *= 0.5; a.name = "strict_x0.5"; v.push_back (a);
    Limits b; b.click *= 2; b.punch *= 2; b.attack *= 2; b.centroid *= 2; b.name = "loose_x2"; v.push_back (b);
    Limits c; c.centroid = 1e9; c.name = "no_centroid"; v.push_back (c);
    // POST-HOC (added 2026-12-05 after the first real-audio run, k3b_clean): the 10-90 % attack figure switches between
    // a click-dominated and an LF-dominated envelope peak (tens of ms); this variant drops the attack limit
    Limits d; d.attack = 1e9; d.name = "no_attack_posthoc"; v.push_back (d);
    return v;
}
} // namespace s2
