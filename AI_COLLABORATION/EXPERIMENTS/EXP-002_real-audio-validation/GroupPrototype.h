// EXP-002 bench v2.6: PROTOTYPE of the corrective plan, step 1 (reports/CORRECTIVE_PLAN.md, section 4.1).
// Measurement only - the plugin is NOT changed and NOT called here.
//
// For a kick/bass pair it evaluates static corrections (shift s, polarity, LF all-pass rotation at one
// centre frequency - the same correction family as TRACK ALIGN) on every kick hit, groups the hits by
// the dominant bass note, and compares two decision rules on several analysis scopes:
//   "current-like": energy summed over all hits of the scope, near-best simplest candidate (emulation of
//                   TrackAlignAnalyzer's choice; not the plugin itself)
//   "proposed":     the same, but a candidate is admissible only if no note group loses > 1 dB and
//                   <= 10 % of hits lose > 0.5 dB; a note group that cancels (index <= -2 dB) and could be
//                   fixed (>= +1.5 dB) without an admissible candidate gives NOTE_CONFLICT instead of
//                   AlreadyAligned / NoSafeImprovement.
// Each chosen correction is then evaluated on the WHOLE song (all hits, per note).
#pragma once

namespace proto
{
using namespace vb;

struct Cand { int r = 0; int s = 0; int sign = 1; };
struct Pair;
inline std::string candStr (const Pair& p, const Cand& c);   // rotation index, shift in samples (bass heard as b(t - s)), polarity

// first-order all-pass (a + z^-1)/(1 + a z^-1) whose phase at fc is -deg (0 < deg < 180)
inline double allpassForDeg (double deg, double fc, double sr)
{
    const double w = 2.0 * PI * fc / sr;
    auto ph = [w] (double a) { const cd z1 = std::polar (1.0, -w); return -std::arg ((a + z1) / (1.0 + a * z1)) * 180.0 / PI; };  // 0 at a=1 .. 180 at a=-1
    double lo = -0.999999, hi = 0.999999;
    for (int i = 0; i < 80; ++i) { const double m = 0.5 * (lo + hi); if (ph (m) > deg) lo = m; else hi = m; }
    return 0.5 * (lo + hi);
}
inline Vec allpass (const Vec& x, double a)
{
    Vec y (x.size()); double x1 = 0, y1 = 0;
    for (size_t i = 0; i < x.size(); ++i) { y[i] = a * x[i] + x1 - a * y1; x1 = x[i]; y1 = y[i]; }
    return y;
}

inline double dominantHz (const Vec& b, long a, long e, double sr)
{
    a = std::max (0L, a); e = std::min ((long) b.size(), e);
    const long n = e - a; if (n < 64) return NaN;
    double best = -1, bf = NaN;
    for (double f = 30.0; f <= 150.0; f += 0.5)
    {
        double c = 0, s = 0; const double st = 2 * PI * f / sr;
        for (long k = 0; k < n; ++k) { const double w = 0.5 - 0.5 * std::cos (2 * PI * k / (n - 1)); const double v = b[(size_t) (a + k)] * w; c += v * std::cos (st * k); s += v * std::sin (st * k); }
        if (c * c + s * s > best) { best = c * c + s * s; bf = f; }
    }
    return bf;
}
inline std::string noteName (double f)
{
    if (! std::isfinite (f)) return "?";
    static const char* n[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
    const int m = (int) std::lround (12.0 * std::log2 (f / 440.0)) + 69;
    return std::string (n[((m % 12) + 12) % 12]) + std::to_string (m / 12 - 1);
}

struct Pair
{
    double sr = 48000; int nRot = 12; double rotStep = 15.0, fc = 60.0; int sMin = 0, sMax = 0;
    std::vector<double> onsetS, Ek; std::vector<std::string> note; std::vector<char> valid;
    std::vector<long> onset;                        // samples
    Vec Kfull, Bfull, Khp, Klp;                     // full-band, > 200 Hz, 20-150 Hz kick; full-band bass
    std::vector<double> rotA;                        // all-pass coefficient per rotation index (0 = none)
    // per hit, per rotation, per shift: C and Em
    std::vector<std::vector<std::vector<float>>> C, Em;
    int nS() const { return sMax - sMin + 1; }
    double T (size_t h, const Cand& c) const { return Ek[h] + Em[h][(size_t) c.r][(size_t) (c.s - sMin)] + 2.0 * c.sign * C[h][(size_t) c.r][(size_t) (c.s - sMin)]; }
    double Eb (size_t h, const Cand& c) const { return Em[h][(size_t) c.r][(size_t) (c.s - sMin)]; }
    double idx (size_t h, const Cand& c) const { return db10 (T (h, c) / (Ek[h] + Eb (h, c))); }
};

// windowShiftMs (v2.7, I-2 stability check): the per-hit analysis window [onset - 10 ms, onset + 150 ms] is moved by this
// amount; hit detection, notes and everything else stay the same. 0 = identical to v2.6.
inline Pair build (const Vec& K, const Vec& B, double sr, double windowShiftMs = 0.0)
{
    Pair p; p.sr = sr;
    p.sMin = -(int) std::lround (0.015 * sr); p.sMax = (int) std::lround (0.030 * sr);
    const auto hits = detectHits (K, sr);
    const Vec k = bandpass (K, sr, 20.0, 150.0), b = bandpass (B, sr, 20.0, 150.0);
    p.Kfull = K; p.Bfull = B; p.Klp = k; p.Khp = bandpass (K, sr, 200.0, 0.45 * sr);
    for (const auto& h : hits) p.onset.push_back (h.onset);
    // centre of the rotation: median dominant bass frequency over the hits (TRACK ALIGN uses the strongest common LF component)
    Vec fs;
    for (const auto& h : hits)
    {
        const double f = dominantHz (B, h.onset - (long) (0.010 * sr), h.onset + (long) (0.150 * sr), sr);
        p.onsetS.push_back (h.onset / sr); p.note.push_back (noteName (f)); if (std::isfinite (f)) fs.push_back (f);
    }
    p.fc = fs.empty() ? 60.0 : median (fs);
    std::vector<Vec> br ((size_t) p.nRot);
    for (int r = 0; r < p.nRot; ++r)
    {
        p.rotA.push_back (r == 0 ? 0.0 : allpassForDeg (r * p.rotStep, p.fc, sr));
        br[(size_t) r] = r == 0 ? b : allpass (b, p.rotA.back());
    }
    const long pre = (long) (0.010 * sr), post = (long) (0.150 * sr), L = pre + post;
    double ebMax = 0; std::vector<double> eb0;
    p.C.resize (hits.size()); p.Em.resize (hits.size());
    for (size_t h = 0; h < hits.size(); ++h)
    {
        const long i0 = hits[h].onset - pre + (long) std::lround (windowShiftMs * 0.001 * sr);
        double ek = 0; for (long i = i0; i < i0 + L; ++i) if (i >= 0 && i < (long) k.size()) ek += k[(size_t) i] * k[(size_t) i];
        p.Ek.push_back (ek);
        p.C[h].resize ((size_t) p.nRot); p.Em[h].resize ((size_t) p.nRot);
        for (int r = 0; r < p.nRot; ++r)
        {
            const Vec& x = br[(size_t) r];
            // segment of the bass that can be heard in the window for any shift: [i0 - sMax, i0 + L - sMin)
            const long a0 = i0 - p.sMax, a1 = i0 + L - p.sMin, segLen = a1 - a0;
            const size_t N = nextPow2 ((size_t) (segLen + L));
            std::vector<cd> KA (N, cd (0, 0)), BA (N, cd (0, 0));
            for (long i = 0; i < L; ++i) { const long j = i0 + i; KA[(size_t) i] = (j >= 0 && j < (long) k.size()) ? k[(size_t) j] : 0.0; }
            Vec seg ((size_t) segLen, 0.0);
            for (long i = 0; i < segLen; ++i) { const long j = a0 + i; seg[(size_t) i] = (j >= 0 && j < (long) x.size()) ? x[(size_t) j] : 0.0; BA[(size_t) i] = seg[(size_t) i]; }
            fft (KA, false); fft (BA, false);
            for (size_t q = 0; q < N; ++q) BA[q] = BA[q] * std::conj (KA[q]);
            fft (BA, true);      // BA[m] = sum_i k_w[i] * seg[i + m]
            Vec pref ((size_t) segLen + 1, 0.0);
            for (long i = 0; i < segLen; ++i) pref[(size_t) i + 1] = pref[(size_t) i] + seg[(size_t) i] * seg[(size_t) i];
            auto& Cv = p.C[h][(size_t) r]; auto& Ev = p.Em[h][(size_t) r];
            Cv.resize ((size_t) p.nS()); Ev.resize ((size_t) p.nS());
            for (int s = p.sMin; s <= p.sMax; ++s)
            {
                const long m = p.sMax - s;      // bass sample for window index i is x[i0 + i - s] = seg[i + sMax - s]
                Cv[(size_t) (s - p.sMin)] = (float) BA[(size_t) m].real();
                Ev[(size_t) (s - p.sMin)] = (float) (pref[(size_t) (m + L)] - pref[(size_t) m]);
            }
        }
        eb0.push_back (p.Em[h][0][(size_t) (0 - p.sMin)]); ebMax = std::max (ebMax, eb0.back());
    }
    for (size_t h = 0; h < hits.size(); ++h) p.valid.push_back (eb0[h] > ebMax * 1.0e-4 && p.Ek[h] > 0 ? 1 : 0);   // bass within 40 dB of its loudest hit
    return p;
}

struct Eval { double total = NaN, worstGroup = NaN, shareWorse = NaN; std::string worstNote; int n = 0; std::map<std::string, double> group; };

inline Eval evaluate (const Pair& p, const std::vector<size_t>& hs, const Cand& c)
{
    Eval e; const Cand base;
    double tc = 0, tb = 0; int worse = 0;
    std::map<std::string, std::pair<double, double>> g;
    for (size_t h : hs)
    {
        if (! p.valid[h]) continue;
        const double a = p.T (h, c), b0 = p.T (h, base);
        tc += a; tb += b0; ++e.n;
        if (p.idx (h, c) - p.idx (h, base) < -0.5) ++worse;
        g[p.note[h]].first += a; g[p.note[h]].second += b0;
    }
    if (e.n == 0) return e;
    e.total = db10 (tc / tb); e.shareWorse = (double) worse / e.n;
    e.worstGroup = 1e9;
    for (auto& [n, v] : g) { const double d = db10 (v.first / v.second); e.group[n] = d; if (d < e.worstGroup) { e.worstGroup = d; e.worstNote = n; } }
    return e;
}

inline double cost (const Pair& p, const Cand& c) { return std::abs (c.s) * 1000.0 / p.sr + c.r * p.rotStep / 30.0; }

struct Decision { std::string verdict; Cand c; Eval inScope; };

// current-like emulation (energy over the scope, near-best simplest, minConsistency 0.6, minGain 0.5)
inline Decision decideCurrent (const Pair& p, const std::vector<size_t>& hs)
{
    Decision d; std::vector<std::pair<Cand, Eval>> all;
    for (int r = 0; r < p.nRot; ++r) for (int sign : { 1, -1 }) for (int s = p.sMin; s <= p.sMax; s += 12)   // 0.25 ms grid
        all.push_back ({ Cand { r, s, sign }, evaluate (p, hs, Cand { r, s, sign }) });
    double best = -1e9; for (auto& a : all) if (std::isfinite (a.second.total)) best = std::max (best, a.second.total);
    if (best < -1e8) { d.verdict = "NoHits"; return d; }
    const std::pair<Cand, Eval>* pick = nullptr;
    for (auto& a : all)
    {
        if (! std::isfinite (a.second.total) || a.second.total < best - 0.3) continue;
        if (! pick || (a.first.sign > 0 && pick->first.sign < 0) || (a.first.sign == pick->first.sign && cost (p, a.first) < cost (p, pick->first))) pick = &a;
    }
    d.c = pick->first; d.inScope = pick->second;
    int improved = 0, n = 0; const Cand base;
    for (size_t h : hs) if (p.valid[h]) { ++n; if (p.T (h, d.c) > p.T (h, base)) ++improved; }
    const bool baseline = d.c.r == 0 && d.c.sign > 0 && std::abs (d.c.s) * 1000.0 / p.sr < 0.05;
    d.verdict = baseline ? "AlreadyAligned" : d.inScope.total < 0.5 ? "NoSafeImprovement" : (double) improved / std::max (1, n) < 0.6 ? "NoStableSolution" : "Result";
    return d;
}

inline Decision decideProposed (const Pair& p, const std::vector<size_t>& hs)
{
    Decision d; std::vector<std::pair<Cand, Eval>> all;
    for (int r = 0; r < p.nRot; ++r) for (int sign : { 1, -1 }) for (int s = p.sMin; s <= p.sMax; s += 12)
        all.push_back ({ Cand { r, s, sign }, evaluate (p, hs, Cand { r, s, sign }) });
    const Eval base = evaluate (p, hs, Cand {});
    if (base.n == 0) { d.verdict = "NoHits"; return d; }
    // conflict groups: cancelling at baseline (group index <= -2 dB) and fixable by some candidate (>= +1.5 dB)
    std::map<std::string, std::pair<double, double>> gi;     // baseline group index
    for (size_t h : hs) if (p.valid[h]) { const Cand b0; gi[p.note[h]].first += p.T (h, b0); gi[p.note[h]].second += p.Ek[h] + p.Eb (h, b0); }
    bool conflict = false;
    for (auto& [n, v] : gi)
        if (db10 (v.first / v.second) <= -2.0)
            for (auto& a : all) if (a.second.group.count (n) && a.second.group.at (n) >= 1.5) { conflict = true; break; }
    double best = -1e9;
    for (auto& a : all) if (std::isfinite (a.second.total) && a.second.worstGroup >= -1.0 && a.second.shareWorse <= 0.10) best = std::max (best, a.second.total);
    const std::pair<Cand, Eval>* pick = nullptr;
    for (auto& a : all)
    {
        // near-best simplest, but never below the 0.5 dB worth-a-change level when a worthwhile candidate exists
        const double floorDb = best >= 0.5 ? std::max (best - 0.3, 0.5) : best - 0.3;
        if (! std::isfinite (a.second.total) || a.second.worstGroup < -1.0 || a.second.shareWorse > 0.10 || a.second.total < floorDb) continue;
        if (! pick || (a.first.sign > 0 && pick->first.sign < 0) || (a.first.sign == pick->first.sign && cost (p, a.first) < cost (p, pick->first))) pick = &a;
    }
    if (pick) { d.c = pick->first; d.inScope = pick->second; }
    const bool baseline = ! pick || (d.c.r == 0 && d.c.sign > 0 && std::abs (d.c.s) * 1000.0 / p.sr < 0.05);
    if (! baseline && d.inScope.total >= 0.5) d.verdict = "Result";
    else if (conflict) { d.verdict = "NOTE_CONFLICT"; d.c = Cand {}; d.inScope = base; }
    else d.verdict = baseline ? "AlreadyAligned" : "NoSafeImprovement";
    if (d.verdict != "Result") { d.c = Cand {}; d.inScope = base; }
    return d;
}

//==============================================================================
// v2.6b: transient check (corrective plan 2.4). Per hit, on the full sum kick + corrected bass:
//   click = peak of the > 200 Hz part in [onset, onset + 50 ms]; punch = peak of the 20-150 Hz part in the same
//   window; attack = 10-90 % rise of the envelope of the full sum (same definition as M5, window [onset, +50 ms]).
// Changes are relative to the uncorrected sum. Admissible: in every note group of the scope the median
// click drop <= 0.5 dB, punch drop <= 0.5 dB, attack slower <= 1.0 ms.
struct Transients
{
    std::map<int, std::array<Vec, 3>> cache;      // rotation -> { full-band, >200 Hz, 20-150 Hz } corrected bass (shift 0)
    const std::array<Vec, 3>& rot (const Pair& p, int r)
    {
        auto it = cache.find (r);
        if (it != cache.end()) return it->second;
        Vec full = r == 0 ? p.Bfull : allpass (p.Bfull, p.rotA[(size_t) r]);
        std::array<Vec, 3> v { full, bandpass (full, p.sr, 200.0, 0.45 * p.sr), bandpass (full, p.sr, 20.0, 150.0) };
        return cache.emplace (r, std::move (v)).first->second;
    }
    struct Hit { double click = NaN, punch = NaN, attackMs = NaN; };
    Hit figures (const Pair& p, size_t h, const Cand& c)
    {
        const auto& v = rot (p, c.r);
        const long on = p.onset[h], n = (long) p.Kfull.size(), w50 = (long) (0.050 * p.sr);
        auto bass = [&] (int which, long i) { const long j = i - c.s; return (j >= 0 && j < n) ? c.sign * v[(size_t) which][(size_t) j] : 0.0; };
        Hit o; double ck = 0, pu = 0;
        for (long i = std::max (0L, on); i < std::min (n, on + w50); ++i)
        {
            ck = std::max (ck, std::abs (p.Khp[(size_t) i] + bass (1, i)));
            pu = std::max (pu, std::abs (p.Klp[(size_t) i] + bass (2, i)));
        }
        o.click = ck; o.punch = pu;
        // envelope of the full sum from a local analytic signal over [onset - 50 ms, onset + 100 ms]
        const long a = on - w50, L = 3 * w50;
        const size_t N = nextPow2 ((size_t) (2 * L));
        std::vector<cd> X (N, cd (0, 0));
        for (long i = 0; i < L; ++i) { const long t = a + i; X[(size_t) i] = (t >= 0 && t < n) ? p.Kfull[(size_t) t] + bass (0, t) : 0.0; }
        fft (X, false); X[0] = 0.0;
        for (size_t q = 1; q < N / 2; ++q) X[q] *= 2.0;
        for (size_t q = N / 2 + 1; q < N; ++q) X[q] = 0.0;
        fft (X, true);
        const long s0 = w50, s1 = 2 * w50;            // the [onset, onset + 50 ms] part of the segment
        double epk = 0; long ipk = s0;
        for (long i = s0; i < s1; ++i) if (std::abs (X[(size_t) i]) > epk) { epk = std::abs (X[(size_t) i]); ipk = i; }
        long t10 = ipk, t90 = ipk;
        while (t10 > s0 && std::abs (X[(size_t) t10]) > 0.1 * epk) --t10;
        while (t90 > s0 && std::abs (X[(size_t) t90]) > 0.9 * epk) --t90;
        o.attackMs = (double) (t90 - t10) / p.sr * 1000.0;
        return o;
    }
    struct Check { bool ok = true; double clickDrop = 0, punchDrop = 0, attackSlower = 0; std::string worst; };
    // medians over the scope and the worst note group
    Check check (const Pair& p, const std::vector<size_t>& hs, const Cand& c)
    {
        std::map<std::string, std::array<Vec, 3>> g; Vec cd_, pd_, as_;
        for (size_t h : hs)
        {
            if (! p.valid[h]) continue;
            const auto a = figures (p, h, c), b = figures (p, h, Cand {});
            const double dc = db20 (b.click / std::max (a.click, 1e-12)), dp = db20 (b.punch / std::max (a.punch, 1e-12)), da = a.attackMs - b.attackMs;
            g[p.note[h]][0].push_back (dc); g[p.note[h]][1].push_back (dp); g[p.note[h]][2].push_back (da);
            cd_.push_back (dc); pd_.push_back (dp); as_.push_back (da);
        }
        Check r;
        if (cd_.empty()) return r;
        r.clickDrop = median (cd_); r.punchDrop = median (pd_); r.attackSlower = median (as_);
        for (auto& [n, v] : g)
        {
            const double c1 = median (v[0]), c2 = median (v[1]), c3 = median (v[2]);
            if (c1 > 0.5 || c2 > 0.5 || c3 > 1.0)
            {
                r.ok = false;
                if (r.worst.empty()) r.worst = n + " (click " + fmt (-c1) + " dB, punch " + fmt (-c2) + " dB, attack +" + fmt (c3) + " ms)";
            }
        }
        return r;
    }
};

// proposed rule + transient admissibility: M2-admissible candidates (as decideProposed), best first;
// the first one passing the transient check within the near-best band is taken.
inline Decision decideProposedT (const Pair& p, const std::vector<size_t>& hs, Transients& tr, std::string& note)
{
    Decision d; std::vector<std::pair<Cand, Eval>> all;
    for (int r = 0; r < p.nRot; ++r) for (int sign : { 1, -1 }) for (int s = p.sMin; s <= p.sMax; s += 12)
        all.push_back ({ Cand { r, s, sign }, evaluate (p, hs, Cand { r, s, sign }) });
    const Eval base = evaluate (p, hs, Cand {});
    if (base.n == 0) { d.verdict = "NoHits"; return d; }
    std::map<std::string, std::pair<double, double>> gi;
    for (size_t h : hs) if (p.valid[h]) { const Cand b0; gi[p.note[h]].first += p.T (h, b0); gi[p.note[h]].second += p.Ek[h] + p.Eb (h, b0); }
    bool conflict = false;
    for (auto& [n, v] : gi)
        if (db10 (v.first / v.second) <= -2.0)
            for (auto& a : all) if (a.second.group.count (n) && a.second.group.at (n) >= 1.5) { conflict = true; break; }
    std::vector<std::pair<Cand, Eval>> ok;
    for (auto& a : all) if (std::isfinite (a.second.total) && a.second.total >= 0.5 && a.second.worstGroup >= -1.0 && a.second.shareWorse <= 0.10) ok.push_back (a);
    std::sort (ok.begin(), ok.end(), [] (auto& x, auto& y) { return x.second.total > y.second.total; });
    int tested = 0, rejected = 0; std::string firstReject;
    const std::pair<Cand, Eval>* pick = nullptr;
    for (auto& a : ok)
    {
        if (tested >= 400) break;
        ++tested;
        const auto chk = tr.check (p, hs, a.first);
        if (! chk.ok) { ++rejected; if (firstReject.empty()) firstReject = candStr (p, a.first) + ": " + chk.worst; continue; }
        // near-best simplest among transient-admissible ones
        if (! pick) { pick = &a; continue; }
        if (a.second.total < std::max (pick->second.total - 0.3, 0.5)) break;
        if ((a.first.sign > 0 && pick->first.sign < 0) || (a.first.sign == pick->first.sign && cost (p, a.first) < cost (p, pick->first))) pick = &a;
    }
    note = "M2-admissible with gain >= 0.5 dB: " + std::to_string (ok.size()) + "; transient-checked " + std::to_string (tested) + ", rejected " + std::to_string (rejected)
         + (firstReject.empty() ? "" : "; first rejected: " + firstReject);
    if (pick) { d.c = pick->first; d.inScope = pick->second; d.verdict = "Result"; }
    else { d.c = Cand {}; d.inScope = base; d.verdict = conflict ? "NOTE_CONFLICT" : (ok.empty() ? "AlreadyAligned_or_NoSafe" : "NoSafeImprovement"); }
    return d;
}

inline std::string candStr (const Pair& p, const Cand& c)
{
    std::ostringstream o; o.setf (std::ios::fixed); o.precision (2);
    o << (c.s * 1000.0 / p.sr) << " ms, rot " << (int) (c.r * p.rotStep) << " deg @" << std::setprecision (1) << p.fc << " Hz" << (c.sign < 0 ? ", inv" : "");
    return o.str();
}
} // namespace proto
