"""Reveals a blind A/B set after the listener filled ANSWERS.md.

    python -I abreveal.py <A/B folder>

Writes RESULT.md next to ANSWERS.md (answers + mapping + loudness gains). Refuses if no preference was entered.
"""
import json, os, sys
try:
    sys.stdout.reconfigure(errors='replace')
except Exception:
    pass

d = sys.argv[1]
ans = open(os.path.join(d, 'ANSWERS.md'), encoding='utf-8').read()
key = json.load(open(os.path.join(d, 'key.json'), encoding='utf-8'))
fields = {}
for line in ans.splitlines():
    if ':' in line and not line.startswith('#') and not line.startswith('**') and not line.startswith('Файлы') and not line.startswith('Заполните'):
        k, v = line.split(':', 1)
        fields[k.strip()] = v.strip()
pref = fields.get('Предпочтение (A / B / нет разницы)', '')
if not pref:
    sys.exit('ANSWERS.md: no preference entered yet - fill it in first')
def who(x):
    s = key[x]['source']
    return os.path.basename(os.path.dirname(s)) + '/' + os.path.basename(s)
p = pref.strip().upper()
chosen = 'A' if p.startswith('A') else 'B' if p.startswith('B') else None
lines = ['# Результат слепого A/B: %s' % key['label'], '',
         '| | файл | громкость до выравнивания, LUFS | применённое усиление, дБ |', '|---|---|---|---|',
         '| A | `%s` | %.2f | %.2f |' % (who('A'), key['A']['loudness_LUFS_before'], key['A']['gain_dB']),
         '| B | `%s` | %.2f | %.2f |' % (who('B'), key['B']['loudness_LUFS_before'], key['B']['gain_dB']), '',
         '**Ответ слушателя:** предпочтение — %s%s' % (pref, (' → `%s`' % who(chosen)) if chosen else ''), '']
for k, v in fields.items():
    if not k.startswith('Предпочтение'):
        lines.append('- %s: %s' % (k, v))
lines += ['', 'Это субъективная оценка одного слушателя (одно сравнение). Это не измерение и не статистика.']
open(os.path.join(d, 'RESULT.md'), 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
print('\n'.join(lines))
