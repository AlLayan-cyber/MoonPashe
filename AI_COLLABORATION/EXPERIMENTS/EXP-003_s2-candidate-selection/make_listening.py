"""EXP-003: blind A/B series for BASELINE / S-2 / HYBRID (whole-file decisions rendered through the plugin).

    python -I make_listening.py <renders folder> <renders.csv> <listening root> <date tag> [trials]

For every material and every pair of strategies whose corrections DIFFER, writes a series folder with `trials`
(default 10) loudness-matched blind A/B sets made by the Windows kit's abset.py (random order per set, secure random,
louder file attenuated, never boosted). For the 808 pairs the same series is also made from the mono fold.
Pairs with identical corrections are listed as "not tested: identical" (nothing to compare).
Writes <listening root>/<date tag>_S2_INDEX.md. Keys (key.json) stay local and are not opened before answers.
"""
import csv, os, subprocess, sys, collections
try:
    sys.stdout.reconfigure(errors='replace')
except Exception:
    pass

renders, rcsv, root, tag = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
trials = int(sys.argv[5]) if len(sys.argv) > 5 else 10
abset = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'REAL_AUDIO_VALIDATION', 'kit', 'tools', 'abset.py')
rows = list(csv.DictReader(open(rcsv, encoding='utf-8')))
by = collections.defaultdict(dict)
for r in rows: by[r['case']][r['strategy']] = r
PRIORITY = ['k3b_clean', 'moon_kick_bass', 'k3b_inv', 'k3b_late5', 's808_bass_m11', 's808_clean', 'k3b_early5', 'bruhti_kick_bass']
PAIRS = [('BASELINE', 'S2'), ('BASELINE', 'HYBRID'), ('S2', 'HYBRID')]
index = ['# EXP-003: слепые серии A/B (BASELINE / S-2 / HYBRID)\n',
         'Каждая серия: %d наборов `01`…`%02d`, в каждом свой случайный порядок A/B, громкость выровнена (BS.1770). Названия вариантов скрыты.' % (trials, trials),
         'Вопрос в каждом наборе: **какой звучит лучше, A или B** (можно «одинаково»). Ответ: переименовать папку набора, например `01 лучше A`.\n',
         '| приоритет | серия | материал | что сравнивается (скрыто от слушателя до раскрытия) | вариант |', '|---|---|---|---|---|']
skipped = []
n = 0
for case in PRIORITY:
    if case not in by: continue
    d = by[case]
    made = {}
    for a, b in PAIRS:
        if d[a]['candidate'] == d[b]['candidate']:
            skipped.append(f"{case}: {a} = {b} ({d[a]['candidate']})")
            continue
        pair = frozenset((d[a]['candidate'], d[b]['candidate']))
        if pair in made:
            skipped.append(f"{case}: {a} vs {b} is the same comparison as {made[pair]} (identical corrections)")
            continue
        made[pair] = f'{a} vs {b}'
        for kind in (['stereo', 'mono'] if case.startswith('s808') else ['stereo']):
            suffix = '' if kind == 'stereo' else '_mono'
            n += 1
            name = f"{tag}_S2_{n:02d}_{case}{suffix}"
            sdir = os.path.join(root, name)
            os.makedirs(sdir, exist_ok=False)
            fa = os.path.join(renders, case, f'mix_{a}{suffix}.wav'); fb = os.path.join(renders, case, f'mix_{b}{suffix}.wav')
            for t in range(1, trials + 1):
                subprocess.run([sys.executable, '-I', abset, fa, fb, os.path.join(sdir, f'{t:02d}'), f'{name} set {t:02d}'], check=True, stdout=subprocess.DEVNULL)
            with open(os.path.join(sdir, 'README.md'), 'w', encoding='utf-8') as f:
                f.write(f'# Серия {n:02d}: {case} ({kind})\n\n'
                        f'Зарегистрировано до прослушивания ({tag}): {trials} слепых наборов; в каждом свой случайный порядок A/B; громкость выровнена.\n'
                        f'Вопрос: какой звучит лучше, A или B (можно «одинаково»). Тест: односторонний точный биномиальный не применяется заранее ни к одной стороне;\n'
                        f'проверяется двусторонняя гипотеза «предпочтение есть» (H0: p = 0.5), «одинаково» исключается. При 10 ответах: 9–10 из 10 в одну сторону — p ≤ 0.021 (двусторонний);\n'
                        f'8 из 10 — p = 0.11, указание, не вывод. 10 попыток не являются универсальным доказательством.\n\n'
                        f'Ключи (`key.json`) не открываются до получения всех ответов серии.\n')
            index.append(f"| {n} | `{name}` | {case} | {a} ({d[a]['candidate']}) против {b} ({d[b]['candidate']}) | {kind} |")
index += ['', '## Не тестируется (поправки совпадают — сравнивать нечего)', ''] + [f'- {s}' for s in skipped]
open(os.path.join(root, f'{tag}_S2_INDEX.md'), 'w', encoding='utf-8').write('\n'.join(index) + '\n')
print('series:', n, '; identical pairs skipped:', len(skipped))
