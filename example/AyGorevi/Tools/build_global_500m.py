"""Bütün Dünya 500 m: gündüz (Assets/Earth/Paftalar) ve gece (Assets/Earth/Paftalar_gece) piramitlerinin z4–z6 düzeyleri.

Kaynaklar (NASA Earth Observatory, ABD kamu malı; her biri 8 parça, 21600 × 21600 piksel, 240 piksel/derece ≈ 464 m):
  - Gündüz: Blue Marble Next Generation, Nisan 2004, bulutsuz: world.topo.200404.3x21600x21600.{A1..D2}.jpg
    https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/base-topography/
  - Gece: Black Marble 2016: BlackMarble_2016_{A1..D2}.jpg
    https://science.nasa.gov/earth/earth-observatory/earth-at-night/maps/
Parça düzeni: A–D 180° B'den doğuya 90°'lik sütunlar, 1 kuzey, 2 güney yarıküre.

z6 paftası 2,8125° = 675 kaynak pikseli: yeniden örneklenmeden yazılır (pafta boyu serbesttir; ImageryPyramid her paftanın kendi
boyunu kullanır). z4 ve z5 512 piksele indirilir. Kaba düzeyden (z3) gözle ayrılmayan pafta (açık deniz, düz buz) ve ışıksız gece
paftası yazılmaz: motor orada bir kaba düzeye iner. Saha çevresinin z8–z12 paftalarına (build_imagery_pyramid.py) dokunulmaz.
Gece değerleri "yalnız ışık"tır (build_night_pyramid.py lights ile aynı hesap) ve z3 paftalarının ortalama parlaklığına ölçeklenir.

Kullanım (önce build_imagery_pyramid.py ve build_night_pyramid.py z0–z3'ü üretmiş olmalıdır):
    python -I Tools/build_global_500m.py --source <indirilenler: day_A1.jpg …, night_A1.jpg …> --assets Assets/Earth
"""
import argparse
import os
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_night_pyramid import LUMA, NIGHT_BASE, linear_to_srgb, resize_linear, srgb_to_linear  # noqa: E402

Image.MAX_IMAGE_PIXELS = None
PARTS = [c + r for c in "ABCD" for r in "12"]
SIDE = 21600
SIZE = {4: 512, 5: 512, 6: 675}


LINEAR = srgb_to_linear(np.arange(256, dtype=np.float32) / 255.0)
KEEP = np.maximum(LINEAR - float(srgb_to_linear(np.float32(NIGHT_BASE))), 0.0) / np.maximum(LINEAR, 1e-6)


def lights(rgb8):
    """build_night_pyramid.py lights ile aynı hesap, 256 değerlik tablolarla."""
    a = np.asarray(rgb8)
    return LINEAR[a] * KEEP[a[..., 0]][..., None]


def tiles(part, z):
    """(x, y, kaynak kutusu): parçanın içindeki paftalar (z ≥ 1'de parça sınırına oturur)."""
    n = (1 << z) // 2
    step = SIDE // n
    x0, y0 = "ABCD".index(part[0]) * n, (int(part[1]) - 1) * n
    for j in range(n):
        for i in range(n):
            yield x0 + i, y0 + j, (i * step, j * step, (i + 1) * step, (j + 1) * step)


def detail(img, z):
    """Paftanın z3 çözünürlüğüne indirilip büyütülmüş hâlinden farkı (8 bit, %99,9'luk dilim)."""
    small = max(4, 512 >> (z - 3))
    coarse = img.resize((small, small), Image.BOX).resize(img.size, Image.BICUBIC)
    return float(np.percentile(np.abs(np.asarray(img, np.int16) - np.asarray(coarse, np.int16)).max(axis=2), 99.9))


def write(img, out, z, x, y, quality):
    d = os.path.join(out, str(z))
    os.makedirs(d, exist_ok=True)
    path = os.path.join(d, f"{x}_{y}.jpg")
    img.save(path, quality=quality, optimize=True)
    return os.path.getsize(path)


def day(source, out, part):
    src = Image.open(os.path.join(source, f"day_{part}.jpg")).convert("RGB")
    made, size, total = 0, 0, 0
    for z in (4, 5, 6):
        for x, y, box in tiles(part, z):
            total += 1
            img = src.crop(box)
            if img.width != SIZE[z]:
                img = img.resize((SIZE[z], SIZE[z]), Image.LANCZOS)
            if detail(img, z) < 6.0:
                continue
            size += write(img, out, z, x, y, 88)
            made += 1
    return f"gündüz {part}: {made}/{total} pafta, {size / 1e6:.1f} MB"


def night_mean(source, part):
    """Ortalama "yalnız ışık" parlaklığı; her 4. satır ve sütun (parça başına 29 milyon örnek)."""
    a = np.asarray(Image.open(os.path.join(source, f"night_{part}.jpg")).convert("RGB"))[::4, ::4]
    return float((lights(a) @ LUMA).mean())


def night(source, out, part, scale):
    src = Image.open(os.path.join(source, f"night_{part}.jpg")).convert("RGB")
    made, size, total = 0, 0, 0
    for z in (4, 5, 6):
        for x, y, box in tiles(part, z):
            total += 1
            img = src.crop(box)
            if img.getextrema()[0][1] <= NIGHT_BASE * 255.0:   # taban katmanının üstünde ışık yok
                continue
            lin = lights(img) * scale
            if lin.shape[0] != SIZE[z]:
                lin = resize_linear(lin, (SIZE[z], SIZE[z]))
            srgb = np.rint(linear_to_srgb(np.clip(lin, 0.0, 1.0)) * 255.0).astype(np.uint8)
            if np.count_nonzero(srgb.max(axis=2) > 24) < 4:
                continue
            size += write(Image.fromarray(srgb, "RGB"), out, z, x, y, 88)
            made += 1
    return f"gece {part}: {made}/{total} pafta, {size / 1e6:.1f} MB"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--source", required=True)
    ap.add_argument("--assets", required=True)
    ap.add_argument("--jobs", type=int, default=2, help="parça başına ~2 GB bellek")
    ap.add_argument("--only", choices=("day", "night"))
    ap.add_argument("--parts", nargs="+", default=PARTS, choices=PARTS, help="yarım kalan üretimi sürdürmek için")
    args = ap.parse_args()
    day_out, night_out = os.path.join(args.assets, "Paftalar"), os.path.join(args.assets, "Paftalar_gece")
    with ProcessPoolExecutor(args.jobs) as pool:
        if args.only != "night":
            for line in pool.map(day, [args.source] * 8, [day_out] * 8, args.parts):
                print(line, flush=True)
        if args.only == "day":
            return
        fine = float(np.mean(list(pool.map(night_mean, [args.source] * 8, PARTS))))
        coarse = float(np.mean([(srgb_to_linear(np.asarray(Image.open(os.path.join(night_out, "3", f"{x}_{y}.jpg")).convert("RGB"),
                                                           np.float32) / 255.0) @ LUMA).mean() for x in range(16) for y in range(8)]))
        scale = coarse / fine
        print(f"gece ölçeği {scale:.4f}", flush=True)
        for line in pool.map(night, [args.source] * 8, [night_out] * 8, args.parts, [scale] * 8):
            print(line, flush=True)


if __name__ == "__main__":
    main()
