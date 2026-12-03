// EXP-002 bench v2.10: data for the S-1 / S-3 study (task of 2026-12-03). RESEARCH ONLY.
// The plugin's analyzer (moonphase::analyzeTrackAlign) is called read-only; nothing in source/ is changed.
//
// Files written per case (<out>/<case>_*):
//   A_windows.csv  mode A: 5 s windows every <step> s - the analyzer's own choice, status, centre frequency
//   A_peaks.csv    mode A: EVERY local maximum of the analyzer's gain grid (per polarity and rotation row, interior
//                  maxima along the delay axis) - grouping into ridges is done in s13_analyze.py
//   B_whole.csv    mode B: the analyzer on the whole file, choice + every local maximum
//   C_plugin.csv   mode C (plugin grids): non-overlapping 5 s segments; for each set of segments, delay x polarity
//                  candidates WITHOUT rotation (the rotation rows are not comparable between segments because the
//                  analyzer picks its own centre frequency per segment); aggregates: mean dB, maximin dB
//   C_proto.csv    mode C (bench energy model, GroupPrototype, ONE centre frequency for the whole file): same segment
//                  sets with the full family (delay x polarity x rotation); aggregates: pooled energy, maximin
#pragma once

namespace s13
{
using namespace vb;

struct Peak { double gain, delayMs; int rot; double rotDeg; int sign; };

inline std::vector<Peak> peaks (const moonphase::TrackAlignResult& r)
{
    std::vector<Peak> pk;
    const int nj = r.numShifts, nr = r.numRotations;
    if (nj < 3) return pk;
    for (int sign = 0; sign < 2; ++sign)
        for (int rr = 0; rr < nr; ++rr)
        {
            const auto& g = sign == 0 ? r.gainNormalDb : r.gainInvertedDb;
            for (int j = 1; j < nj - 1; ++j)
            {
                const float v = g[(size_t) (rr * nj + j)];
                if (v >= g[(size_t) (rr * nj + j - 1)] && v > g[(size_t) (rr * nj + j + 1)])
                    pk.push_back ({ v, r.minDelayMs + j * (r.maxDelayMs - r.minDelayMs) / (nj - 1), rr, rr * r.rotationStepDeg, sign });
            }
        }
    std::sort (pk.begin(), pk.end(), [] (const Peak& a, const Peak& b) { return a.gain > b.gain; });
    return pk;
}

inline double delayAt (const moonphase::TrackAlignResult& r, int j) { return r.minDelayMs + j * (r.maxDelayMs - r.minDelayMs) / (r.numShifts - 1); }

inline void writePeaks (std::ofstream& f, const std::string& scope, const moonphase::TrackAlignResult& r)
{
    for (const auto& p : peaks (r))
        f << scope << "," << num (p.gain, 4) << "," << num (p.delayMs, 3) << "," << num (p.rotDeg, 0) << "," << p.sign << "\n";
}

inline std::string statusName (moonphase::AnalysisStatus s)
{
    using A = moonphase::AnalysisStatus;
    switch (s)
    {
        case A::Result: return "Result"; case A::AlreadyAligned: return "AlreadyAligned"; case A::NoStableSolution: return "NoStableSolution";
        case A::NoSafeImprovement: return "NoSafeImprovement"; case A::NoKickTransients: return "NoKickTransients";
        case A::MainTooLow: return "MainTooLow"; case A::SidechainSilent: return "SidechainSilent"; default: return "other";
    }
}

inline void run (const Vec& k, const Vec& b, double sr, const std::string& base, double step)
{
    moonphase::TrackAlignAnalysisSettings st; st.sampleRate = sr; st.minDelayMs = -moonphase::config::lookaheadMs; st.maxDelayMs = moonphase::config::maxPositiveDelayMs;
    auto analyse = [&] (long a, long len)
    {
        std::vector<float> m ((size_t) len), sc ((size_t) len);
        for (long i = 0; i < len; ++i) { m[(size_t) i] = (float) b[(size_t) (a + i)]; sc[(size_t) i] = (float) k[(size_t) (a + i)]; }
        return moonphase::analyzeTrackAlign (m.data(), sc.data(), (int) len, st);
    };
    const long n = (long) k.size(), L = (long) (moonphase::config::analysisSeconds * sr);

    // ---- A
    {
        std::ofstream w (base + "_A_windows.csv"), p (base + "_A_peaks.csv");
        w << "window_s,status,delay_ms,invert,rotation_deg,rotation_hz,sum_gain_dB,consistency,onsets\n";
        p << "scope,gain_dB,delay_ms,rotation_deg,inverted\n";
        for (double t = 0.0; (long) (t * sr) + L <= n; t += step)
        {
            const auto r = analyse ((long) (t * sr), L);
            const auto sc = num (t, 2);
            w << sc << "," << statusName (r.status) << "," << num (r.delayMs, 3) << "," << (r.invert ? 1 : 0) << "," << num (r.rotationDeg, 0) << "," << num (r.rotationHz, 2) << ","
              << num (r.sumGainDb, 3) << "," << num (r.consistency, 3) << "," << r.numOnsets << "\n";
            writePeaks (p, sc, r);
        }
    }
    // ---- B
    {
        const auto r = analyse (0, n);
        std::ofstream w (base + "_B_whole.csv");
        w << "status,delay_ms,invert,rotation_deg,rotation_hz,sum_gain_dB,consistency,onsets\n";
        w << statusName (r.status) << "," << num (r.delayMs, 3) << "," << (r.invert ? 1 : 0) << "," << num (r.rotationDeg, 0) << "," << num (r.rotationHz, 2) << ","
          << num (r.sumGainDb, 3) << "," << num (r.consistency, 3) << "," << r.numOnsets << "\n";
        std::ofstream p (base + "_B_peaks.csv");
        p << "scope,gain_dB,delay_ms,rotation_deg,inverted\n";
        writePeaks (p, "whole", r);
    }
    // ---- segments
    const int nseg = (int) (n / L);
    std::vector<std::vector<int>> sets;
    std::vector<std::string> setNames;
    { std::vector<int> all; for (int s = 0; s < nseg; ++s) all.push_back (s); sets.push_back (all); setNames.push_back ("all"); }
    if (nseg >= 2)
    {
        std::vector<int> h1, h2; for (int s = 0; s < nseg; ++s) (s < nseg / 2 ? h1 : h2).push_back (s);
        sets.push_back (h1); setNames.push_back ("first_half"); sets.push_back (h2); setNames.push_back ("second_half");
        std::mt19937 rng (20261203);
        for (int q = 0; q < 5; ++q)
        {
            std::vector<int> idx (nseg); std::iota (idx.begin(), idx.end(), 0); std::shuffle (idx.begin(), idx.end(), rng);
            idx.resize ((size_t) std::max (2, (nseg + 1) / 2)); std::sort (idx.begin(), idx.end());
            sets.push_back (idx); setNames.push_back ("random" + std::to_string (q + 1));
        }
    }
    for (int s = 0; s < nseg; ++s) { sets.push_back ({ s }); setNames.push_back ("single" + std::to_string (s + 1)); }

    // ---- C, plugin grids (rotation 0 rows: delay x polarity)
    {
        std::vector<moonphase::TrackAlignResult> seg;
        for (int s = 0; s < nseg; ++s) seg.push_back (analyse ((long) s * L, L));
        std::ofstream c (base + "_C_plugin.csv");
        c << "set,segments,aggregate,delay_ms,inverted,score_dB,near_0.3dB,per_segment_gain_dB,segment_status,segment_rotation_hz\n";
        for (size_t q = 0; q < sets.size(); ++q)
        {
            const int nj = seg.empty() ? 0 : seg[0].numShifts;
            for (int agg = 0; agg < 2 && nj > 2; ++agg)
            {
                double best = -1e9; int bj = 0, bs = 0;
                std::vector<double> scores;
                for (int sign = 0; sign < 2; ++sign)
                    for (int j = 0; j < nj; ++j)
                    {
                        double acc = agg == 0 ? 0.0 : 1e9;
                        for (int s : sets[q]) { const auto& g = sign == 0 ? seg[(size_t) s].gainNormalDb : seg[(size_t) s].gainInvertedDb; const double v = g[(size_t) j];
                                                acc = agg == 0 ? acc + v / (double) sets[q].size() : std::min (acc, v); }
                        scores.push_back (acc);
                        if (acc > best) { best = acc; bj = j; bs = sign; }
                    }
                int near = 0; for (double v : scores) if (v >= best - 0.3) ++near;
                std::string per, sts, hz;
                for (int s : sets[q]) { const auto& g = bs == 0 ? seg[(size_t) s].gainNormalDb : seg[(size_t) s].gainInvertedDb; per += num (g[(size_t) bj], 2) + " ";
                                        sts += statusName (seg[(size_t) s].status) + " "; hz += num (seg[(size_t) s].rotationHz, 1) + " "; }
                std::string segs; for (int s : sets[q]) segs += std::to_string (s + 1) + " ";
                c << setNames[q] << "," << segs << "," << (agg == 0 ? "mean_dB" : "maximin_dB") << "," << num (delayAt (seg[0], bj), 3) << "," << bs << "," << num (best, 3) << "," << near
                  << ",\"" << per << "\",\"" << sts << "\",\"" << hz << "\"\n";
            }
        }
    }
    // ---- C, bench energy model with one centre frequency (full family)
    {
        const auto P = proto::build (k, b, sr);
        std::ofstream c (base + "_C_proto.csv");
        c << "set,segments,aggregate,delay_ms,rotation_deg,inverted,score_dB,near_0.3dB,centre_hz\n";
        auto segOf = [&] (size_t h) { return (int) (P.onsetS[h] * sr / (double) L); };
        for (size_t q = 0; q < sets.size(); ++q)
        {
            std::set<int> in (sets[q].begin(), sets[q].end());
            for (int agg = 0; agg < 2; ++agg)
            {
                double best = -1e9; proto::Cand bc; std::vector<double> scores;
                for (int r = 0; r < P.nRot; ++r) for (int sign : { 1, -1 }) for (int s = P.sMin; s <= P.sMax; s += 12)
                {
                    const proto::Cand cc { r, s, sign };
                    std::map<int, std::pair<double, double>> perSeg; double tc = 0, tb = 0;
                    for (size_t h = 0; h < P.onsetS.size(); ++h)
                    {
                        const int sg = segOf (h);
                        if (! P.valid[h] || ! in.count (sg)) continue;
                        const double a = P.T (h, cc), z = P.T (h, proto::Cand {});
                        tc += a; tb += z; perSeg[sg].first += a; perSeg[sg].second += z;
                    }
                    if (tb <= 0) continue;
                    double score = db10 (tc / tb);
                    if (agg == 1) { score = 1e9; for (auto& [sg, v] : perSeg) score = std::min (score, db10 (v.first / v.second)); }
                    scores.push_back (score);
                    if (score > best) { best = score; bc = cc; }
                }
                int near = 0; for (double v : scores) if (v >= best - 0.3) ++near;
                std::string segs; for (int s : sets[q]) segs += std::to_string (s + 1) + " ";
                c << setNames[q] << "," << segs << "," << (agg == 0 ? "pooled_energy" : "maximin_dB") << "," << num (bc.s * 1000.0 / sr, 3) << ","
                  << num (bc.r * P.rotStep, 0) << "," << (bc.sign < 0 ? 1 : 0) << "," << num (best, 3) << "," << near << "," << num (P.fc, 2) << "\n";
            }
        }
    }
}
} // namespace s13
