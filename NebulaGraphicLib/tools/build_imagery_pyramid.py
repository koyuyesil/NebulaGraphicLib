"""Kademeli Dünya görüntüsü (pafta piramidi) üretir: Assets/Earth/Paftalar (motor: Engine/Assets/ImageryPyramid.h).

Düzen: z düzeyinde pafta açısı 180°/2^z, x ∈ [0, 2^(z+1)) 180° B'den doğuya, y ∈ [0, 2^z) 90° K'den güneye; 512 × 512
piksel; enlem JEODEZİK (WGS 84). Dosya <z>/<x>_<y>.jpg (tam opak) ya da .png (saydamlık = veri yok).

Kaynaklar (ikisi de ABD kamu malı):
  - Taban, z0–z3 bütün Dünya (8192 × 4096'ya denk) ve z4–z5 saha çevresi: NASA Earth Observatory, Blue Marble: Next
    Generation, world.topo.200404.3x21600x10800.jpg (Nisan 2004, bulutsuz, batimetrisiz; Reto Stöckli; atıf:
    "NASA Earth Observatory"). https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/
  - Ayrıntı, z7–z12 saha çevresi (6 × 6 pafta/düzey; z12 ≈ 9,5 m/piksel): USGS The National Map, "USGS Imagery Only"
    (USDA NAIP ve USGS ortofotoları). https://basemap.nationalmap.gov/arcgis/rest/services/USGSImageryOnly/MapServer
    Ortofotoların denizde verisi yoktur ve veri sınırı paftalar boyunca basamaklıdır. Geçişin o sınırı değil kıyıyı
    izlemesi için her düzeyde: açık deniz renkle ayrılır (mavi baskın: B > R + 12 ve B ≥ G − 4), kara + lagünler ~1,5 km
    genişletilip yumuşatılır, sonuç veri maskesiyle çarpılır. Saydam yerde motor bir kaba düzeye iner.

Kullanım:
    python -I tools/build_imagery_pyramid.py --bmng world.topo.200404.3x21600x10800.jpg --out Assets/Earth/Paftalar \
        --site 28.6272 -80.6208 --cache <indirme önbelleği>
"""
import argparse
import math
import os
import urllib.request

import numpy as np
from PIL import Image, ImageFilter

Image.MAX_IMAGE_PIXELS = None
W = 512
USGS = ("https://basemap.nationalmap.gov/arcgis/rest/services/USGSImageryOnly/MapServer/export?"
        "bbox={w},{s},{e},{n}&bboxSR=4326&imageSR=4326&size={W},{W}&format=png32&transparent=true&f=image")


def span(z):
    return 180.0 / (1 << z)


def tile_bounds(z, x, y):
    s = span(z)
    w = -180.0 + x * s
    n = 90.0 - y * s
    return w, n - s, w + s, n


def around(z, lat, lon, count):
    s = span(z)
    fx, fy = (lon + 180.0) / s, (90.0 - lat) / s
    x0, y0 = int(math.floor(fx - count / 2 + 0.5)), int(math.floor(fy - count / 2 + 0.5))
    nx, ny = 2 << z, 1 << z
    return [(x % nx, y) for y in range(y0, y0 + count) for x in range(x0, x0 + count) if 0 <= y < ny]


def save(img, out, z, x, y):
    d = os.path.join(out, str(z))
    os.makedirs(d, exist_ok=True)
    a = np.asarray(img)[..., 3] if img.mode == "RGBA" else None
    if a is not None and a.max() == 0:
        return
    if a is None or a.min() == 255:
        img.convert("RGB").save(os.path.join(d, f"{x}_{y}.jpg"), quality=90)
    else:
        img.save(os.path.join(d, f"{x}_{y}.png"), optimize=True)


