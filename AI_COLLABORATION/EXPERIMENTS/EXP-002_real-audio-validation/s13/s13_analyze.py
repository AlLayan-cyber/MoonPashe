"""S-1 / S-3 analysis of the s13 data (bench v2.10). RESEARCH ONLY.

    python -I s13_analyze.py <data folder> <out folder>

S-1, per analysis scope (window or whole file) and threshold (0.1 / 0.3 / 0.5 dB below the best peak):
  points  - local maxima of the analyzer's gain grid within the threshold
  ridges  - connected groups of those points. Two points are neighbours when their EFFECTIVE PHASE
            e = rotation + 180 * inverted differs by <= 15 deg (circular; rotation 180 normal == rotation 0 inverted)
            and their delays differ by <= 1.5 ms. A point is therefore never a separate solution just because it is
            the next grid cell of the same ridge; delays one note period apart stay separate ridges.
  per ridge: delay range, effective-phase range, whether both polarities occur
  gap     - best gain minus the best gain of the second ridge (dB); None if only one ridge exists in the 1 dB set
S-1 vs instability (mode A): a transition between consecutive windows is a JUMP when the analyzer's own choice changes
  (delay by > 1 ms, rotation by >= 15 deg, or polarity). Metrics of the earlier window are compared for jump / no jump.
S-3: modes A (windows), B (whole file), C (segment sets; plugin grids delay x polarity; bench model full family).
"""
import csv, glob, os, sys, statistics as st, collections
try:
    sys.stdout.reconfigure(errors='replace')
except Exception:
    pass
data, out = sys.argv[1:3]
os.makedirs(out, exist_ok=True)
CASES = ['k3b_clean', 'k3b_inv', 'k3b_early5', 'k3b_late5', 'moon_kick_bass', 's808_clean', 'bruhti_kick_bass']
OWNER = {'k3b_clean': (0.0, 0), 'k3b_inv': (0.0, 1), 'k3b_early5': (5.0, 0), 'k3b_late5': (-5.0, 0)}   # correction that restores the owner's 0
TH = (0.1, 0.3, 0.5)

def eff(rot, inv):
    return (rot + 180.0 * inv) % 360.0

def cdist(a, b):
    d = abs(a - b) % 360.0
    return min(d, 360.0 - d)

def ridges(pts):
    n = len(pts); parent = list(range(n))
    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]; i = parent[i]
        return i
    for i in range(n):
        for j in range(i + 1, n):
            if abs(pts[i]['d'] - pts[j]['d']) <= 1.5 and cdist(pts[i]['e'], pts[j]['e']) <= 15.0 + 1e-6:
                parent[find(i)] = find(j)
    g = collections.defaultdict(list)
    for i in range(n):
        g[find(i)].append(pts[i])
    return sorted(g.values(), key=lambda r: -max(p['g'] for p in r))

def s1(peaks):
    best = max(p['g'] for p in peaks)
    res = {}
    for t in TH:
        pts = [p for p in peaks if p['g'] >= best - t]
        rg = ridges(pts)
        r0 = rg[0]
        res[t] = {'points': len(pts), 'ridges': len(rg),
                  'best_ridge_delay_range': max(p['d'] for p in r0) - min(p['d'] for p in r0),
                  'best_ridge_phase_range': max(cdist(a['e'], b['e']) for a in r0 for b in r0),
                  'delay_span_all': max(p['d'] for p in pts) - min(p['d'] for p in pts),
                  'both_polarities': len(set(p['i'] for p in pts)) > 1}
    rg1 = ridges([p for p in peaks if p['g'] >= best - 1.0])
    gap = None
    if len(rg1) > 1:
        gap = best - max(p['g'] for p in rg1[1])
    res['gap'] = gap
    res['best'] = best
    return res

