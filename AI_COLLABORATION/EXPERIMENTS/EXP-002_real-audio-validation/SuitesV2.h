// EXP-002 bench v2 suites, included by ValidateMain.cpp after its helpers (rec, recCat, makePair, saveSignal).
//   R - the reference transforms themselves, checked by second, FFT-free implementations
//   W - FOLLOW measurement (perHitChange, judgeFollow) on fabricated per-hit changes with known answers
//   stat mode - noise-level estimator: per-seed record, bias decomposition
#pragma once

static double relErrorDb (const Vec& a, const Vec& b, size_t from, size_t to)
{
    double e = 0.0, p = 0.0;
    for (size_t i = from; i < to; ++i) { e += (a[i] - b[i]) * (a[i] - b[i]); p += b[i] * b[i]; }
    return db10 (e / std::max (p, 1e-300));
}

//==============================================================================
static void suiteReferences (double sr)
{
    // R1 fft against a naive DFT
    for (size_t n : { 8u, 64u, 256u, 1024u })
    {
        std::mt19937_64 rng (12000 + n);
        std::normal_distribution<double> d;
        std::vector<cd> a (n);
        for (auto& v : a) v = cd (d (rng), d (rng));
        auto f = a; fft (f, false);
        const auto g = ref2::dft (a);
        double m = 0.0;
        for (size_t k = 0; k < n; ++k) m = std::max (m, std::abs (f[k] - g[k]));
        rec ("R", "fft vs naive DFT, N=" + std::to_string (n), "max |diff|", "abs", 0.0, m, 1e-9 * (double) n);
    }
    // band-limited test noise, 1.5 s
    const auto x = bandpass (gen::white ((size_t) (1.5 * sr), 0.1, 12100), sr, 120.0, 18000.0);
    const size_t a = (size_t) (0.25 * sr), b = x.size() - (size_t) (0.25 * sr);
    // R2 FFT fractional delay vs long windowed sinc
    for (double d : { 0.5, 13.37, -7.25 })
    {
        const double e = relErrorDb (ref::delay (x, d, sr), ref2::delaySinc (x, d), a, b);
        rows.push_back ({ "R", "ref::delay (FFT) vs windowed-sinc delay, d=" + num (d, 2), "relative error", "dB", "<= -60", num (e, 2), NaN, NaN, e <= -60.0, "" });
    }
    // R3 FFT rotation vs FIR Hilbert rotation
    for (double th : { 30.0, 90.0, 180.0 })
    {
        const double e = relErrorDb (ref::rotate (x, th * PI / 180.0, sr), ref2::rotateFir (x, th * PI / 180.0), a, b);
        rows.push_back ({ "R", "ref::rotate (FFT) vs FIR Hilbert, theta=" + num (th, 0), "relative error", "dB", "<= -50", num (e, 2), NaN, NaN, e <= -50.0, "" });
    }
    // R4 all-pass recursion vs its closed-form phase (steady-state sine fit, no FFT)
    for (double fc : { 47.3, 250.0 })
        for (double f : { 0.5 * fc, fc, 2.0 * fc })
        {
            const auto s = gen::sine ((size_t) (3.0 * sr), sr, f, 0.5);
            const auto y = ref::allpass1 (s, fc, sr);
            const long lo = (long) (1.0 * sr), hi = (long) (3.0 * sr);
            const auto px = ref2::sineFit (s, f, sr, lo, hi), py = ref2::sineFit (y, f, sr, lo, hi);
            const double meas = std::remainder ((py.second - px.second) * 180.0 / PI, 360.0);
            rec ("R", "allpass1 fc=" + num (fc, 1) + " at f=" + num (f, 2), "phase (closed form)", "deg", ref::allpass1PhaseDeg (f, fc, sr), meas, 0.01, {}, true);
            rec ("R", "allpass1 fc=" + num (fc, 1) + " at f=" + num (f, 2), "gain", "dB", 0.0, db20 (py.first / px.first), 1e-4);
        }
    rec ("R", "allpass1 closed form at fc", "phase", "deg", -90.0, ref::allpass1PhaseDeg (100.0, 100.0, sr), 1e-9);
    // R5 bell generator against its specification (sine fit, no FFT in the measurement)
    {
        const size_t n = (size_t) (4.0 * sr);
        Vec s0 (n, 0.0);
        for (double f : { 40.0, 63.0, 100.0 }) { const auto s = gen::sine (n, sr, f, 0.1); for (size_t k = 0; k < n; ++k) s0[k] += s[k]; }
        const auto s1 = ref::bellZeroPhase (s0, sr, 63.0, 1.5, 1.0);
        for (double f : { 40.0, 63.0, 100.0 })
        {
            const auto p0 = ref2::sineFit (s0, f, sr, (long) sr, (long) (3.0 * sr)), p1 = ref2::sineFit (s1, f, sr, (long) sr, (long) (3.0 * sr));
            const double o = std::log2 (f / 63.0) / 0.5;
            rec ("R", "bell spec at " + num (f, 0) + " Hz (sine fit)", "gain", "dB", 1.5 * std::exp (-0.5 * o * o * 4.0), db20 (p1.first / p0.first), 0.005);
        }
    }
    // R6 exact band power (full DFT) on sines at band centres
    {
        const size_t n = (size_t) (12.0 * sr);
        for (double fc : { 24.8, 99.2, 1000.0 })
            for (const auto& bd : thirdOctaves (20.0, 2000.0))
                if (std::abs (bd.fc - fc) < 1.0)
                {
                    const auto s = gen::sine (n, sr, bd.fc, 0.2);
                    rec ("R", "exactBandPower sine " + num (bd.fc, 1) + " Hz", "band level", "dB", db20 (0.2 / std::sqrt (2.0)),
                         db10 (ref2::exactBandPower (s, sr, bd.lo, bd.hi)), 0.05);
                }
    }
}

