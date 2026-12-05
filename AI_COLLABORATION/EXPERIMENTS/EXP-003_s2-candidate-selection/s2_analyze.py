"""EXP-003: tables for S2_RESEARCH_REPORT.md from a MoonPhaseS2 run.

    python -I s2_analyze.py <results folder> <EXP-003 folder>

Reads decisions.csv, metrics.csv, spread.csv, known.csv, renders.csv of the run; writes
S2_DECISION_TABLE.csv and S2_METRICS.csv (copies with the study's names) and summary_tables.md.
Descriptive only: no new thresholds, no combined score.
"""
import csv, os, shutil, statistics, sys, collections
try:
    sys.stdout.reconfigure(errors='replace')
except Exception:
    pass

res, exp = sys.argv[1], sys.argv[2]
rd = lambda f: list(csv.DictReader(open(os.path.join(res, f), encoding='utf-8')))
dec, met, spr, kn, ren = rd('decisions.csv'), rd('metrics.csv'), rd('spread.csv'), rd('known.csv'), rd('renders.csv')
shutil.copyfile(os.path.join(res, 'decisions.csv'), os.path.join(exp, 'S2_DECISION_TABLE.csv'))
shutil.copyfile(os.path.join(res, 'metrics.csv'), os.path.join(exp, 'S2_METRICS.csv'))

CASES = ['k3b_clean', 'k3b_inv', 'k3b_early5', 'k3b_late5', 's808_clean', 's808_bass_m11', 'moon_kick_bass', 'bruhti_kick_bass']
STRAT = ['BASELINE', 'S2', 'HYBRID']
f = lambda x: float(x) if x not in ('nan', '', 'inf', '-inf') else (float('-inf') if x == '-inf' else (float('inf') if x == 'inf' else float('nan')))
def fmt(v, d=2):
    if isinstance(v, str): return v
    if v != v: return '-'
    if v == float('-inf'): return '-inf'
    return f'{v:+.{d}f}' if d else f'{v:.0f}'
med = lambda v: statistics.median(v) if v else float('nan')
out = []
P = out.append

def default_rows(case, scope):
    return [r for r in dec if r['case'] == case and r['scope'] == scope and r['variant'] == 'default']

# T1 spread
P('## T1. Разброс решений по окнам (5 с, шаг 0.5 с), варианты по умолчанию\n')
P('| материал | стратегия | окон | разных решений | отказов | поправок | задержки, мс | окон с инверсией | медиана попарного различия эффекта, дБ | доля пар практически одинаковых (< −20 дБ) | доля окон = решению по всему файлу |')
P('|---|---|---|---|---|---|---|---|---|---|---|')
for c in CASES:
    for s in STRAT:
        for r in spr:
            if r['case'] == c and r['strategy'] == s and r['variant'] == 'default':
                P(f"| {c} | {s} | {r['windows']} | {r['distinct_applied']} | {r['refusals']} | {r['results']} | {r['delay_min_ms']}…{r['delay_max_ms']} | {r['inverted_windows']} | {r['median_pairwise_effect_dB']} | {r['share_pairs_effect_below_m20dB']} | {r['share_windows_same_as_whole']} |")

# T2 whole-file decisions
P('\n## T2. Решение по всему файлу (S-3) и его действие на всю песню\n')
P('| материал | стратегия | статус | поправка | НЧ, дБ | punch, дБ | click, дБ | атака, мс | центр, мс | ранние 30 мс, п.п. | нот лучше / хуже | конфликт нот | ошибка восстановления, дБ | плагин на всём файле |')
P('|---|---|---|---|---|---|---|---|---|---|---|---|---|---|')
for c in CASES:
    for r in default_rows(c, 'whole'):
        P(f"| {c} | {r['strategy']} | {r['verdict']} | {r['applied']} | {r['song_lf_dB']} | {r['song_punch_dB']} | {r['song_click_dB']} | {r['song_attack_ms']} | {r['song_centroid_ms']} | {r['song_early_pp']} | {r['song_notes_better']} / {r['song_notes_worse']} | {'да' if r['song_conflict'] == '1' else 'нет'} | {r['restoration_dB']} | {r['plugin_status']} {r['plugin_delay_ms']} мс / {r['plugin_rotation_deg']}° {'inv' if r['plugin_invert'] == '1' else ''} |")

