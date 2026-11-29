"""Plain-language summary of one run folder (stage TA, FOLLOW or a DAW measurement).

    python -I summarize.py <run folder>

Reads profile_*.csv (and *_by_note.md if present) and writes SUMMARY.md. Objective measurements only:
nothing here describes how the audio sounds - the listening part belongs to the owner.
"""
import csv, glob, os, sys
try:
    sys.stdout.reconfigure(errors='replace')
except Exception:
    pass

d = sys.argv[1]
profiles = sorted(glob.glob(os.path.join(d, 'profile_*.csv')))
if not profiles:
    sys.exit('no profile_*.csv in %s' % d)

def f(r, k, unit='', nd=2):
    v = r.get(k, '')
    if v in ('', 'nan'):
        return '—'
    try:
        return ('%+.' + str(nd) + 'f%s') % (float(v), unit)
    except ValueError:
        return v

out = ['# Сводка прогона', '', 'Папка: `%s`' % d, '',
       'Только объективные измерения (протокол v1.3.2). Как это звучит — решает слушатель (A/B, форма `LISTENING_FORM.md`).',
       'Знаки: для суммирования «+» значит, что бочка и бас стали лучше складываться; для пика «+» значит, что пик ниже; для атаки «+» значит, что она медленнее.', '']
for p in profiles:
    rows = list(csv.DictReader(open(p, encoding='utf-8')))
    out += ['## %s' % os.path.basename(p), '']
    out += ['| конфигурация | статус плагина | применено | суммирование в ударах, дБ | ударов лучше / хуже | пик суммы (падение), дБ | атака, мс | атака выше 200 Гц, мс (справ.) | тембр баса max, дБ | спектр выше 250 Гц max, дБ | новые щелчки | вердикт v1 (справ.) |',
            '|---|---|---|---|---|---|---|---|---|---|---|---|']
    for r in rows:
        better = r.get('SUM_share_hits_better', ''); worse = r.get('SUM_share_hits_worse', '')
        bw = '—' if better in ('', 'nan') else '%d %% / %d %%' % (round(100 * float(better)), round(100 * float(worse)))
        out.append('| %s | %s | %s | %s | %s | %s | %s | %s | %s | %s | %s | %s |' % (
            r['config'], r['plugin_status'], r.get('applied', '') or '—', f(r, 'SUM_gain_hit_dB'), bw, f(r, 'TR_peak_drop_dB'),
            f(r, 'TR_attack_slower_ms'), f(r, 'TR_attack_slower_above200Hz_ms'), f(r, 'SP_max_M4_dB'), f(r, 'SP_max_M6_dB', nd=2).replace('+', ''),
            r.get('SP_new_clicks', '—'), r.get('v1_verdict', '—')))
    out.append('')
    for r in rows:
        if r.get('notes'):
            out.append('- **%s:** %s' % (r['config'], r['notes']))
    out.append('')
    # plain-language hints, strictly from the numbers
    hints = []
    for r in rows:
        c = r['config']
        if c.startswith('T1') and r.get('applied') == 'no':
            hints.append('%s: плагин коррекцию не применил (статус %s), выход равен входу.' % (c, r['plugin_status']))
        try:
            g = float(r['SUM_gain_hit_dB'])
        except (ValueError, KeyError):
            continue
        if c.startswith(('T1', 'T2', 'external')) and abs(g) >= 1.0:
            hints.append('%s: суммирование в окнах ударов изменилось на %+.2f дБ (порог «улучшения» +1.0 дБ).' % (c, g))
        if r.get('SP_new_clicks', '0') not in ('0', ''):
            hints.append('%s: стенд отметил новые щелчки (%s). Проверьте уровень через `clickdiag`: если около −100 dBFS, это случай Р-12 протокола.' % (c, r['SP_new_clicks']))
        if 'NOT stable' in r.get('notes', ''):
            hints.append('%s: три окна анализа дали разные решения (анализ неустойчив).' % c)
        if '4.3 FAIL' in r.get('notes', ''):
            hints.append('%s: правило FOLLOW 4.3 нарушено (см. notes); проверьте, какая доля ущерба унаследована от T1 (отчёт по `T2_follow_per_hit.csv`).' % c)
        if 'WARNING' in r.get('notes', ''):
            hints.append('%s: %s' % (c, r['notes'][r['notes'].index('WARNING'):]))
    if hints:
        out += ['**На что обратить внимание (из чисел):**', ''] + ['- ' + h for h in dict.fromkeys(hints)] + ['']
for md in sorted(glob.glob(os.path.join(d, '*_by_note.md'))):
    out += ['## По нотам баса: %s' % os.path.basename(md), '', open(md, encoding='utf-8').read(), '']
open(os.path.join(d, 'SUMMARY.md'), 'w', encoding='utf-8').write('\n'.join(out) + '\n')
print('summary: %s' % os.path.join(d, 'SUMMARY.md'))
