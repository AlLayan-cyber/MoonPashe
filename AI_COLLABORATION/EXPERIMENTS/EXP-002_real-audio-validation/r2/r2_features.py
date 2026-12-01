"""R-2: candidate objective features for the audible change on the 808 pair (bass -11 ms).
RESEARCH ONLY - nothing here feeds the plugin or any decision.

    python -I r2_features.py <REAL_AUDIO_VALIDATION folder> <diag data folder> <out folder>

For a reference pair (kick, bass A) and a variant (kick', bass B), per kick hit (onsets from <diag>/<case>_hits.csv)
and for analysis windows moved by -5 / -2 / 0 / +2 / +5 ms it computes on the SUM kick + bass:

 F1 attack / impulse shape (full band, envelope = |x| smoothed 1 ms):
    f1_centroid_ms   temporal centre of envelope energy in [onset - 20, onset + 100] ms
    f1_pre_dB        energy in [onset - 20, onset) re energy in [onset, onset + 50) ms   (anything arriving before the kick)
    f1_rise_ms       10-90 % rise of the envelope in [onset - 20, onset + 50] ms
 F2 interference in time and frequency (< 150 Hz for the time part):
    f2_min_dB        deepest 5 ms frame of the momentary summation index 10log(E_sum / (E_kick + E_bass)), [0, 150) ms
    f2_std_dB        standard deviation of that momentary index over the 30 frames (beating)
    f2_notch_share   share of FFT bins 30-500 Hz where |K + B|^2 < 0.25 (|K|^2 + |B|^2)  (notches deeper than -6 dB), [0, 150) ms
 F3 inter-channel (sum, L vs R):
    f3_icc_lf        correlation of L and R below 150 Hz in [onset - 10, onset + 150) ms
    f3_side_dB       side / mid energy, full band, same window
 F4 joint time structure (< 150 Hz):
    f4_lag_ms        lag of the maximum of the cross-correlation of the kick and bass LF envelopes, +-20 ms (+ = bass later)
    f4_bass_lead_dB  bass LF energy in [onset - 20, onset) re bass LF energy in [onset, onset + 50) ms

Comparisons (paired per hit, variant minus reference): median, IQR, sign consistency; noise floor = the same
difference when only the analysis window moves (+-2 ms) within one condition.
"""
import csv, math, os, sys, cmath, statistics as st
try:
    sys.stdout.reconfigure(errors='replace')
except Exception:
    pass
root, diag, out = sys.argv[1:4]
sys.path.insert(0, os.path.join(root, 'kit', 'tools'))
import wavio
os.makedirs(out, exist_ok=True)

def biquad(x, f, sr, kind):
    w = 2 * math.pi * f / sr; c = math.cos(w); s = math.sin(w) / (2 * 0.7071)
    b0, b1, b2 = ((1 - c) / 2, 1 - c, (1 - c) / 2) if kind == 'lp' else ((1 + c) / 2, -(1 + c), (1 + c) / 2)
    a0, a1, a2 = 1 + s, -2 * c, 1 - s
    y = [0.0] * len(x); x1 = x2 = y1 = y2 = 0.0
    for i, v in enumerate(x):
        o = (b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2) / a0
        x2, x1, y2, y1 = x1, v, y1, o; y[i] = o
    return y

def lp2(x, sr):   # 4th order (two passes) low-pass 150 Hz
    return biquad(biquad(x, 150, sr, 'lp'), 150, sr, 'lp')

def env(x, sr, tau=0.001):
    a = math.exp(-1.0 / (tau * sr)); y = 0.0; o = [0.0] * len(x)
    for i, v in enumerate(x):
        y = max(abs(v), a * y); o[i] = y
    return o

def fft(a):
    a = list(a); n = len(a); j = 0
    for i in range(1, n):
        bit = n >> 1
        while j & bit: j ^= bit; bit >>= 1
        j ^= bit
        if i < j: a[i], a[j] = a[j], a[i]
    L = 2
    while L <= n:
        wl = cmath.exp(-2j * math.pi / L); h = L // 2
        tw = [1.0 + 0j]
        for _ in range(h - 1): tw.append(tw[-1] * wl)
        for s0 in range(0, n, L):
            for k in range(h):
                u = a[s0 + k]; v = a[s0 + k + h] * tw[k]
                a[s0 + k] = u + v; a[s0 + k + h] = u - v
        L <<= 1
    return a

def db(x): return 10 * math.log10(x) if x > 0 else -200.0

