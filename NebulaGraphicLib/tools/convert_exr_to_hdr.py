"""OpenEXR (yarım duyarlık, ZIP/ZIPS ya da sıkıştırmasız, tarama satırlı) → Radiance HDR (RGBE, Ward 1991).

Motor EXR çözmez; stb_image Radiance .hdr'yi doğrusal float olarak okur. Bu araç NASA SVS "Deep Star Maps 2020"
(svs.gsfc.nasa.gov/4851) gibi doğrusal HDR gök haritalarını çevirmek içindir. Yalnız numpy ve zlib gerekir.

Kullanım: python -I tools/convert_exr_to_hdr.py girdi.exr çıktı.hdr [--width 4096]
  --width: isteğe bağlı küçültme (kutu süzgeci, tam bölen olmalı; enerji korunur).
EXR biçimi: OpenEXR File Layout (openexr.com/en/latest/OpenEXRFileLayout.html); ZIP: 16 (ZIPS: 1) satırlık blok,
zlib, ardından öngörücü (fark) ve bayt ayrıştırmanın tersi.
"""
import struct
import sys
import zlib

import numpy as np


def read_header(d):
    if d[:4] != b'\x76\x2f\x31\x01':
        raise ValueError('EXR değil')
    if d[5] & 0x02:
        raise ValueError('döşemeli (tiled) EXR desteklenmiyor')
    i = 8
    attrs = {}
    while d[i] != 0:
        n = d.index(b'\0', i); name = d[i:n].decode(); i = n + 1
        n = d.index(b'\0', i); typ = d[i:n].decode(); i = n + 1
        size = struct.unpack('<i', d[i:i + 4])[0]; i += 4
        attrs[name] = (typ, d[i:i + size]); i += size
    i += 1
    ch = []
    val = attrs['channels'][1]
    j = 0
    while val[j] != 0:
        n = val.index(b'\0', j)
        ch.append((val[j:n].decode(), struct.unpack('<i', val[n + 1:n + 5])[0]))
        j = n + 17
    comp = attrs['compression'][1][0]
    x0, y0, x1, y1 = struct.unpack('<4i', attrs['dataWindow'][1])
    return ch, comp, x1 - x0 + 1, y1 - y0 + 1, y0, i


def undo_zip(raw):
    t = np.frombuffer(zlib.decompress(raw), dtype=np.uint8).astype(np.int32)
    t = np.cumsum(np.concatenate(([t[0]], t[1:] - 128))) & 0xFF   # öngörücü: t[i] = t[i−1] + d[i] − 128
    t = t.astype(np.uint8)
    half = (len(t) + 1) // 2
    out = np.empty_like(t)
    out[0::2] = t[:half]
    out[1::2] = t[half:]
    return out.tobytes()


def decode(path):
    d = open(path, 'rb').read()
    ch, comp, w, h, y0, off = read_header(d)
    if any(pt != 1 for _, pt in ch):
        raise ValueError('yalnız HALF kanallar desteklenir')
    lines = {0: 1, 2: 1, 3: 16}.get(comp)
    if lines is None:
        raise ValueError('sıkıştırma desteklenmiyor: %d' % comp)
    nblocks = (h + lines - 1) // lines
    offsets = struct.unpack('<%dQ' % nblocks, d[off:off + 8 * nblocks])
    names = [n for n, _ in ch]
    img = np.zeros((h, w, len(ch)), dtype=np.float32)
    for o in offsets:
        y, size = struct.unpack('<ii', d[o:o + 8])
        raw = d[o + 8:o + 8 + size]
        n = min(lines, y0 + h - y)
        expect = n * w * len(ch) * 2
        data = raw if (comp == 0 or size == expect) else undo_zip(raw)
        a = np.frombuffer(data, dtype='<f2').reshape(n, len(ch), w)
        img[y - y0:y - y0 + n] = a.transpose(0, 2, 1).astype(np.float32)
    return img, names


def write_hdr(path, rgb):
    h, w, _ = rgb.shape
    m = rgb.max(axis=2)
    e = np.zeros_like(m, dtype=np.int32)
    mant, ex = np.frexp(m)
    valid = m > 1e-32
    scale = np.where(valid, mant * 256.0 / np.where(valid, m, 1.0), 0.0)
    rgbe = np.zeros((h, w, 4), dtype=np.uint8)
    rgbe[..., :3] = np.clip(rgb * scale[..., None], 0, 255).astype(np.uint8)
    rgbe[..., 3] = np.where(valid, ex + 128, 0).astype(np.uint8)
    with open(path, 'wb') as f:
        f.write(b'#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y %d +X %d\n' % (h, w))
        f.write(rgbe.tobytes())   # sıkıştırmasız (düz) RGBE; stb_image okur


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    args = sys.argv[1:]
    width = None
    if '--width' in args:
        k = args.index('--width'); width = int(args[k + 1]); del args[k:k + 2]
    src, dst = args
    img, names = decode(src)
    rgb = np.stack([img[..., names.index(c)] for c in 'RGB'], axis=2)
    rgb = np.nan_to_num(np.maximum(rgb, 0.0))
    if width and width != rgb.shape[1]:
        f = rgb.shape[1] // width
        assert rgb.shape[1] % width == 0 and rgb.shape[0] % f == 0, 'genişlik tam bölen olmalı'
        rgb = rgb.reshape(rgb.shape[0] // f, f, width, f, 3).mean(axis=(1, 3))
    write_hdr(dst, rgb)
    print('%s → %s: %d×%d, en büyük %.4g, ortalama %.4g' % (src, dst, rgb.shape[1], rgb.shape[0], rgb.max(), rgb.mean()))


if __name__ == '__main__':
    main()
