"""Kademeli Dünya görüntüsü (pafta piramidi) üretir: Assets/Earth/Paftalar (motor: Engine/Assets/ImageryPyramid.h).

Düzen: z düzeyinde pafta açısı 180°/2^z, x ∈ [0, 2^(z+1)) 180° B'den doğuya, y ∈ [0, 2^z) 90° K'den güneye; 512 × 512
piksel; enlem JEODEZİK (WGS 84). Dosya <z>/<x>_<y>.jpg (tam opak) ya da .png (saydamlık = veri yok).

Kaynaklar (ikisi de ABD kamu malı):
  - Taban, z0–z3 bütün Dünya (8192 × 4096'ya denk) ve z4–z5 saha çevresi: NASA Earth Observatory, Blue Marble: Next
    Generation, world.topo.200404.3x21600x10800.jpg (Nisan 2004, bulutsuz, batimetrisiz; Reto Stöckli; atıf:
    "NASA Earth Observatory"). https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/
  - Ayrıntı, z8–z12 saha çevresi (6 × 6 pafta/düzey; z12 ≈ 9,5 m/piksel): USGS The National Map, "USGS Imagery Only"
    (USDA NAIP ve USGS ortofotoları). https://basemap.nationalmap.gov/arcgis/rest/services/USGSImageryOnly/MapServer
    Ortofotoların denizde verisi yoktur ve veri sınırı paftalar boyunca basamaklıdır. Geçişin o sınırı değil kıyıyı
    izlemesi için her düzeyde: açık deniz renkle ayrılır (mavi baskın: B > R + 12 ve B ≥ G − 4), kara + lagünler ~1,5 km
    genişletilip yumuşatılır, sonuç veri maskesiyle çarpılır. Saydam yerde motor bir kaba düzeye iner.
    Işınım eşlemesi (match_radiance): ortofotolar tabandan 3–5 kat parlaktır (pus + görüntü iyileştirme). Her düzeyde pus
    koyu nesne çıkarmayla atılır (Chavez 1988, Remote Sensing of Environment 24), sonra parlaklık ~12 km ölçekte tabana
    eşlenir (doğrusal uzayda tek kazanç; renk tonu ve ayrıntı ortofotonun). Mozaiğin dış kenarı da yumuşatılır.

Yalnız ayrıntı düzeylerini yenilemek için --bmng verilmez (taban --out içindeki z5 paftalarından okunur).

Kullanım:
    python -I Tools/build_imagery_pyramid.py --bmng world.topo.200404.3x21600x10800.jpg --out Assets/Earth/Paftalar \
        --site 28.6272 -80.6208 --cache <indirme önbelleği>
"""
import argparse
import math
import os
import urllib.request
from concurrent.futures import ThreadPoolExecutor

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
    for ext in ("jpg", "png"):   # önceki üretim öteki biçimde kalmış olabilir
        old = os.path.join(d, f"{x}_{y}.{ext}")
        if os.path.exists(old):
            os.remove(old)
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


LINEAR = np.array([c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in np.arange(256) / 255.0], np.float32)
LUMA = np.array([0.2126, 0.7152, 0.0722], np.float32)