class Cond:
    def __init__(self, kick, bass):
        self.sr, k = wavio.read(kick); _, b = wavio.read(bass)
        n = min(len(k[0]), len(b[0]))
        self.kL, self.kR = k[0][:n], k[-1][:n]; self.bL, self.bR = b[0][:n], b[-1][:n]
        self.k = [0.5 * (p + q) for p, q in zip(self.kL, self.kR)]; self.b = [0.5 * (p + q) for p, q in zip(self.bL, self.bR)]
        self.s = [p + q for p, q in zip(self.k, self.b)]
        sr = self.sr
        self.kl, self.bl = lp2(self.k, sr), lp2(self.b, sr)
        self.sl = [p + q for p, q in zip(self.kl, self.bl)]
        self.es = env(self.s, sr)
        self.ekl, self.ebl = env(self.kl, sr, 0.005), env(self.bl, sr, 0.005)
        self.sLl = lp2([p + q for p, q in zip(self.kL, self.bL)], sr); self.sRl = lp2([p + q for p, q in zip(self.kR, self.bR)], sr)
        self.sL = [p + q for p, q in zip(self.kL, self.bL)]; self.sR = [p + q for p, q in zip(self.kR, self.bR)]
        self.n = n

    def feats(self, onset_s, shift_ms):
        sr, n = self.sr, self.n
        on = int(round((onset_s + shift_ms * 1e-3) * sr)); ms = lambda v: int(round(v * 1e-3 * sr))
        rng = lambda a, b: range(max(0, on + ms(a)), min(n, on + ms(b)))
        f = {}
        # F1
        e = self.es; idx = list(rng(-20, 100)); w = [e[i] ** 2 for i in idx]
        f['f1_centroid_ms'] = (sum(wi * (i - on) for wi, i in zip(w, idx)) / max(sum(w), 1e-30)) / sr * 1000
        f['f1_pre_dB'] = db(sum(e[i] ** 2 for i in rng(-20, 0))) - db(sum(e[i] ** 2 for i in rng(0, 50)))
        seg = [e[i] for i in rng(-20, 50)]; pk = max(seg); ip = seg.index(pk)
        t10 = next(j for j in range(ip + 1) if seg[j] >= 0.1 * pk); t90 = next(j for j in range(ip + 1) if seg[j] >= 0.9 * pk)
        f['f1_rise_ms'] = (t90 - t10) / sr * 1000
        # F2 time part
        fr = ms(5); vals = []
        for q in range(30):
            a = on + q * fr; r = range(max(0, a), min(n, a + fr))
            es_ = sum(self.sl[i] ** 2 for i in r); ek = sum(self.kl[i] ** 2 for i in r); eb = sum(self.bl[i] ** 2 for i in r)
            if ek + eb > 0: vals.append(db(es_ / (ek + eb)))
        f['f2_min_dB'] = min(vals); f['f2_std_dB'] = st.pstdev(vals)
        # F2 spectral part
        N = 8192; L = ms(150)
        K = fft([complex(self.k[on + i] * (0.5 - 0.5 * math.cos(2 * math.pi * i / L)) if 0 <= on + i < n and i < L else 0) for i in range(N)])
        B = fft([complex(self.b[on + i] * (0.5 - 0.5 * math.cos(2 * math.pi * i / L)) if 0 <= on + i < n and i < L else 0) for i in range(N)])
        tot = bad = 0
        for q in range(1, N // 2):
            fq = q * sr / N
            if 30 <= fq <= 500:
                den = abs(K[q]) ** 2 + abs(B[q]) ** 2
                if den > 1e-12 * max(1e-30, den):
                    tot += 1; bad += abs(K[q] + B[q]) ** 2 < 0.25 * den
        f['f2_notch_share'] = bad / max(tot, 1)
        # F3
        r = list(rng(-10, 150))
        ll = sum(self.sLl[i] ** 2 for i in r); rr = sum(self.sRl[i] ** 2 for i in r); lr = sum(self.sLl[i] * self.sRl[i] for i in r)
        f['f3_icc_lf'] = lr / math.sqrt(ll * rr) if ll > 0 and rr > 0 else float('nan')
        mid = sum((self.sL[i] + self.sR[i]) ** 2 for i in r); side = sum((self.sL[i] - self.sR[i]) ** 2 for i in r)
        f['f3_side_dB'] = db(side / max(mid, 1e-30))
        # F4
        # envelopes are smooth (5 ms): evaluate on every 12th sample (0.25 ms at 48 kHz) for speed
        D = max(1, ms(0.25)); a = list(rng(-20, 100))[::D]; best = None
        for L_ in range(-ms(20), ms(20) + 1, D):
            c = sum(self.ekl[i] * self.ebl[i + L_] for i in a if 0 <= i + L_ < n)
            if best is None or c > best[0]: best = (c, L_)
        f['f4_lag_ms'] = best[1] / sr * 1000
        f['f4_bass_lead_dB'] = db(sum(self.bl[i] ** 2 for i in rng(-20, 0))) - db(sum(self.bl[i] ** 2 for i in rng(0, 50)))
        return f

def onsets(case):
    return [float(r['onset_s']) for r in csv.DictReader(open(os.path.join(diag, case + '_hits.csv'), encoding='utf-8')) if r['valid'] == '1']

I = lambda p: os.path.join(root, 'input', p)
comparisons = [
    ('808: 0 vs -11 ms (owner: audible, "distorted", "wrong stereo")', 's808_clean', I('s808_src/kick 808 - 0.wav'), I('s808_src/bass 808 -0ms.wav'), I('s808_src/kick 808 - 0.wav'), I('s808_src/bass 808 -11ms.wav')),
    ('808: 0 vs 0 (identical files: null)', 's808_clean', I('s808_src/kick 808 - 0.wav'), I('s808_src/bass 808 -0ms.wav'), I('s808_src/kick 808 - 0.wav'), I('s808_src/bass 808 -0ms.wav')),
    ('k0/b0: 0 vs bass -3 ms (owner: maybe better, unsure)', 'k3_clean', I('k3_src/kick 0 clean.wav'), I('k3_src/bass 0 clean.wav'), I('k3_src/kick 0 clean.wav'), I('k3_gen/bass_m3ms_trim.wav')),
    ('k0/b0: 0 vs bass -5 ms (audibility unknown)', 'k3_clean', I('k3_src/kick 0 clean.wav'), I('k3_src/bass 0 clean.wav'), I('k3_src/kick 0 clean.wav'), I('k3_src/bass -5.wav')),
    ('k0/b0: 0 vs bass inverted (audibility unknown)', 'k3_clean', I('k3_src/kick 0 clean.wav'), I('k3_src/bass 0 clean.wav'), I('k3_src/kick 0 clean.wav'), I('k3_gen/bass_inverted.wav')),
]
SHIFTS = (-5, -2, 0, 2, 5)
names = None
rows = []
summary = []
for label, case, k0, b0, k1, b1 in comparisons:
    A, B = Cond(k0, b0), Cond(k1, b1)
    ons = onsets(case)
    fa = {s: [A.feats(t, s) for t in ons] for s in SHIFTS}
    fb = {s: [B.feats(t, s) for t in ons] for s in SHIFTS}
    names = list(fa[0][0].keys())
    for h, t in enumerate(ons):
        for s in SHIFTS:
            rows.append([label, h, '%.4f' % t, s] + ['%.4f' % fa[s][h][k] for k in names] + ['%.4f' % fb[s][h][k] for k in names])
    for k in names:
        d = [fb[0][h][k] - fa[0][h][k] for h in range(len(ons)) if all(map(math.isfinite, (fb[0][h][k], fa[0][h][k])))]
        noise = [abs(fa[s][h][k] - fa[0][h][k]) for s in (-2, 2) for h in range(len(ons)) if all(map(math.isfinite, (fa[s][h][k], fa[0][h][k])))]
        # does the paired difference keep its median sign and size when all windows move together by +-2 / +-5 ms?
        dsh = {s: st.median([fb[s][h][k] - fa[s][h][k] for h in range(len(ons))]) for s in SHIFTS}
        q = st.quantiles(d, n=4) if len(d) >= 4 else [float('nan')] * 3
        pos = sum(1 for v in d if v > 0); neg = sum(1 for v in d if v < 0)
        summary.append([label, k, len(d), '%.3f' % st.median(d), '%.3f' % q[0], '%.3f' % q[2], '%.2f' % (max(pos, neg) / max(1, len(d))),
                        '%.3f' % st.median(noise), ' / '.join('%+.3f' % dsh[s] for s in SHIFTS)])
    print('done:', label)

with open(os.path.join(out, 'r2_per_hit.csv'), 'w', encoding='utf-8', newline='') as f:
    w = csv.writer(f); w.writerow(['comparison', 'hit', 'onset_s', 'window_shift_ms'] + ['ref_' + k for k in names] + ['var_' + k for k in names]); w.writerows(rows)
with open(os.path.join(out, 'r2_summary.csv'), 'w', encoding='utf-8', newline='') as f:
    w = csv.writer(f)
    w.writerow(['comparison', 'feature', 'hits', 'median_diff_var_minus_ref', 'q25', 'q75', 'sign_consistency', 'noise_floor_median_abs_window_pm2ms', 'median_diff_at_window_shift_-5/-2/0/+2/+5_ms'])
    w.writerows(summary)
print('written', out)
