"""EXP-003: SHA-256 of every WAV used (inputs, references) and of the plugin renders (kept local).

    python -I wav_sha256.py <input folder> <renders folder> <out csv>
"""
import hashlib, os, sys

inp, rr, out = sys.argv[1], sys.argv[2], sys.argv[3]
CASES = ['k3b_clean', 'k3b_inv', 'k3b_early5', 'k3b_late5', 's808_clean', 's808_bass_m11', 'moon_kick_bass', 'bruhti_kick_bass']
used = {'k3b_gen/bass0_trim.wav', 's808_src/bass 808 -0ms.wav'}          # references for the restoration error
for c in CASES:
    for line in open(os.path.join(inp, c, 'case.txt'), encoding='utf-8'):
        if '=' in line and not line.startswith('#'):
            used.add(os.path.normpath(os.path.join(c, line.split('=', 1)[1].strip())).replace(os.sep, '/'))
sha = lambda p: hashlib.sha256(open(p, 'rb').read()).hexdigest()
rows = [('input', u, sha(os.path.join(inp, u))) for u in sorted(used)]
for d, _, fs in os.walk(rr):
    for f in sorted(fs):
        if f.endswith('.wav'):
            rows.append(('render (plugin, kept local)', os.path.relpath(os.path.join(d, f), rr).replace(os.sep, '/'), sha(os.path.join(d, f))))
with open(out, 'w', encoding='utf-8', newline='\n') as o:
    o.write('kind,file,sha256\n')
    for r in rows: o.write('%s,"%s",%s\n' % r)
print(len(rows), 'files')
