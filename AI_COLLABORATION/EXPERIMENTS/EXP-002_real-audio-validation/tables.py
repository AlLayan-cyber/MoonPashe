"""Builds the tables of BENCH_REPORT.md from the CSV files of a results folder.

    python -I tables.py results_v2

Definitions (printed into the report):
  assertion  - one row of selftest_results.csv with a pass/fail decision (truth vs measurement with a tolerance,
               or an expected category);
  info row   - a row recorded for evidence only (no decision): tolerance 'nan' and quantity marked '(info'
               or truth '-';
  scenario   - one generated situation: rows that differ only by seed number or by hit index belong to the
               same scenario; several quantities of one scenario are several assertions;
  repeated measurement - an assertion of a scenario that already has the same quantity for another seed or hit.
"""
import csv, re, sys, collections, os

d = sys.argv[1]
rows = list(csv.DictReader(open(os.path.join(d, 'selftest_results.csv'), encoding='utf-8')))

def is_info(r):
    return r['tolerance'] == 'nan' and ('(info' in r['quantity'] or r['truth'] == '-' or 'info' in r['id'])

def scenario_key(r):
    s = re.sub(r' seed \d+', ' seed *', r['id'])
    s = re.sub(r'#\d+ \([^)]*\)', '#*', s)
    return (r['suite'], s)

names = {'D': 'delay estimator', 'P': 'per-band phase', 'F': 'frequency of -90 deg', 'L': 'levels / band edges / noise statistics',
         'I': 'summation index (M2, M9)', 'O': 'hit/onset detection', 'A': 'transient figures (M5)', 'T': 'local timing shift',
         'C': 'click detection (M8)', 'S': 'stereo figures (M7)', 'V': 'verdict rules 4.1-4.4, M10', 'H': 'harness and plugin path (known parameters)',
         'R': 'reference transforms vs FFT-free implementations', 'W': 'FOLLOW measurement (per-hit change, 4.3)'}

by = collections.OrderedDict()
for r in rows:
    by.setdefault(r['suite'], []).append(r)

print('### Checks by category\n')
print('| suite | what is checked | scenarios | assertions | of them repeated measurements (seeds/hits) | info rows | failed |')
print('|---|---|---|---|---|---|---|')
tot = collections.Counter()
for s, rs in by.items():
    dec = [r for r in rs if not is_info(r)]
    info = [r for r in rs if is_info(r)]
    scen = {scenario_key(r) for r in rs}
    seen = collections.Counter((scenario_key(r), r['quantity']) for r in dec)
    repeated = sum(c - 1 for c in seen.values())
    failed = sum(1 for r in dec if r['pass'] == 'FAIL')
    print(f"| {s} | {names.get(s, '')} | {len(scen)} | {len(dec)} | {repeated} | {len(info)} | {failed} |")
    tot.update(scen=len(scen), dec=len(dec), rep=repeated, info=len(info), failed=failed)
print(f"| **all** | | **{tot['scen']}** | **{tot['dec']}** | **{tot['rep']}** | **{tot['info']}** | **{tot['failed']}** |\n")

print('### Worst error per quantity (numeric assertions)\n')
print('| suite | quantity | unit | assertions | worst abs error | its tolerance | worst case |')
print('|---|---|---|---|---|---|---|')
g = collections.OrderedDict()
for r in rows:
    if is_info(r) or r['abs_error'] in ('nan', '') or r['unit'] == '-':
        continue
    g.setdefault((r['suite'], re.sub(r'\(truth = parameter value [^)]*\)', '(truth = parameter)', r['quantity']), r['unit']), []).append(r)
for (s, q, u), rs in g.items():
    w = max(rs, key=lambda r: float(r['abs_error']))
    print(f"| {s} | {q} | {u} | {len(rs)} | {float(w['abs_error']):.3g} | {float(w['tolerance']):.3g} | {w['id']} |")
print()

print('### Failed assertions\n')
for r in rows:
    if r['pass'] == 'FAIL':
        print(f"- **{r['suite']} / {r['id']} / {r['quantity']}**: expected `{r['truth']}`, measured `{r['measured']}`. {r['note']}")
print()

print('### Info rows (evidence, no decision)\n')
for r in rows:
    if is_info(r):
        print(f"- {r['suite']} / {r['id']} / {r['quantity']}: {r['measured']}. {r['note']}")
print()

mdir = os.path.join(d, 'mutants')
if os.path.isdir(mdir):
    summ, det = [], []
    for f in sorted(os.listdir(mdir)):
        if f.startswith('mutants_detail'):
            det += list(csv.DictReader(open(os.path.join(mdir, f), encoding='utf-8')))
        elif f.startswith('mutants') and f.endswith('.csv'):
            summ += [r for r in csv.DictReader(open(os.path.join(mdir, f), encoding='utf-8')) if r['mutant'] != 'baseline']
    print('### Mutants\n')
    print(f"created {len(summ)}, detected {sum(1 for r in summ if r['killed']=='yes')}, not detected {sum(1 for r in summ if r['killed']!='yes')}\n")
    print('| mutant | detecting assertions | suites that detected it | examples |')
    print('|---|---|---|---|')
    for r in summ:
        ds = [x for x in det if x['mutant'] == r['mutant']]
        suites = collections.Counter(x['suite'] for x in ds)
        ex = '; '.join(f"{x['suite']}: {x['check']} / {x['quantity']}" for x in ds[:3])
        print(f"| {r['mutant']} | {len(ds)} | {', '.join(f'{k} {v}' for k, v in suites.items())} | {ex} |")
    print()
