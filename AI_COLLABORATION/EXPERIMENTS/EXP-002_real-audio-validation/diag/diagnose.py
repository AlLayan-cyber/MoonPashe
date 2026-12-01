"""I-1 / I-2 diagnostic layer (EXPERIMENT ONLY - not part of the plugin, does not change audio).

    python -I diagnose.py <diag data folder> <runs folder> <run prefix> <out folder> <input folder>

Inputs
  <diag data folder>/<case>_hits.csv, _groups.csv, _current.csv   (MoonPhaseValidate diagdata, bench v2.7)
  <runs folder>/<run prefix><case>/profile_TA.csv and <case>/T1_w*_per_hit.csv   (the real plugin, stage TA)

What it does, per case, per scope (w1, w2, w3 = the plugin's own ANALYZE windows; song = emulated current logic)
and per minimum of independent events (2, 3, 5):
  1. groups hits by note (dominant bass frequency, semitone);
  2. counts INDEPENDENT events per group: hits of one note are repeats of one event when their context matches -
     bass phase at the note frequency in [onset, +50 ms] within REPEAT_PHASE_DEG, kick peak within REPEAT_KICK_DB,
     summation index within REPEAT_IDX_DB (I-2);
  3. a group CANCELS when its summation index without correction is <= CANCEL_DB and some correction of the TRACK
     ALIGN family would raise it by >= FIXABLE_DB; a group is HARMED by an applied plugin correction when the
     plugin's own per-hit change averages <= HARM_DB over the group's hits;
  4. a group's finding is RELIABLE when it has >= min independent events and (for CANCELS) the classification is the
     same with the analysis window moved by -2 / 0 / +2 ms;
  5. the diagnostic status:
        plugin says AlreadyAligned / NoSafeImprovement / NoStableSolution:
            reliable cancelling group  -> NOTE_CONFLICT
            only unreliable ones       -> INSUFFICIENT_DATA
        plugin says Result (correction applied):
            reliable harmed group      -> NOTE_CONFLICT (the single correction is not safe for all notes)
            only unreliable ones       -> INSUFFICIENT_DATA
        otherwise                      -> the plugin's status unchanged
All thresholds are PRELIMINARY (CORRECTIVE_PLAN_v3, section 2: no K3/K1 material to fix them yet).
"""
import csv, os, sys, math, glob, collections
try:
    sys.stdout.reconfigure(errors='replace')
except Exception:
    pass

CANCEL_DB, FIXABLE_DB, HARM_DB = -2.0, 1.5, -1.0
REPEAT_PHASE_DEG, REPEAT_KICK_DB, REPEAT_IDX_DB = 10.0, 1.0, 0.25
MIN_EVENTS = (2, 3, 5)
QUIET = {'AlreadyAligned', 'NoSafeImprovement', 'NoStableSolution'}

data, runs, prefix, out, inputs = sys.argv[1:6]

def duration_s(case):
    """file length from the case's kick WAV header (same length rule as the bench)"""
    import struct
    cfg = os.path.join(inputs, case, 'case.txt')
    kick = [l.split('=', 1)[1].strip() for l in open(cfg, encoding='utf-8') if l.startswith('kick=')][0]
    b = open(os.path.join(inputs, case, kick), 'rb').read(1 << 16)
    i = 12; sr = ba = None
    while i + 8 <= len(b):
        cid = b[i:i+4]; sz = struct.unpack('<I', b[i+4:i+8])[0]
        if cid == b'fmt ': _, _, sr, _, ba, _ = struct.unpack('<HHIIHH', b[i+8:i+24])
        if cid == b'data':
            return (os.path.getsize(os.path.join(inputs, case, kick)) - (i + 8)) / ba / sr if sz in (0, 0xFFFFFFFF) else sz / ba / sr
        i += 8 + sz + (sz & 1)

def in_scope(t, sc, n, W=5.6):
    rng = {'w1': (0.0, W), 'w2': ((n - W) / 2, (n - W) / 2 + W), 'w3': (n - W, n), 'song': (0.0, n + 1)}[sc]
    return rng[0] <= t < rng[1]
os.makedirs(out, exist_ok=True)

def phdiff(a, b):
    d = abs(a - b) % 360.0
    return min(d, 360.0 - d)

def n_eff(hits):
    clusters = []
    for h in hits:
        for c in clusters:
            r = c[0]
            if phdiff(h['phase'], r['phase']) <= REPEAT_PHASE_DEG and abs(h['kick'] - r['kick']) <= REPEAT_KICK_DB and abs(h['idx'] - r['idx']) <= REPEAT_IDX_DB:
                c.append(h); break
        else:
            clusters.append([h])
    return len(clusters)

MSG = {
    'NOTE_CONFLICT': 'Разные ноты баса требуют разных поправок: на нотах {notes} бочка и бас гасят друг друга (или общая поправка их ухудшает). Одна общая поправка не может считаться безопасной.',
    'INSUFFICIENT_DATA': 'Возможен конфликт на нотах {notes}, но независимых ударов для уверенного вывода недостаточно. Нажмите ANALYZE на более длинном или другом участке.',
}

