"""Per-hit context for a real-audio TA run: dominant bass frequency inside each hit window,
joined with the per-hit summation change of a configuration.

    python -I per_hit_notes.py <case run folder> <config, e.g. T1_w1>
    python -I per_hit_notes.py <case run folder> T2_follow      (FOLLOW stage: F2 direction, F3 spread per note)

Reads in_bass.wav (float32 WAV written by MoonPhaseValidate) and <config>_per_hit.csv.
The dominant frequency is the peak of a Hann-windowed DFT scan 30-150 Hz in 0.5 Hz steps over
the hit window [onset - 10 ms, onset + 150 ms]. Descriptive only (no decision is based on it).
"""
import csv, math, struct, sys, os, collections
try:
    sys.stdout.reconfigure(errors='replace')
except Exception:
    pass

def read_float_wav(path):
    b = open(path, 'rb').read()
    i = 12; fmt = None; data = None
    while i + 8 <= len(b):
        cid = b[i:i+4]; sz = struct.unpack('<I', b[i+4:i+8])[0]
        if cid == b'fmt ': fmt = struct.unpack('<HHIIHH', b[i+8:i+24])
        if cid == b'data': data = b[i+8:i+8+sz]
        i += 8 + sz + (sz & 1)
    tag, ch, sr, _, ba, bits = fmt
    assert bits == 32, 'expects float32 WAV from the bench'
    n = len(data) // ba
    vals = struct.unpack('<%df' % (n * ch), data[:n * ba])
    return sr, [0.5 * (vals[2*k] + vals[2*k+1]) for k in range(n)] if ch == 2 else list(vals)

def dominant(x, sr, a, b):
    seg = x[max(0, a):min(len(x), b)]
    n = len(seg)
    w = [0.5 - 0.5 * math.cos(2 * math.pi * k / (n - 1)) for k in range(n)]
    best, bf = -1.0, 0.0
    f = 30.0
    while f <= 150.0:
        c = s = 0.0
        step = 2 * math.pi * f / sr
        for k in range(n):
            v = seg[k] * w[k]; c += v * math.cos(step * k); s += v * math.sin(step * k)
        p = c * c + s * s
        if p > best: best, bf = p, f
        f += 0.5
    return bf

run, cfg = sys.argv[1], sys.argv[2]
sr, bass = read_float_wav(os.path.join(run, 'in_bass.wav'))
if cfg == 'T2_follow':
    # FOLLOW (protocol v1.3, F2/F3): per bass note, the phase FOLLOW added on top of T1:
    # median, spread (max-min), share of hits with the majority sign, and T2-T1 summation change
    rows = list(csv.DictReader(open(os.path.join(run, 'T2_follow_per_hit.csv'))))
    def note(f):
        m = round(12 * math.log2(f / 440.0)) + 69
        return ['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'][m % 12] + str(m // 12 - 1)
    g = collections.OrderedDict()
    for r in rows:
        on = int(round(float(r['onset_s']) * sr))
        f0 = dominant(bass, sr, on - int(0.010 * sr), on + int(0.150 * sr))
        g.setdefault(note(f0), []).append((f0, float(r['phase_vs_T1_deg']), float(r['T2_minus_T1_dB']) if r['T2_minus_T1_dB'] else float('nan'), r['at_search_limit']))
    # a hit counts as "FOLLOW acted" when |phase vs T1| >= 1 deg; the sign share is computed over acting hits only
    print('| bass note | hits | FOLLOW acted (abs phase >= 1 deg) | phase of acting hits: median, deg | spread of acting hits, deg | sign consistency of acting hits | median T2-T1 M2, dB | at search limit |')
    print('|---|---|---|---|---|---|---|---|')
    for k in sorted(g, key=lambda k: g[k][0][0]):
        v = g[k]; dm = sorted(x[2] for x in v)
        act = sorted(x[1] for x in v if abs(x[1]) >= 1.0)
        if act:
            pos = sum(1 for x in act if x > 0); share = max(pos, len(act) - pos) / len(act)
            med, spr, sh = f"{act[len(act)//2]:+.1f}", f"{act[-1]-act[0]:.1f}", f"{share:.2f}"
        else:
            med, spr, sh = '-', '-', '-'
        print(f"| {k} | {len(v)} | {len(act)} of {len(v)} | {med} | {spr} | {sh} | {dm[len(dm)//2]:+.2f} | {sum(1 for x in v if x[3]=='yes')} |")
    sys.exit(0)
rows = list(csv.DictReader(open(os.path.join(run, cfg + '_per_hit.csv'))))
out = []
for r in rows:
    on = int(round(float(r['onset_s']) * sr))
    out.append((r['hit'], float(r['onset_s']), dominant(bass, sr, on - int(0.010 * sr), on + int(0.150 * sr)), float(r['delta_dB']), float(r['index_before_dB'])))
with open(os.path.join(run, cfg + '_per_hit_notes.csv'), 'w', newline='') as f:
    wr = csv.writer(f); wr.writerow(['hit', 'onset_s', 'bass_dominant_Hz', 'delta_dB', 'index_before_dB'])
    for o in out: wr.writerow([o[0], '%.4f' % o[1], '%.1f' % o[2], '%.3f' % o[3], '%.3f' % o[4]])
# summary by note (rounded to the nearest semitone of A440)
def note(f):
    m = round(12 * math.log2(f / 440.0)) + 69
    return ['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'][m % 12] + str(m // 12 - 1)
g = collections.OrderedDict()
for o in sorted(out, key=lambda o: o[2]): g.setdefault(note(o[2]), []).append(o)
print('| bass note (dominant) | hits | median change of M2, dB | better > 0.5 | worse < -0.5 | median M2 before, dB |')
print('|---|---|---|---|---|---|')
for k, v in g.items():
    d = sorted(x[3] for x in v); ib = sorted(x[4] for x in v)
    print(f"| {k} (~{v[0][2]:.0f}-{v[-1][2]:.0f} Hz) | {len(v)} | {d[len(d)//2]:+.2f} | {sum(x>0.5 for x in d)} | {sum(x<-0.5 for x in d)} | {ib[len(ib)//2]:+.2f} |")
