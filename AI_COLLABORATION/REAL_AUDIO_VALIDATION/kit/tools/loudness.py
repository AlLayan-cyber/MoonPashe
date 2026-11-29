"""Integrated loudness (ITU-R BS.1770-4: K-weighting, 400 ms blocks with 75 % overlap,
absolute gate -70 LUFS, relative gate -10 LU). Channels L and R weighted 1.0. No dependencies."""
import math

def _biquad(x, b0, b1, b2, a1, a2):
    y = [0.0] * len(x); x1 = x2 = y1 = y2 = 0.0
    for i, v in enumerate(x):
        o = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1, y2, y1 = x1, v, y1, o
        y[i] = o
    return y

def _kweight(x, sr):
    # stage 1: high shelf (+4 dB above ~1.7 kHz); stage 2: high-pass ~38 Hz (formulas as in BS.1770 reference implementations)
    G, fc, Q = 3.999843853973347, 1681.974450955533, 0.7071752369554196
    K = math.tan(math.pi * fc / sr); Vh = 10 ** (G / 20.0); Vb = Vh ** 0.4996667741545416
    a0 = 1.0 + K / Q + K * K
    y = _biquad(x, (Vh + Vb * K / Q + K * K) / a0, 2.0 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0,
                2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0)
    fc, Q = 38.13547087602444, 0.5003270373238773
    K = math.tan(math.pi * fc / sr); a0 = 1.0 + K / Q + K * K
    return _biquad(y, 1.0, -2.0, 1.0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0)

def integrated(sr, chans):
    w = [_kweight(c, sr) for c in chans]
    n = len(w[0]); blk = int(0.4 * sr); hop = int(0.1 * sr)
    if n < blk:
        return float('-inf')
    sq = [[v * v for v in c] for c in w]
    pre = [[0.0] * (n + 1) for _ in sq]
    for c in range(len(sq)):
        acc = 0.0; p = pre[c]
        for i, v in enumerate(sq[c]):
            acc += v; p[i + 1] = acc
    z = []
    for s in range(0, n - blk + 1, hop):
        z.append(sum((pre[c][s + blk] - pre[c][s]) / blk for c in range(len(sq))))
    lk = lambda v: -0.691 + 10 * math.log10(v) if v > 0 else float('-inf')
    g1 = [v for v in z if lk(v) > -70.0]
    if not g1:
        return float('-inf')
    rel = lk(sum(g1) / len(g1)) - 10.0
    g2 = [v for v in g1 if lk(v) > rel]
    return lk(sum(g2) / len(g2)) if g2 else float('-inf')