def bmng_tiles(src, out, tiles):
    ppd = src.width / 360.0
    for z, x, y in tiles:
        w, s, e, n = tile_bounds(z, x, y)
        box = (round((w + 180.0) * ppd), round((90.0 - n) * ppd), round((e + 180.0) * ppd), round((90.0 - s) * ppd))
        save(src.crop(box).resize((W, W), Image.LANCZOS), out, z, x, y)


def coastal_alpha(mosaic, res_m):
    """Veri maskesi × (kara + ~1,5 km), düşük çözünürlükte hesaplanıp büyütülür."""
    a = np.asarray(mosaic)
    data = a[..., 3] > 200
    r, g, b = (a[..., k].astype(np.int32) for k in range(3))
    sea = (b > r + 12) & (b >= g - 4)
    reach = max(1.0, 1500.0 / res_m)                  # piksel
    f = max(1, int(math.ceil(reach / 20.0)))          # genişletme ≤ 41 piksel olsun diye küçültme
    size = (mosaic.width // f, mosaic.height // f)
    land = Image.fromarray(((data & ~sea) * 255).astype(np.uint8)).resize(size, Image.BILINEAR)
    land = land.filter(ImageFilter.MedianFilter(5))
    k = int(reach / f) * 2 + 1
    land = land.filter(ImageFilter.MaxFilter(max(3, k))).filter(ImageFilter.GaussianBlur(max(1.0, reach / f / 3.0)))
    land = np.asarray(land.resize(mosaic.size, Image.BICUBIC)).astype(np.float32) / 255.0
    dm = Image.fromarray((data * 255).astype(np.uint8)).filter(ImageFilter.MinFilter(5)).filter(ImageFilter.GaussianBlur(1.5))
    alpha = land * (np.asarray(dm).astype(np.float32) / 255.0)
    out = a.copy()
    out[..., 3] = np.clip(alpha * 255.0 + 0.5, 0, 255).astype(np.uint8)
    return Image.fromarray(out, "RGBA")


def usgs_level(out, cache, z, lat, lon, count):
    tiles = around(z, lat, lon, count)
    xs = sorted({x for x, _ in tiles})
    ys = sorted({y for _, y in tiles})
    mosaic = Image.new("RGBA", (W * len(xs), W * len(ys)), (0, 0, 0, 0))
    for x, y in tiles:
        path = os.path.join(cache, f"usgs_{z}_{x}_{y}.png")
        if not os.path.exists(path):
            w, s, e, n = tile_bounds(z, x, y)
            urllib.request.urlretrieve(USGS.format(w=w, s=s, e=e, n=n, W=W), path)
        mosaic.paste(Image.open(path).convert("RGBA"), (W * xs.index(x), W * ys.index(y)))
    res_m = span(z) / W * 111320.0
    mosaic = coastal_alpha(mosaic, res_m)
    for x, y in tiles:
        save(mosaic.crop((W * xs.index(x), W * ys.index(y), W * (xs.index(x) + 1), W * (ys.index(y) + 1))), out, z, x, y)
    print(f"z{z}: {len(tiles)} pafta, {res_m:.1f} m/piksel")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bmng", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--site", nargs=2, type=float, required=True, metavar=("ENLEM", "BOYLAM"))
    ap.add_argument("--cache", required=True)
    args = ap.parse_args()
    lat, lon = args.site
    os.makedirs(args.cache, exist_ok=True)
    src = Image.open(args.bmng).convert("RGB")
    base = [(z, x, y) for z in range(4) for y in range(1 << z) for x in range(2 << z)]
    base += [(4, x, y) for x, y in around(4, lat, lon, 3)] + [(5, x, y) for x, y in around(5, lat, lon, 4)]
    bmng_tiles(src, args.out, base)
    print(f"Blue Marble: {len(base)} pafta")
    for z in range(7, 13):
        usgs_level(args.out, args.cache, z, lat, lon, 6)
    with open(os.path.join(args.out, "pafta.txt"), "w", encoding="utf-8") as f:
        f.write("tile 512\nellipsoid 6378137 6356752.314245\n")


if __name__ == "__main__":
    main()