def base_mosaic(out, west, north, size_deg, n):
    """z5 tabanının [west, west + size] × [north − size, north] parçası, n × n doğrusal parlaklık."""
    s = span(5)
    x0, y0 = int((west + 180.0) // s), int((90.0 - north) // s)
    x1, y1 = int((west + size_deg + 180.0) // s), int((90.0 - north + size_deg) // s)
    m = Image.new("RGB", (W * (x1 - x0 + 1), W * (y1 - y0 + 1)))
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            m.paste(Image.open(os.path.join(out, "5", f"{x}_{y}.jpg")).convert("RGB"), (W * (x - x0), W * (y - y0)))
    k = W / s
    left, top = (west + 180.0 - x0 * s) * k, (90.0 - north - y0 * s) * k
    m = m.resize((n, n), Image.BILINEAR, box=(left, top, left + size_deg * k, top + size_deg * k))
    return LINEAR[np.asarray(m)] @ LUMA


def low_pass(v, sigma):
    """Ayrılabilir Gauss süzgeci (kenarda sıfır; pay ve payda aynı süzgeçten geçtiği için oran etkilenmez)."""
    k = np.exp(-0.5 * (np.arange(-int(3 * sigma) - 1, int(3 * sigma) + 2) / sigma) ** 2)
    n = v.shape[0]
    i = np.arange(n)[:, None] - np.arange(n)[None, :] + len(k) // 2
    m = np.where((i >= 0) & (i < len(k)), k[np.clip(i, 0, len(k) - 1)], 0.0) / k.sum()
    return m @ v @ m.T


def match_radiance(mosaic, base, res_m):
    a = np.asarray(mosaic)
    alpha = a[..., 3]
    rgb = LINEAR[a[..., :3]]
    haze = np.percentile(rgb[alpha > 250][::17], 0.5, axis=0)
    rgb = np.maximum(rgb - haze.astype(np.float32), 0.0)
    n = base.shape[0]
    small = lambda v: np.asarray(Image.fromarray(v.astype(np.float32), "F").resize((n, n), Image.BOX))
    weight = small(alpha / 255.0)
    sigma = 12000.0 / (res_m * a.shape[0] / n)
    ours = low_pass(small((rgb @ LUMA) * (alpha / 255.0)), sigma)
    theirs = low_pass(base * weight, sigma)
    gain = np.clip(theirs / np.maximum(ours, 1e-4), 0.05, 1.5)
    gain = np.asarray(Image.fromarray(gain.astype(np.float32), "F").resize(mosaic.size, Image.BILINEAR))
    rgb *= gain[..., None]
    c = np.where(rgb <= 0.0031308, rgb * 12.92, 1.055 * np.power(np.maximum(rgb, 1e-9), 1.0 / 2.4) - 0.055)
    # Dış kenar: genişliğin 1/12'sinde yumuşak geçiş.
    t = (np.arange(a.shape[0], dtype=np.float32) + 0.5) / a.shape[0]
    t = np.clip(np.minimum(t, 1.0 - t) * 12.0, 0.0, 1.0)
    t = t * t * (3.0 - 2.0 * t)
    out = np.empty_like(a)
    out[..., :3] = np.clip(c * 255.0 + 0.5, 0, 255)
    out[..., 3] = np.clip(alpha * t[:, None] * t[None, :] + 0.5, 0, 255)
    print(f"  pus {haze.round(3)}, kazanç ortanca {np.median(gain[alpha > 128]):.2f}")
    return Image.fromarray(out, "RGBA")


def usgs_level(out, cache, z, lat, lon, count):
    tiles = around(z, lat, lon, count)
    xs = sorted({x for x, _ in tiles})
    ys = sorted({y for _, y in tiles})
    mosaic = Image.new("RGBA", (W * len(xs), W * len(ys)), (0, 0, 0, 0))

    def fetch(tile):
        x, y = tile
        path = os.path.join(cache, f"usgs_{z}_{x}_{y}.png")
        if not os.path.exists(path):
            w, s, e, n = tile_bounds(z, x, y)
            urllib.request.urlretrieve(USGS.format(w=w, s=s, e=e, n=n, W=W), path + ".part")
            os.replace(path + ".part", path)
        return path

    with ThreadPoolExecutor(4) as pool:
        paths = list(pool.map(fetch, tiles))
    for (x, y), path in zip(tiles, paths):
        mosaic.paste(Image.open(path).convert("RGBA"), (W * xs.index(x), W * ys.index(y)))
    res_m = span(z) / W * 111320.0
    west, _, _, north = tile_bounds(z, xs[0], ys[0])
    mosaic = match_radiance(coastal_alpha(mosaic, res_m), base_mosaic(out, west, north, span(z) * len(xs), 384), res_m)
    for x, y in tiles:
        save(mosaic.crop((W * xs.index(x), W * ys.index(y), W * (xs.index(x) + 1), W * (ys.index(y) + 1))), out, z, x, y)
    print(f"z{z}: {len(tiles)} pafta, {res_m:.1f} m/piksel")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bmng")
    ap.add_argument("--out", required=True)
    ap.add_argument("--site", nargs=2, type=float, required=True, metavar=("ENLEM", "BOYLAM"))
    ap.add_argument("--cache", required=True)
    args = ap.parse_args()
    lat, lon = args.site
    os.makedirs(args.cache, exist_ok=True)
    if args.bmng:
        build_base(args, lat, lon)
    for z in range(8, 13):
        usgs_level(args.out, args.cache, z, lat, lon, 6)
    with open(os.path.join(args.out, "pafta.txt"), "w", encoding="utf-8") as f:
        f.write("tile 512\nellipsoid 6378137 6356752.314245\n")


def build_base(args, lat, lon):
    src = Image.open(args.bmng).convert("RGB")
    base = [(z, x, y) for z in range(4) for y in range(1 << z) for x in range(2 << z)]
    base += [(4, x, y) for x, y in around(4, lat, lon, 3)] + [(5, x, y) for x, y in around(5, lat, lon, 4)]
    bmng_tiles(src, args.out, base)
    print(f"Blue Marble: {len(base)} pafta")


if __name__ == "__main__":
    main()
