// EXP-002 bench v2.7: data for the I-1 / I-2 diagnostic study (task of 2026-12-01).
// Measurement only: the plugin is not called and not changed. The decision logic itself lives in
// diag/diagnose.py so that every rule and threshold is visible and can be varied.
//
// Per case it writes:
//   <case>_hits.csv   - per hit: onset, dominant bass frequency and note, validity, kick peak, bass phase at the
//                       dominant frequency in [onset, onset + 50 ms] (context signature for repeats),
//                       summation index without correction for the analysis window moved by -2 / 0 / +2 ms
//   <case>_groups.csv - per scope (w1, w2, w3, song), note group and window shift: hits, group index without
//                       correction, best group gain over the TRACK ALIGN correction family (shift x polarity x
//                       rotation) and that correction
//   <case>_current.csv - emulated current decision per scope (proto::decideCurrent), for the 'song' scope
//                       where the plugin itself was never run
#pragma once

namespace diagdata
{
using namespace vb;

inline void write (const Vec& k, const Vec& b, double sr, const std::string& base)
{
    const double shifts[3] = { -2.0, 0.0, 2.0 };
    std::vector<proto::Pair> P;
    for (double s : shifts) P.push_back (proto::build (k, b, sr, s));
    const auto& p0 = P[1];
    const size_t nh = p0.onsetS.size();

    // hits
    {
        std::ofstream f (base + "_hits.csv");
        f << "hit,onset_s,dominant_Hz,note,valid,kick_peak_dB,bass_phase_deg,idx_m2_dB,idx_0_dB,idx_p2_dB\n";
        for (size_t h = 0; h < nh; ++h)
        {
            const long on = p0.onset[h], L = (long) (0.050 * sr);
            const double fdom = proto::dominantHz (b, on - (long) (0.010 * sr), on + (long) (0.150 * sr), sr);
            double pk = 0; cd acc (0, 0);
            for (long i = on; i < std::min ((long) k.size(), on + L); ++i)
            {
                if (i < 0) continue;
                pk = std::max (pk, std::abs (k[(size_t) i]));
                if (std::isfinite (fdom)) acc += b[(size_t) i] * std::polar (1.0, -2.0 * PI * fdom * (double) (i - on) / sr);
            }
            f << h << "," << num (p0.onsetS[h], 4) << "," << num (fdom, 1) << "," << p0.note[h] << "," << (int) p0.valid[h] << ","
              << num (db20 (pk), 2) << "," << num (std::arg (acc) * 180.0 / PI, 1);
            for (const auto& p : P) f << "," << num (p.idx (h, proto::Cand {}), 3);
            f << "\n";
        }
    }
    // scopes
    const double n = (double) k.size() / sr, W = 5.6;
    const std::vector<std::pair<std::string, std::pair<double, double>>> scopes { { "w1", { 0.0, W } }, { "w2", { (n - W) / 2, (n - W) / 2 + W } }, { "w3", { n - W, n } }, { "song", { 0.0, n + 1 } } };
    std::ofstream g (base + "_groups.csv");
    g << "scope,note,shift_ms,hits,base_index_dB,best_fix_gain_dB,best_fix\n";
    std::ofstream c (base + "_current.csv");
    c << "scope,hits,verdict,correction,scope_gain_dB\n";
    for (const auto& [sc, rg] : scopes)
    {
        std::vector<size_t> hs;
        for (size_t h = 0; h < nh; ++h) if (p0.onsetS[h] >= rg.first && p0.onsetS[h] < rg.second) hs.push_back (h);
        const auto d = proto::decideCurrent (p0, hs);
        c << sc << "," << hs.size() << "," << d.verdict << ",\"" << proto::candStr (p0, d.c) << "\"," << num (d.inScope.total, 3) << "\n";
        std::map<std::string, std::vector<size_t>> groups;
        for (size_t h : hs) if (p0.valid[h]) groups[p0.note[h]].push_back (h);
        for (size_t si = 0; si < 3; ++si)
        {
            const auto& p = P[si];
            for (const auto& [note, gh] : groups)
            {
                double tb = 0, eb = 0;
                for (size_t h : gh) { tb += p.T (h, proto::Cand {}); eb += p.Ek[h] + p.Eb (h, proto::Cand {}); }
                double best = -1e9; proto::Cand bc;
                for (int r = 0; r < p.nRot; ++r) for (int sign : { 1, -1 }) for (int s = p.sMin; s <= p.sMax; s += 12)
                {
                    const proto::Cand cc { r, s, sign };
                    double tc = 0; for (size_t h : gh) tc += p.T (h, cc);
                    const double gdb = db10 (tc / tb);
                    if (gdb > best) { best = gdb; bc = cc; }
                }
                g << sc << "," << note << "," << num (shifts[si], 0) << "," << gh.size() << "," << num (db10 (tb / eb), 3) << "," << num (best, 3)
                  << ",\"" << proto::candStr (p, bc) << "\"\n";
            }
        }
    }
}
} // namespace diagdata
