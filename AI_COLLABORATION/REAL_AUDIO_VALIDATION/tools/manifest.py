"""Rebuilds input/manifest.csv (UTF-8) for every WAV under input/: path, SHA-256, format, channels, rate, bits, frames, seconds.

    python -I tools/manifest.py            (run from REAL_AUDIO_VALIDATION)

Writes the file directly (no console pipe), so non-Latin file names are stored correctly.
"""
import hashlib, os, struct, sys
try:
    sys.stdout.reconfigure(errors='replace')
except Exception:
    pass

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'input')
rows = []
for d, _, files in os.walk(root):
    for f in sorted(files):
        if not f.lower().endswith('.wav'):
            continue
        p = os.path.join(d, f)
        b = open(p, 'rb').read()
        h = hashlib.sha256(b).hexdigest()
        i, fmt, data = 12, None, 0
        while i + 8 <= len(b):
            cid = b[i:i+4]; sz = struct.unpack('<I', b[i+4:i+8])[0]
            if cid == b'fmt ': fmt = struct.unpack('<HHIIHH', b[i+8:i+24])
            if cid == b'data': data = sz
            i += 8 + sz + (sz & 1)
        tag, ch, sr, _, ba, bits = fmt
        frames = data // ba
        rows.append((os.path.relpath(p, root).replace('\\', '/'), h, tag, ch, sr, bits, frames, '%.3f' % (frames / sr)))
rows.sort()
with open(os.path.join(root, 'manifest.csv'), 'w', encoding='utf-8', newline='\n') as out:
    out.write('file,sha256,format,channels,rate,bits,frames,seconds\n')
    for r in rows:
        out.write('"%s",%s,%d,%d,%d,%d,%d,%s\n' % r)
print('manifest: %d files' % len(rows))