//==============================================================================
// fabricated FOLLOW: in each hit region [on-10 ms-T, on+150 ms+T] the bass is replaced by a
// transformed version, with raised-cosine fades of T ms inside the region's outer parts.
static Vec fakeFollow (const Vec& B, const std::vector<long>& onsets, const std::vector<Vec>& transformed, double sr, double fadeMs)
{
    Vec y = B;
    const long T = (long) std::llround (fadeMs * 0.001 * sr);
    for (size_t h = 0; h < onsets.size(); ++h)
    {
        const long a = onsets[h] - (long) (0.010 * sr) - T, b = onsets[h] + (long) (0.150 * sr) + T;
        for (long i = std::max (0L, a); i < std::min ((long) B.size(), b); ++i)
        {
            double w = 1.0;
            if (T > 0 && i < a + T) w = 0.5 - 0.5 * std::cos (PI * (double) (i - a) / (double) T);
            if (T > 0 && i >= b - T) w = 0.5 - 0.5 * std::cos (PI * (double) (b - i) / (double) T);
            y[(size_t) i] = (1.0 - w) * B[(size_t) i] + w * transformed[h][(size_t) i];
        }
    }
    return y;
}

static std::vector<char> guardedBetweenMask (size_t n, const std::vector<Hit>& hits, double sr, double guardMs)
{
    std::vector<char> m (n, 0);
    const long g = (long) (guardMs * 0.001 * sr);
    for (const auto& h : hits)
        for (long i = h.onset - (long) (0.010 * sr) - g; i < h.onset + (long) (0.150 * sr) + g; ++i)
            if (i >= 0 && i < (long) n) m[(size_t) i] = 1;
    return m;
}

