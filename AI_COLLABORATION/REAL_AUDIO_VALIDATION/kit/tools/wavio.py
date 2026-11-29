"""Minimal WAV reader/writer (PCM 16/24/32, float 32/64, WAVE_FORMAT_EXTENSIBLE) - kit helper, no dependencies."""
import struct

def read(path):
    """returns (sample_rate, channels: list of lists of float)"""
    b = open(path, 'rb').read()
    if b[:4] != b'RIFF' or b[8:12] != b'WAVE':
        raise ValueError('not a WAV file: %s' % path)
    i, fmt, data = 12, None, None
    while i + 8 <= len(b):
        cid = b[i:i+4]; sz = struct.unpack('<I', b[i+4:i+8])[0]
        if cid == b'fmt ': fmt = b[i+8:i+8+sz]
        if cid == b'data': data = b[i+8:i+8+sz]
        i += 8 + sz + (sz & 1)
    tag, ch, sr, _, ba, bits = struct.unpack('<HHIIHH', fmt[:16])
    if tag == 0xFFFE:                     # extensible: sub-format GUID starts with the real tag
        tag = struct.unpack('<H', fmt[24:26])[0]
    n = len(data) // ba
    out = [[0.0] * n for _ in range(ch)]
    if tag == 3 and bits == 32:
        v = struct.unpack('<%df' % (n * ch), data[:n * ba])
    elif tag == 3 and bits == 64:
        v = struct.unpack('<%dd' % (n * ch), data[:n * ba])
    elif tag == 1 and bits == 16:
        v = [x / 32768.0 for x in struct.unpack('<%dh' % (n * ch), data[:n * ba])]
    elif tag == 1 and bits == 32:
        v = [x / 2147483648.0 for x in struct.unpack('<%di' % (n * ch), data[:n * ba])]
    elif tag == 1 and bits == 24:
        v = [int.from_bytes(data[k*3:k*3+3], 'little', signed=True) / 8388608.0 for k in range(n * ch)]
    else:
        raise ValueError('unsupported WAV format tag %d / %d bit: %s' % (tag, bits, path))
    for c in range(ch):
        out[c] = list(v[c::ch])
    return sr, out

def write_float(path, sr, chans):
    n = len(chans[0]); ch = len(chans)
    inter = [0.0] * (n * ch)
    for c in range(ch):
        inter[c::ch] = chans[c]
    data = struct.pack('<%df' % (n * ch), *inter)
    hdr = b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 3, ch, sr, sr * 4 * ch, 4 * ch, 32) + b'data' + struct.pack('<I', len(data))
    with open(path, 'wb') as f:
        f.write(hdr + data)