# T3 per-window effects on the whole song
P('\n## T3. Решения по окнам: действие каждой поправки на всю песню (медианы по окнам)\n')
P('| материал | стратегия | НЧ песни, дБ | punch, дБ | click, дБ | центр, мс | окон с конфликтом нот (одна нота лучше, другая хуже) | доля ударов с НЧ хуже на 0.5 дБ | доля ударов с атакой медленнее на 1 мс | окон «отказ» |')
P('|---|---|---|---|---|---|---|---|---|---|')
for c in CASES:
    for s in STRAT:
        rows = [r for r in default_rows(c, 'window') if r['strategy'] == s]
        if not rows: continue
        g = lambda k: med([f(r[k]) for r in rows])
        conf = sum(r['song_conflict'] == '1' for r in rows)
        refus = sum(r['verdict'] != 'Result' for r in rows)
        P(f"| {c} | {s} | {fmt(g('song_lf_dB'))} | {fmt(g('song_punch_dB'))} | {fmt(g('song_click_dB'))} | {fmt(g('song_centroid_ms'))} | {conf} из {len(rows)} | {fmt(g('song_share_hits_lf_worse'))} | {fmt(g('song_share_hits_attack_worse'))} | {refus} |")

# T4 known pairs
P('\n## T4. Пары с известным ответом: насколько поправка возвращает эталонный бас (НЧ, окна ударов)\n')
P('Ошибка восстановления = энергия (исправленный бас − эталонный бас) / энергия эталона, дБ. −inf = точное совпадение. Для «clean» эталон = сам файл, поэтому любая поправка даёт ошибку.\n')
P('| материал | ответ | лучший кандидат семейства (оракул) | без поправки, дБ | стратегия | по всему файлу, дБ | медиана по окнам, дБ | окон лучше, чем без поправки | окон с ошибкой < −10 дБ |')
P('|---|---|---|---|---|---|---|---|---|')
for r in kn:
    c = r['case']; unc = f(r['uncorrected_restoration_dB'])
    for s in STRAT:
        w = [f(x['restoration_dB']) for x in default_rows(c, 'window') if x['strategy'] == s]
        wh = [x for x in default_rows(c, 'whole') if x['strategy'] == s]
        better = sum(v < unc for v in w); good = sum(v < -10 for v in w)
        P(f"| {c} | {r['answer']} | {r['oracle_candidate']} ({r['oracle_restoration_dB']}) | {r['uncorrected_restoration_dB']} | {s} | {wh[0]['restoration_dB'] if wh else '-'} | {fmt(med(w))} | {better} из {len(w)} | {good} из {len(w)} |")

# T5 / T6 sensitivity
for strat, title in (('S2', 'T5. Чувствительность S-2 к весам'), ('HYBRID', 'T6. Чувствительность HYBRID к порогам')):
    P(f'\n## {title}\n')
    P('Доля окон, где решение варианта совпадает с решением варианта по умолчанию (тот же кандидат), и решение по всему файлу.\n')
    variants = sorted({r['variant'] for r in dec if r['strategy'] == strat}, key=lambda v: (v != 'default', v))
    P('| вариант | ' + ' | '.join(CASES) + ' |')
    P('|---|' + '---|' * len(CASES))
    for v in variants:
        cells = []
        for c in CASES:
            base = {r['window_start_s']: r['applied'] for r in dec if r['case'] == c and r['strategy'] == strat and r['variant'] == 'default' and r['scope'] == 'window'}
            mine = {r['window_start_s']: r['applied'] for r in dec if r['case'] == c and r['strategy'] == strat and r['variant'] == v and r['scope'] == 'window'}
            wh = [r for r in dec if r['case'] == c and r['strategy'] == strat and r['variant'] == v and r['scope'] == 'whole']
            same = sum(mine[k] == base.get(k) for k in mine) / max(1, len(mine))
            cells.append(f"{same:.2f}; {wh[0]['applied'] if wh else '-'}")
        P(f'| {v} | ' + ' | '.join(cells) + ' |')