static void suiteFollow (double sr)
{
    const auto p = makePair (sr, 8.0, 9701, 0.4);
    const auto B = add (p.bass, gen::white (p.bass.size(), 1.0e-4, 9702));        // -80 dBFS air
    const auto hits = detectHits (p.kick, sr);
    recCat ("W", "pair seed 9701", "hit count (detected vs generated)", std::to_string (p.onsets.size()), std::to_string (hits.size()));
    const size_t nh = std::min (hits.size(), p.onsets.size());
    const auto& t = thr();

    // W1 per-hit rotation with known angles (incl. wrap at +-180)
    {
        const std::vector<double> th { 0, 15, 30, 45, 60, 90, -30, -60, 179, -179, 120, 0, 75, -15, 5 };
        std::vector<Vec> tr; std::map<double, Vec> cache;
        for (size_t h = 0; h < p.onsets.size(); ++h)
        {
            const double a = th[h % th.size()];
            if (! cache.count (a)) cache[a] = ref::rotate (B, a * PI / 180.0, sr);
            tr.push_back (cache[a]);
        }
        const auto B2 = fakeFollow (B, p.onsets, tr, sr, 5.0);
        const auto ch = perHitChange (B, B2, hits, sr);
        for (size_t h = 0; h < std::min (nh, ch.size()); ++h)
        {
            const double a = th[h % th.size()];
            const std::string id = "rotation per hit #" + std::to_string (h) + " (" + num (a, 0) + " deg)";
            rec ("W", id, "phase", "deg", a, ch[h].phaseDeg, t.followPhaseTolDeg, {}, true);
            if (std::abs (a) >= 15.0)
                recCat ("W", id, "direction", a > 0 ? "+" : "-", std::remainder (ch[h].phaseDeg, 360.0) > 0 ? "+" : "-");
        }
    }
    // W2 per-hit delay with known values (incl. close to the +-3 ms search limit)
    {
        const std::vector<double> dl { 0, 0.25, 0.5, 1.0, 2.0, -0.5, -1.0, -2.0, 2.9, 0, -2.9, 0.1, -0.1, 1.5, 0 };
        std::vector<Vec> tr; std::map<double, Vec> cache;
        for (size_t h = 0; h < p.onsets.size(); ++h)
        {
            const double d = dl[h % dl.size()];
            if (! cache.count (d)) cache[d] = ref::delay (B, d * 0.001 * sr, sr);
            tr.push_back (cache[d]);
        }
        const auto B2 = fakeFollow (B, p.onsets, tr, sr, 5.0);
        const auto ch = perHitChange (B, B2, hits, sr);
        for (size_t h = 0; h < std::min (nh, ch.size()); ++h)
        {
            const double d = dl[h % dl.size()];
            const std::string id = "delay per hit #" + std::to_string (h) + " (" + num (d, 2) + " ms)";
            rec ("W", id, "delay", "ms", d, ch[h].delayMs, t.followDelayTolMs);
            if (std::abs (d) >= 0.1) recCat ("W", id, "direction", d > 0 ? "later" : "earlier", ch[h].delayMs > 0 ? "later" : "earlier");
        }
        // beyond the search range: the estimate must sit at the limit (reported as such, not as a valid value)
        std::vector<Vec> tr2 (p.onsets.size(), ref::delay (B, 0.0035 * sr, sr));
        const auto ch2 = perHitChange (B, fakeFollow (B, p.onsets, tr2, sr, 5.0), hits, sr);
        int atLimit = 0;
        for (const auto& c : ch2) if (std::abs (c.delayMs) >= 3.0 - 0.03) ++atLimit;
        recCat ("W", "all hits delayed 3.5 ms (search limit 3 ms)", "estimates at the limit", std::to_string (ch2.size()), std::to_string (atLimit),
                "a value at the limit means 'beyond range', never a measurement");
    }
    // W3 stability: the same rotation on every hit
    {
        const auto r40 = ref::rotate (B, 40.0 * PI / 180.0, sr);
        const auto ch = perHitChange (B, fakeFollow (B, p.onsets, std::vector<Vec> (p.onsets.size(), r40), sr, 5.0), hits, sr);
        double mn = 1e9, mx = -1e9;
        for (const auto& c : ch) { mn = std::min (mn, c.phaseDeg); mx = std::max (mx, c.phaseDeg); }
        rec ("W", "constant 40 deg on all hits", "spread max-min", "deg", 0.0, mx - mn, t.followPhaseTolDeg);
    }
    // W4 artefacts: abrupt switching must be caught, smooth switching must not be flagged
    {
        const auto r90 = ref::rotate (B, 90.0 * PI / 180.0, sr);
        const std::vector<Vec> tr (p.onsets.size(), r90);
        recCat ("W", "rotation 90 deg switched abruptly (0 ms)", "new clicks", ">0", newClicks (B, fakeFollow (B, p.onsets, tr, sr, 0.0), sr).empty() ? "0" : ">0");
        recCat ("W", "rotation 90 deg switched with 5 ms fades", "new clicks", "0", std::to_string (newClicks (B, fakeFollow (B, p.onsets, tr, sr, 5.0), sr).size()));
    }
    // W5 judgeFollow end-to-end: oracle angles (pass), anti-oracle (fail), changes between hits (fail)
    {
        const std::vector<double> grid { 0, 30, 60, 90, 120, 150, 180, 210, 240, 270, 300, 330 };
        std::vector<Vec> rot;
        for (double a : grid) rot.push_back (ref::rotate (B, a * PI / 180.0, sr));
        const auto kb = bandpass (p.kick, sr, 20.0, 150.0);
        std::vector<Vec> best, worst;
        for (size_t h = 0; h < p.onsets.size(); ++h)
        {
            std::vector<char> one (B.size(), 0);
            for (long i = p.onsets[h] - (long) (0.010 * sr); i < p.onsets[h] + (long) (0.150 * sr); ++i) if (i >= 0 && i < (long) B.size()) one[(size_t) i] = 1;
            double bg = -1e9, wg = 1e9; size_t bi = 0, wi = 0;
            for (size_t g = 0; g < grid.size(); ++g)
            {
                const double v = summationIndexDb (kb, bandpass (rot[g], sr, 20.0, 150.0), one, 1);
                if (v > bg) { bg = v; bi = g; }
                if (v < wg) { wg = v; wi = g; }
            }
            best.push_back (rot[bi]); worst.push_back (rot[wi]);
        }
        const auto guard = guardedBetweenMask (B.size(), hits, sr, 30.0);
        auto verdict = [&] (const Vec& B2)
        {
            const auto m = pairMetrics (p.kick, B, B2, sr);
            return judgeFollow (m, nullptr, betweenResidualDb (B, B2, guard));
        };
        const auto good = fakeFollow (B, p.onsets, best, sr, 5.0);
        const auto fvGood = verdict (good);
        const auto mg = pairMetrics (p.kick, B, good, sr);
        double m4 = 0.0, m4fc = 0.0;
        for (size_t i = 0; i < mg.bassDelta.size(); ++i) if (std::isfinite (mg.bassDelta[i]) && std::abs (mg.bassDelta[i]) > std::abs (m4)) { m4 = mg.bassDelta[i]; m4fc = mg.bandFc[i]; }
        recCat ("W", "FOLLOW with per-hit best angle (windows only)", "4.3 pass", "yes", fvGood.pass ? "yes" : "no",
                std::string (fvGood.pass ? "" : "OPEN F-3 (criteria, not bench): ") + "share worse " + num (fvGood.shareWorse, 2) + ", worst " + num (fvGood.worstDb, 2) + ", between index change "
                + num (mg.idxBetweenAfter - mg.idxBetweenBefore, 3) + " dB, max M4 " + num (m4, 2) + " dB at " + num (m4fc, 0) + " Hz, residual ok " + (fvGood.residualOk ? "yes" : "no"));
        {
            // independent check of the M4 reading that failed the case above: exact band power (full DFT)
            for (const auto& bd : thirdOctaves (250.0, 250.0))
            {
                const double e0 = ref2::exactBandPower (B, sr, bd.lo, bd.hi), e1 = ref2::exactBandPower (good, sr, bd.lo, bd.hi);
                double top = 0.0;
                for (const auto& bb : thirdOctaves (20.0, 250.0)) top = std::max (top, ref2::exactBandPower (B, sr, bb.lo, bb.hi));
                rows.push_back ({ "W", "same case: 250 Hz band by exact DFT power (info, independent of Welch)", "change / band re strongest", "dB", "-",
                                  num (db10 (e1 / e0), 2) + " / " + num (db10 (e0 / top), 1), NaN, NaN, true,
                                  "OPEN F-3: M4 judges relative change in bands down to -60 dB below the strongest band" });
            }
        }
        recCat ("W", "FOLLOW with per-hit WORST angle", "4.3 pass", "no", verdict (fakeFollow (B, p.onsets, worst, sr, 5.0)).pass ? "yes" : "no");
        // the same good per-hit result, but the whole track between hits is also rotated by 90 deg
        const auto r90 = ref::rotate (B, PI / 2.0, sr);
        Vec spoiled = fakeFollow (r90, p.onsets, best, sr, 5.0);
        const auto fvSp = verdict (spoiled);
        recCat ("W", "FOLLOW good per hit but changes the bass between hits", "4.3 pass", "no", fvSp.pass ? "yes" : "no",
                "between-hit residual " + num (betweenResidualDb (B, spoiled, guard), 1) + " dB");
        const auto mOld = pairMetrics (p.kick, B, spoiled, sr);
        rows.push_back ({ "W", "same case, protocol v1 between-hits rule only (info)", "between index change", "dB", "-",
                          num (mOld.idxBetweenAfter - mOld.idxBetweenBefore, 3), NaN, NaN, true,
                          "v1 rule (index between hits) does not see this change: the kick is silent there -> v2 residual rule proposed" });
    }
    // W7 (bench v2.1): the phase changes INSIDE the analysis window. Per hit: angle phi1 before a split point,
    // phi2 after it (5 ms raised-cosine transition). The estimator returns one energy-weighted phase per window;
    // truth = arg( N1 e^{j phi1} + N2 e^{j phi2} ) with N1, N2 the time weights of the two parts, taken from the
    // generator's split position (the bass is one steady note inside each window, so its energy is uniform in time).
    {
        const std::vector<std::array<double, 3>> cases {      // phi1, phi2, split as a fraction of the window
            { 0, 60, 0.25 }, { 0, 60, 0.5 }, { 0, 60, 0.75 }, { 30, -30, 0.5 }, { -40, 50, 0.3 },
            { 90, 0, 0.6 }, { 0, 90, 0.4 }, { 45, 45, 0.5 }, { -60, 20, 0.7 }, { 20, 80, 0.35 },
            { 0, -70, 0.55 }, { 70, 10, 0.45 }, { -20, 40, 0.65 }, { 10, -50, 0.2 }, { 60, 0, 0.8 } };
        std::map<double, Vec> cache;
        auto rot = [&] (double a) -> const Vec& { if (! cache.count (a)) cache[a] = ref::rotate (B, a * PI / 180.0, sr); return cache[a]; };
        Vec B2 = B;
        const long T = (long) (0.005 * sr), W = (long) (0.160 * sr);
        std::vector<double> truth;
        for (size_t h = 0; h < p.onsets.size(); ++h)
        {
            const auto& c = cases[h % cases.size()];
            const auto& r1 = rot (c[0]);
            const auto& r2 = rot (c[1]);
            const long w0 = p.onsets[h] - (long) (0.010 * sr);
            const long split = w0 + (long) std::llround (c[2] * (double) W);
            const long a = w0 - T, b = w0 + W + T;
            double n1 = 0.0, n2 = 0.0;
            for (long i = std::max (0L, a); i < std::min ((long) B.size(), b); ++i)
            {
                double we = 1.0;                                                   // fades at the region edges (outside the window)
                if (i < a + T) we = 0.5 - 0.5 * std::cos (PI * (double) (i - a) / (double) T);
                if (i >= b - T) we = 0.5 - 0.5 * std::cos (PI * (double) (b - i) / (double) T);
                const double t = std::clamp ((double) (i - (split - T / 2)) / (double) T, 0.0, 1.0);
                const double v = 0.5 - 0.5 * std::cos (PI * t);                   // 0 -> phi1, 1 -> phi2
                const double target = (1.0 - v) * r1[(size_t) i] + v * r2[(size_t) i];
                B2[(size_t) i] = (1.0 - we) * B[(size_t) i] + we * target;
                if (i >= w0 && i < w0 + W) { n1 += 1.0 - v; n2 += v; }
            }
            truth.push_back (std::arg (n1 * std::polar (1.0, c[0] * PI / 180.0) + n2 * std::polar (1.0, c[1] * PI / 180.0)) * 180.0 / PI);
        }
        const auto ch = perHitChange (B, B2, hits, sr);
        for (size_t h = 0; h < std::min (nh, ch.size()); ++h)
        {
            const auto& c = cases[h % cases.size()];
            rec ("W", "phase step inside the window, hit #" + std::to_string (h) + " (" + num (c[0], 0) + " -> " + num (c[1], 0) + " deg at "
                 + num (c[2] * 100.0, 0) + " %)", "phase (energy-weighted)", "deg", truth[h], ch[h].phaseDeg, t.followPhaseTolDeg,
                 "truth from the generator's split position, not from the estimator", true);
        }
    }
    // W6 hit at the very start of the file (window clipped at sample 0)
    {
        const size_t n = (size_t) (3.0 * sr);
        Vec k (n, 0.0); gen::KickSpec ks;
        gen::addKick (k, sr, 240, 0.5, ks, 9703); gen::addKick (k, sr, (long) (1.5 * sr), 0.5, ks, 9704);
        const auto bs = add (gen::bass (n, sr, { { 0L, 49.0 } }, 0.25), gen::white (n, 1.0e-4, 9705));
        const auto h2 = detectHits (k, sr);
        const auto r45 = ref::rotate (bs, 45.0 * PI / 180.0, sr);
        const auto ch = perHitChange (bs, fakeFollow (bs, { 240L, (long) (1.5 * sr) }, { r45, r45 }, sr, 5.0), h2, sr);
        recCat ("W", "hit 5 ms after file start", "hits measured", "2", std::to_string (ch.size()));
        if (! ch.empty()) rec ("W", "hit 5 ms after file start (window clipped)", "phase", "deg", 45.0, ch[0].phaseDeg, t.followPhaseTolDeg, {}, true);
    }
}