def load_peaks(path):
    by = collections.defaultdict(list)
    for r in csv.DictReader(open(path, encoding='utf-8')):
        by[r['scope']].append({'g': float(r['gain_dB']), 'd': float(r['delay_ms']), 'rot': float(r['rotation_deg']), 'i': int(r['inverted']),
                               'e': eff(float(r['rotation_deg']), int(r['inverted']))})
    return by

summary_rows = []
s1_rows = []
jump_rows = []
lines = []
for case in CASES:
    pa = os.path.join(data, case + '_A_peaks.csv')
    if not os.path.exists(pa):
        continue
    A = load_peaks(pa)
    win = list(csv.DictReader(open(os.path.join(data, case + '_A_windows.csv'), encoding='utf-8')))
    B = list(csv.DictReader(open(os.path.join(data, case + '_B_whole.csv'), encoding='utf-8')))[0]
    Bp = load_peaks(os.path.join(data, case + '_B_peaks.csv'))['whole']
    Cp = list(csv.DictReader(open(os.path.join(data, case + '_C_plugin.csv'), encoding='utf-8')))
    Cq = list(csv.DictReader(open(os.path.join(data, case + '_C_proto.csv'), encoding='utf-8')))
    # ---- S-1 per window
    met = {}
    for w in win:
        if w['window_s'] in A and A[w['window_s']]:
            met[w['window_s']] = s1(A[w['window_s']])
            m = met[w['window_s']]
            s1_rows.append([case, w['window_s'], w['status'], w['delay_ms'], w['invert'], w['rotation_deg'], w['rotation_hz']] +
                           sum([[m[t]['points'], m[t]['ridges'], '%.2f' % m[t]['best_ridge_delay_range'], '%.0f' % m[t]['best_ridge_phase_range'], '%.2f' % m[t]['delay_span_all'], int(m[t]['both_polarities'])] for t in TH], []) +
                           ['' if m['gap'] is None else '%.3f' % m['gap']])
    # ---- jumps
    for a, b in zip(win, win[1:]):
        if a['window_s'] not in met:
            continue
        jump = abs(float(a['delay_ms']) - float(b['delay_ms'])) > 1.0 or abs(float(a['rotation_deg']) - float(b['rotation_deg'])) >= 15 or a['invert'] != b['invert']
        m = met[a['window_s']]
        jump_rows.append([case, a['window_s'], int(jump), m[0.3]['points'], m[0.3]['ridges'], '' if m['gap'] is None else '%.3f' % m['gap']])
    mb = s1(Bp)
    # ---- S-3 summary
    choices_A = collections.Counter((round(float(w['delay_ms'])), int(w['invert']), int(float(w['rotation_deg']))) for w in win)
    resA = sum(1 for w in win if w['status'] == 'Result')
    def pick(rows, setname, agg):
        for r in rows:
            if r['set'] == setname and r['aggregate'] == agg:
                return r
    cp_all_mean, cp_all_mm = pick(Cp, 'all', 'mean_dB'), pick(Cp, 'all', 'maximin_dB')
    cq_all, cq_mm = pick(Cq, 'all', 'pooled_energy'), pick(Cq, 'all', 'maximin_dB')
    def distinct(rows, agg, sets_prefix=('all', 'first_half', 'second_half', 'random')):
        c = set()
        for r in rows:
            if r['aggregate'] == agg and r['set'].startswith(sets_prefix):
                c.add((round(float(r['delay_ms'])), r['inverted'], r.get('rotation_deg', '0')))
        return len(c)
    summary_rows.append({
        'case': case, 'windows': len(win), 'A_result_share': '%d/%d' % (resA, len(win)), 'A_distinct_choices': len(choices_A),
        'A_top_choices': '; '.join('%+d ms inv%d rot%d x%d' % (k[0], k[1], k[2], v) for k, v in choices_A.most_common(3)),
        'S1_points03_median': st.median(m[0.3]['points'] for m in met.values()), 'S1_ridges03_median': st.median(m[0.3]['ridges'] for m in met.values()),
        'S1_gap_median': '%.2f' % st.median([m['gap'] for m in met.values() if m['gap'] is not None]) if any(m['gap'] is not None for m in met.values()) else '',
        'B': '%s %+.2f ms inv%s rot%s (%s dB, cons %s)' % (B['status'], float(B['delay_ms']), B['invert'], B['rotation_deg'], B['sum_gain_dB'], B['consistency']),
        'B_points03': mb[0.3]['points'], 'B_ridges03': mb[0.3]['ridges'], 'B_gap': '' if mb['gap'] is None else '%.2f' % mb['gap'],
        'Cplugin_mean': '%+.2f ms inv%s (%s dB, near %s)' % (float(cp_all_mean['delay_ms']), cp_all_mean['inverted'], cp_all_mean['score_dB'], cp_all_mean['near_0.3dB']),
        'Cplugin_maximin': '%+.2f ms inv%s (%s dB)' % (float(cp_all_mm['delay_ms']), cp_all_mm['inverted'], cp_all_mm['score_dB']),
        'Cplugin_distinct_over_sets': distinct(Cp, 'mean_dB'),
        'Cproto_pooled': '%+.2f ms rot%s inv%s (%s dB, near %s)' % (float(cq_all['delay_ms']), cq_all['rotation_deg'], cq_all['inverted'], cq_all['score_dB'], cq_all['near_0.3dB']),
        'Cproto_maximin': '%+.2f ms rot%s inv%s (%s dB)' % (float(cq_mm['delay_ms']), cq_mm['rotation_deg'], cq_mm['inverted'], cq_mm['score_dB']),
        'Cproto_distinct_over_sets': distinct(Cq, 'pooled_energy'),
        'singles': '; '.join('%s: %+.1f ms inv%s (%s)' % (r['set'], float(r['delay_ms']), r['inverted'], r['score_dB']) for r in Cp if r['set'].startswith('single') and r['aggregate'] == 'mean_dB'),
        'all_mean_per_segment': cp_all_mean['per_segment_gain_dB'],
    })

