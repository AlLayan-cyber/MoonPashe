"""Blind A/B listening set, loudness-matched (BS.1770 integrated loudness).

    python -I abset.py <file 1> <file 2> <output folder> <label>

- measures integrated loudness of both files, attenuates the louder one to the quieter one (never boosts,
  so nothing can clip that did not clip before);
- assigns the two files to A and B at random (secure random), writes A.wav and B.wav (float32);
- writes ANSWERS.md for the listener and key.json (the mapping) - do not open key.json before answering;
- refuses an existing output folder (results are never overwritten).
"""
import json, os, secrets, sys, hashlib, datetime
try:
    sys.stdout.reconfigure(errors='replace')
except Exception:
    pass
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import wavio, loudness

f1, f2, out, label = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
if os.path.exists(out):
    sys.exit('output folder exists, choose another: %s' % out)
os.makedirs(out)
items = []
for f in (f1, f2):
    sr, ch = wavio.read(f)
    if len(ch) == 1:
        ch = [ch[0], ch[0]]
    items.append({'source': os.path.abspath(f), 'sha256': hashlib.sha256(open(f, 'rb').read()).hexdigest(),
                  'sr': sr, 'chans': ch, 'lufs': loudness.integrated(sr, ch)})
if items[0]['sr'] != items[1]['sr']:
    sys.exit('sample rates differ')
target = min(items[0]['lufs'], items[1]['lufs'])
for it in items:
    g_db = target - it['lufs'] if it['lufs'] > target else 0.0
    g = 10 ** (g_db / 20.0)
    it['gain_db'] = g_db
    it['chans'] = [[v * g for v in c] for c in it['chans']]
order = [0, 1]
if secrets.randbelow(2):
    order = [1, 0]
key = {'label': label, 'created': datetime.datetime.now().isoformat(timespec='seconds'), 'method': 'BS.1770-4 integrated loudness; louder file attenuated to the quieter',
       'A': {}, 'B': {}}
for name, idx in zip(('A', 'B'), order):
    it = items[idx]
    wavio.write_float(os.path.join(out, name + '.wav'), it['sr'], it['chans'])
    key[name] = {'source': it['source'], 'source_sha256': it['sha256'], 'loudness_LUFS_before': round(it['lufs'], 2), 'gain_dB': round(it['gain_db'], 2)}
json.dump(key, open(os.path.join(out, 'key.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
with open(os.path.join(out, 'ANSWERS.md'), 'w', encoding='utf-8') as f:
    f.write('''# Слепое A/B: %s

Файлы `A.wav` и `B.wav` выровнены по громкости (BS.1770). Какой из них исходник, а какой обработка, неизвестно до раскрытия.
**Не открывайте `key.json`, пока не заполните ответы.**

Заполните строки после двоеточия и сохраните файл. Затем в меню комплекта выберите «Раскрыть результат A/B».

Предпочтение (A / B / нет разницы):
Уверенность (1 — угадываю, 5 — уверен):
Чем отличаются (низ, удар, бас между ударами, артефакты):
Где слышно сильнее всего (время, с):
Мониторинг (наушники / мониторы / моно):
Комментарий:
''' % label)
print('A/B set: %s' % out)
print('loudness (LUFS): %s = %.2f, %s = %.2f; gain applied: %.2f / %.2f dB' % (
    os.path.basename(f1), items[0]['lufs'], os.path.basename(f2), items[1]['lufs'], items[0]['gain_db'], items[1]['gain_db']))