matrix = []
group_rows = []
for hf in sorted(glob.glob(os.path.join(data, '*_hits.csv'))):
    case = os.path.basename(hf)[:-len('_hits.csv')]
    hits = []
    for r in csv.DictReader(open(hf, encoding='utf-8')):
        hits.append({'i': int(r['hit']), 't': float(r['onset_s']), 'note': r['note'], 'valid': r['valid'] == '1',
                     'kick': float(r['kick_peak_dB']), 'phase': float(r['bass_phase_deg']), 'idx': float(r['idx_0_dB'])})
    groups = collections.defaultdict(dict)        # (scope, note) -> shift -> row
    for r in csv.DictReader(open(os.path.join(data, case + '_groups.csv'), encoding='utf-8')):
        groups[(r['scope'], r['note'])][r['shift_ms']] = r
    current = {r['scope']: r for r in csv.DictReader(open(os.path.join(data, case + '_current.csv'), encoding='utf-8'))}
    rund = glob.glob(os.path.join(runs, prefix + case))
    prof = {}
    perhit = {}
    if rund:
        for r in csv.DictReader(open(os.path.join(rund[0], 'profile_TA.csv'), encoding='utf-8')):
            prof[r['config']] = r
        for w in ('w1', 'w2', 'w3'):
            p = os.path.join(rund[0], case, 'T1_%s_per_hit.csv' % w)
            if os.path.exists(p):
                perhit[w] = [float(x['delta_dB']) for x in csv.DictReader(open(p, encoding='utf-8'))]
    scope_hits = {}
    for (sc, note), rows in groups.items():
        scope_hits.setdefault(sc, set())
    # scope membership from groups file hit counts is not per hit; recompute from the windows used by diagdata
    dur = duration_s(case)
    for sc in ('w1', 'w2', 'w3', 'song'):
        for minev in MIN_EVENTS:
            if sc == 'song':
                verdict = current['song']['verdict'] if 'song' in current else '?'
                source = 'emulated'
                applied = verdict == 'Result'
                ph = None
            else:
                pr = prof.get('T1_' + sc, {})
                verdict = pr.get('plugin_status', '?').split(' ')[0]
                source = 'plugin'
                applied = pr.get('applied') == 'yes'
                ph = perhit.get(sc)
            cancel_rel, cancel_unrel, harm_rel, harm_unrel, details = [], [], [], [], []
            for (gsc, note), rows in sorted(groups.items()):
                if gsc != sc or '0' not in rows:
                    continue
                gh = [h for h in hits if h['valid'] and h['note'] == note]
                r0 = rows['0']
                cls = []
                for s in ('-2', '0', '2'):
                    r = rows.get(s)
                    cls.append(r is not None and float(r['base_index_dB']) <= CANCEL_DB and float(r['best_fix_gain_dB']) >= FIXABLE_DB)
                cancels = cls[1]
                stable = len(set(cls)) == 1
                gs = [h for h in gh if in_scope(h['t'], sc, dur)]
                assert len(gs) == int(r0['hits']), (case, sc, note, len(gs), r0['hits'])
                ne = n_eff(gs)
                if cancels:
                    (cancel_rel if (ne >= minev and stable) else cancel_unrel).append(note)
                harm = None
                if applied and ph is not None and len(ph) != len(hits):
                    details.append('PLUGIN PER-HIT COUNT %d != BENCH HITS %d: harm not evaluated' % (len(ph), len(hits)))
                if applied and ph is not None and len(ph) == len(hits):
                    vals = [ph[h['i']] for h in gh if h['i'] < len(ph)]
                    if vals:
                        harm = sum(vals) / len(vals)
                        ne_song = n_eff(gh)
                        if harm <= HARM_DB:
                            (harm_rel if ne_song >= minev else harm_unrel).append(note)
                details.append('%s: n=%s n_eff=%d idx %s dB, fix +%s dB, stable %s%s' % (
                    note, r0['hits'], ne, r0['base_index_dB'], r0['best_fix_gain_dB'], 'yes' if stable else 'no',
                    '' if harm is None else ', plugin change %+.2f dB' % harm))
                if minev == 3:
                    group_rows.append([case, sc, note, r0['hits'], ne, r0['base_index_dB'], r0['best_fix_gain_dB'],
                                       'yes' if stable else 'no', 'cancels' if cancels else '', '' if harm is None else '%.2f' % harm])
            status = verdict
            reason = ''
            if verdict in QUIET:
                if cancel_rel:
                    status, reason = 'NOTE_CONFLICT', MSG['NOTE_CONFLICT'].format(notes=', '.join(cancel_rel))
                elif cancel_unrel:
                    status, reason = 'INSUFFICIENT_DATA', MSG['INSUFFICIENT_DATA'].format(notes=', '.join(cancel_unrel))
            elif verdict == 'Result' and applied:
                if harm_rel:
                    status, reason = 'NOTE_CONFLICT', MSG['NOTE_CONFLICT'].format(notes=', '.join(harm_rel))
                elif harm_unrel:
                    status, reason = 'INSUFFICIENT_DATA', MSG['INSUFFICIENT_DATA'].format(notes=', '.join(harm_unrel))
            matrix.append([case, sc, source, minev, verdict, status, 'changed' if status != verdict else '',
                           ';'.join(cancel_rel), ';'.join(cancel_unrel), ';'.join(harm_rel), ';'.join(harm_unrel), reason])

with open(os.path.join(out, 'diag_matrix.csv'), 'w', encoding='utf-8', newline='') as f:
    w = csv.writer(f)
    w.writerow(['case', 'scope', 'verdict_source', 'min_events', 'verdict_before', 'diagnostic_status', 'changed',
                'cancelling_reliable', 'cancelling_unreliable', 'harmed_reliable', 'harmed_unreliable', 'explanation'])
    w.writerows(matrix)
with open(os.path.join(out, 'diag_groups.csv'), 'w', encoding='utf-8', newline='') as f:
    w = csv.writer(f)
    w.writerow(['case', 'scope', 'note', 'hits', 'n_eff', 'base_index_dB', 'best_fix_gain_dB', 'stable_pm2ms', 'class', 'plugin_change_dB'])
    w.writerows(group_rows)
print('written', out)