//==============================================================================
// stat mode: 100 seeds of white noise, 12 s; per band and seed:
//   nominal      - level implied by the generator's specified rms (rms^2 * bandwidth / (sr/2))
//   realisation  - this seed's actual sample variance (whole band, as a check of the generator)
//   exact        - this seed's band power from ONE full-length DFT (no window, no averaging)
//   welch_hann   - the bench estimator
//   welch_rect   - the same with a rectangular window (window effect)
// Decomposition: welch - nominal = (exact - nominal) [randomness of the realisation]
//                                 + (welch - exact)  [estimator error]
static int runStat (const std::string& outDir, double sr)
{
    const double rms = 0.05;
    const size_t n = (size_t) (12.0 * sr);
    const std::vector<double> centres { 24.8, 31.25, 39.4, 49.6, 99.2, 1000.0 };
    std::vector<Band> bands;
    for (double c : centres) for (const auto& b : thirdOctaves (20.0, 2000.0)) if (std::abs (b.fc - c) < 0.6) bands.push_back (b);
    std::ofstream f (outDir + "/stat_per_seed.csv");
    f << "seed,band_fc,bins,frames,nominal_dB,sample_var_dB,exact_dB,welch_hann_dB,welch_rect_dB,welch_hann_lin,exact_lin,signal_sha256\n";
    std::map<double, std::vector<std::array<double, 4>>> acc;     // welch-nominal, exact-nominal, welch-exact, rect-exact
    std::map<double, std::pair<double, double>> lin;              // sum of welch linear / nominal linear
    for (unsigned s = 0; s < 100; ++s)
    {
        const auto z = gen::white (n, rms, 20000 + s);
        const auto wh = welch (z, z, sr);
        mutant() = "window_rect"; const auto wr = welch (z, z, sr); mutant().clear();
        const double var = meanSquare (z);
        const auto sha = sha256Signal (z);
        for (const auto& b : bands)
        {
            const auto sh = bandSums (wh, b.lo, b.hi), sr2 = bandSums (wr, b.lo, b.hi);
            const double bw = (double) sh.bins * wh.binHz();
            const double nominal = rms * rms * bw / (0.5 * sr);
            const double exact = ref2::exactBandPower (z, sr, b.lo, b.lo + bw);
            f << s + 20000 << "," << num (b.fc, 2) << "," << sh.bins << "," << wh.frames << "," << num (db10 (nominal), 5) << ","
              << num (db10 (var * bw / (0.5 * sr)), 5) << "," << num (db10 (exact), 5) << "," << num (db10 (sh.xx), 5) << "," << num (db10 (sr2.xx), 5) << ","
              << sh.xx << "," << exact << "," << sha << "\n";
            acc[b.fc].push_back ({ db10 (sh.xx) - db10 (nominal), db10 (exact) - db10 (nominal), db10 (sh.xx) - db10 (exact), db10 (sr2.xx) - db10 (exact) });
            lin[b.fc].first += sh.xx; lin[b.fc].second += nominal;
        }
    }
    std::ofstream g (outDir + "/stat_summary.csv");
    g << "band_fc,component,n,mean_dB,sd_dB,min_dB,max_dB,ci95_low_dB,ci95_high_dB\n";
    const char* names[4] = { "welch_minus_nominal", "exact_minus_nominal (realisation randomness)", "welch_minus_exact (estimator error)", "welch_rect_minus_exact" };
    for (auto& [fc, v] : acc)
    {
        for (int c = 0; c < 4; ++c)
        {
            double m = 0.0, mn = 1e9, mx = -1e9;
            for (auto& r : v) { m += r[(size_t) c]; mn = std::min (mn, r[(size_t) c]); mx = std::max (mx, r[(size_t) c]); }
            m /= (double) v.size();
            double var = 0.0;
            for (auto& r : v) var += (r[(size_t) c] - m) * (r[(size_t) c] - m);
            const double sd = std::sqrt (var / (double) (v.size() - 1));
            const double half = 1.984 * sd / std::sqrt ((double) v.size());       // t(0.975, 99 dof)
            g << num (fc, 2) << ",\"" << names[c] << "\"," << v.size() << "," << num (m, 4) << "," << num (sd, 4) << "," << num (mn, 4) << "," << num (mx, 4)
              << "," << num (m - half, 4) << "," << num (m + half, 4) << "\n";
        }
        g << num (fc, 2) << ",\"linear mean welch / nominal\"," << v.size() << "," << num (db10 (lin[fc].first / lin[fc].second), 4) << ",,,,,\n";
    }
    // the three v1 seeds (6001-6003): is the low 25 Hz reading the realisation or the estimator?
    {
        std::ofstream v (outDir + "/stat_v1_seeds.csv");
        v << "seed,band_fc,nominal_dB,exact_dB,welch_dB,exact_minus_nominal,welch_minus_exact\n";
        for (unsigned seed : { 6001u, 6002u, 6003u })
        {
            const auto z = gen::white (n, rms, seed);
            const auto wh = welch (z, z, sr);
            for (const auto& b : bands)
            {
                const auto sh = bandSums (wh, b.lo, b.hi);
                const double bw = (double) sh.bins * wh.binHz();
                const double nominal = rms * rms * bw / (0.5 * sr), exact = ref2::exactBandPower (z, sr, b.lo, b.lo + bw);
                v << seed << "," << num (b.fc, 2) << "," << num (db10 (nominal), 4) << "," << num (db10 (exact), 4) << "," << num (db10 (sh.xx), 4) << ","
                  << num (db10 (exact) - db10 (nominal), 4) << "," << num (db10 (sh.xx) - db10 (exact), 4) << "\n";
            }
        }
    }
    // M4 false alarms: the same noise and a PURE delay of it (true timbre change = 0 dB in every band);
    // how often does |delta| exceed the protocol's 0.5 dB at each band?
    {
        std::ofstream v (outDir + "/stat_m4_false_alarm.csv");
        v << "band_fc,n,mean_delta_dB,sd_delta_dB,max_abs_delta_dB,share_over_0.5dB\n";
        std::map<double, Vec> d;
        for (unsigned s = 0; s < 100; ++s)
        {
            const auto z = gen::white (n, rms, 30000 + s);
            const auto w = welch (z, ref::delay (z, 0.0023 * sr, sr), sr);
            for (const auto& b : bands)
            {
                const auto bs = bandSums (w, b.lo, b.hi);
                d[b.fc].push_back (db10 (bs.yy) - db10 (bs.xx));
            }
        }
        for (auto& [fc, x] : d)
        {
            double m = 0, mx = 0; int over = 0;
            for (double e : x) { m += e; mx = std::max (mx, std::abs (e)); if (std::abs (e) > 0.5) ++over; }
            m /= (double) x.size();
            double var = 0; for (double e : x) var += (e - m) * (e - m);
            v << num (fc, 2) << "," << x.size() << "," << num (m, 4) << "," << num (std::sqrt (var / (double) (x.size() - 1)), 4) << "," << num (mx, 4) << ","
              << num ((double) over / (double) x.size(), 3) << "\n";
        }
    }
    std::cout << "stat written to " << outDir << "\n";
    return 0;
}