# T7 agreement of the three strategies
P('\n## T7. Совпадение трёх стратегий по окнам (варианты по умолчанию)\n')
P('| материал | окон | все три одинаковы | из них все три — отказ | BASELINE = HYBRID | BASELINE = S-2 | S-2 = HYBRID |')
P('|---|---|---|---|---|---|---|')
for c in CASES:
    by = collections.defaultdict(dict)
    for r in default_rows(c, 'window'): by[r['window_start_s']][r['strategy']] = r
    n = len(by); a3 = r3 = bh = bs = sh = 0
    for t, d in by.items():
        A, S, H = d['BASELINE']['applied'], d['S2']['applied'], d['HYBRID']['applied']
        if A == S == H:
            a3 += 1
            if all(d[x]['verdict'] != 'Result' for x in STRAT): r3 += 1
        bh += A == H; bs += A == S; sh += S == H
    P(f'| {c} | {n} | {a3} | {r3} | {bh} | {bs} | {sh} |')

# T8 per note (whole-file decisions)
P('\n## T8. По нотам: действие решения по всему файлу (медианы по ударам ноты)\n')
P('| материал | стратегия | поправка | нота | ударов | НЧ, дБ | punch, дБ | click, дБ | атака, мс | центр, мс |')
P('|---|---|---|---|---|---|---|---|---|---|')
for c in CASES:
    for r in default_rows(c, 'whole'):
        cand = r['applied']
        hits = [m for m in met if m['case'] == c and m['candidate'] == cand and m['valid'] == '1']
        notes = collections.OrderedDict()
        for m in sorted(hits, key=lambda m: m['note']): notes.setdefault(m['note'], []).append(m)
        if cand.startswith('0.00 ms / rot 0 / norm'):
            P(f"| {c} | {r['strategy']} | без поправки | все | {len(hits)} | 0 | 0 | 0 | 0 | 0 |")
            continue
        for nn, v in notes.items():
            g = lambda k: med([f(x[k]) for x in v])
            P(f"| {c} | {r['strategy']} | {cand} | {nn} | {len(v)} | {fmt(g('lf_dB'))} | {fmt(g('punch_dB'))} | {fmt(g('click_dB'))} | {fmt(g('attack_ms'))} | {fmt(g('centroid_ms'))} |")

# T9 attack figure regimes (uncorrected)
P('\n## T9. Признак «атака 10–90 %» без поправки: распределение по ударам\n')
P('| материал | ударов | атака < 5 мс | 5–20 мс | > 20 мс | медиана, мс |')
P('|---|---|---|---|---|---|')
for c in CASES:
    v = [f(m['attack_abs_ms']) for m in met if m['case'] == c and m['candidate'].startswith('0.00 ms / rot 0 / norm') and m['valid'] == '1']
    if v:
        P(f"| {c} | {len(v)} | {sum(x < 5 for x in v)} | {sum(5 <= x <= 20 for x in v)} | {sum(x > 20 for x in v)} | {med(v):.1f} |")

# T10 renders
P('\n## T10. Рендеры для прослушивания (плагин, решения по всему файлу)\n')
P('| материал | стратегия | поправка | статус | DELAY, мс | инверсия | ROTATE, ° | частота, Гц | рендер плагина против модели стенда, дБ |')
P('|---|---|---|---|---|---|---|---|---|')
for r in ren:
    P(f"| {r['case']} | {r['strategy']} | {r['candidate']} | {r['verdict']} | {r['delay_param_ms']} | {r['inverted']} | {r['rotation_deg']} | {r['centre_hz']} | {r['plugin_vs_model_lf_err_dB']} |")

open(os.path.join(exp, 'summary_tables.md'), 'w', encoding='utf-8').write('# EXP-003: таблицы (сгенерировано s2_analyze.py)\n\n' + '\n'.join(out) + '\n')
print('written', os.path.join(exp, 'summary_tables.md'))