with open(os.path.join(out, 's1_windows.csv'), 'w', encoding='utf-8', newline='') as f:
    w = csv.writer(f)
    w.writerow(['case', 'window_s', 'status', 'delay_ms', 'invert', 'rotation_deg', 'rotation_hz'] +
               sum([['pts_%s' % t, 'ridges_%s' % t, 'best_ridge_delay_range_ms_%s' % t, 'best_ridge_phase_range_deg_%s' % t, 'delay_span_all_ms_%s' % t, 'both_polarities_%s' % t] for t in TH], []) + ['gap_to_2nd_ridge_dB'])
    w.writerows(s1_rows)
with open(os.path.join(out, 's1_jumps.csv'), 'w', encoding='utf-8', newline='') as f:
    w = csv.writer(f); w.writerow(['case', 'window_s', 'jump_to_next', 'pts_0.3', 'ridges_0.3', 'gap_dB']); w.writerows(jump_rows)
with open(os.path.join(out, 's3_summary.csv'), 'w', encoding='utf-8', newline='') as f:
    w = csv.DictWriter(f, fieldnames=list(summary_rows[0].keys())); w.writeheader(); w.writerows(summary_rows)

# jump association
print('S-1 vs jumps (earlier window metrics):')
by = collections.defaultdict(lambda: {0: [], 1: []})
for r in jump_rows:
    by['ALL'][r[2]].append(r)
    by[r[0]][r[2]].append(r)
for k, v in by.items():
    def med(lst, i):
        vals = [float(x[i]) for x in lst if x[i] != '']
        return ('%.2f' % st.median(vals)) if vals else '-'
    print('  %-17s jumps %2d / %2d | pts0.3 med: jump %s, stay %s | ridges0.3: jump %s, stay %s | gap: jump %s, stay %s' % (
        k, len(v[1]), len(v[0]) + len(v[1]), med(v[1], 3), med(v[0], 3), med(v[1], 4), med(v[0], 4), med(v[1], 5), med(v[0], 5)))
for r in summary_rows:
    print(r)
