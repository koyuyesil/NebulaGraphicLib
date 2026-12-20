"""Gece ışıkları pafta piramidi: Assets/Earth/Paftalar_gece (motor: Engine/Assets/ImageryPyramid.h; düzen gündüz piramidiyle
aynı: z düzeyinde pafta açısı 180°/2^z, 512 × 512, enlem jeodezik).

Gezegen öbeği kurulurken (Runtime/Rendering/PlanetRenderer) bu piramitten doğrusal parlaklık L okunur ve öbek dokusunun
alfasına √L yazılır; gölgelendirici rengi küresel gece dokusunun (dunya_gece_8k.jpg) tonuyla birleştirir (pan-sharpening,
Brovey dönüşümü). Paftalar "yalnız ışık" değerlerini taşır (tools/prepare_earth_maps.py prepare_night ile aynı: Black Marble
kara taban katmanı kırmızı kanal eşiğiyle ayrılır; yaklaşık yöntem) ve küresel dokuyla aynı ölçektedir: ölçek, küresel
dokunun ortalama doğrusal parlaklığı ile 3 km haritanınki eşlenerek bulunur (yeniden örnekleme ortalamayı korur).

Kaynaklar (NASA Earth Observatory, Black Marble 2016 renkli; Suomi NPP VIIRS gün/gece bandı; kamu malı):
  - z0–z3 bütün Dünya: BlackMarble_2016_3km.jpg (13500 × 6750)
  - z4–z7 saha çevresi: BlackMarble_2016_B1.jpg (500 m, 21600 × 21600; 90° B–0°, 0°–90° K)
  https://science.nasa.gov/earth/earth-observatory/earth-at-night/maps/

Kullanım:
    python -I tools/build_night_pyramid.py --global BlackMarble_2016_3km.jpg --tile BlackMarble_2016_B1.jpg \
        --out Assets/Earth/Paftalar_gece --site 28.6272 -80.6208
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_imagery_pyramid import W, around, span, tile_bounds  # noqa: E402

Image.MAX_IMAGE_PIXELS = None
NIGHT_BASE = 48.0 / 255.0                    # prepare_earth_maps.py ile aynı
LUMA = np.array([0.2126, 0.7152, 0.0722], np.float32)
B1 = (-90.0, 0.0, 0.0, 90.0)                 # batı, güney, doğu, kuzey


def srgb_to_linear(c):
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4).astype(np.float32)


def linear_to_srgb(c):
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * np.power(np.maximum(c, 0.0), 1.0 / 2.4) - 0.055)


def lights(rgb8):
    """8 bit sRGB → doğrusal "yalnız ışık" (taban katmanı ayrılmış)."""
    lin = srgb_to_linear(np.asarray(rgb8, dtype=np.float32) / 255.0)
    red = lin[..., 0]
    base = float(srgb_to_linear(np.float32(NIGHT_BASE)))
    keep = np.maximum(red - base, 0.0) / np.maximum(red, 1e-6)
    return lin * keep[..., None]


def resize_linear(a, size):
    ch = [np.asarray(Image.fromarray(a[..., c].astype(np.float32), "F").resize(size, Image.LANCZOS)) for c in range(3)]
    return np.maximum(np.stack(ch, axis=-1), 0.0)


def save(lin, out, z, x, y):
    d = os.path.join(out, str(z))
    os.makedirs(d, exist_ok=True)
    srgb = np.rint(linear_to_srgb(np.clip(lin, 0.0, 1.0)) * 255.0).astype(np.uint8)
    Image.fromarray(srgb, "RGB").save(os.path.join(d, f"{x}_{y}.jpg"), quality=92)


def mean_luma(img, rows=512):
    """Görüntünün ortalama doğrusal "yalnız ışık" parlaklığı (satır bloklarıyla, bellek sınırlı)."""
    total, n = 0.0, 0
    for r0 in range(0, img.height, rows):
        block = lights(img.crop((0, r0, img.width, min(r0 + rows, img.height))))
        total += float((block @ LUMA).sum())
        n += block.shape[0] * block.shape[1]
    return total / n


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--global", dest="glob", required=True)
    ap.add_argument("--tile", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--site", nargs=2, type=float, required=True, metavar=("ENLEM", "BOYLAM"))
    ap.add_argument("--reference", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Assets", "Earth",
                                                         "dunya_gece_8k.jpg"))
    args = ap.parse_args()
    lat, lon = args.site
    glob = Image.open(args.glob).convert("RGB")
    ref = Image.open(args.reference).convert("RGB")
    ref_mean = float((srgb_to_linear(np.asarray(ref, dtype=np.float32) / 255.0) @ LUMA).mean())
    k = ref_mean / max(mean_luma(glob), 1e-12)
    print(f"ölçek k = {k:.4f} (küresel doku ortalaması {ref_mean:.6f})")

    # z3: 3 km haritadan; z2–z0: 2 × 2 doğrusal ortalama (enerji korunur).
    ppd = glob.width / 360.0
    level = {}
    for y in range(1 << 3):
        for x in range(2 << 3):
            w, s, e, n = tile_bounds(3, x, y)
            box = (round((w + 180.0) * ppd), round((90.0 - n) * ppd), round((e + 180.0) * ppd), round((90.0 - s) * ppd))
            level[(x, y)] = resize_linear(lights(glob.crop(box)) * k, (W, W))
            save(level[(x, y)], args.out, 3, x, y)
    for z in (2, 1, 0):
        up = level
        level = {}
        for y in range(1 << z):
            for x in range(2 << z):
                q = np.concatenate([
                    np.concatenate([up[(2 * x, 2 * y)], up[(2 * x + 1, 2 * y)]], axis=1),
                    np.concatenate([up[(2 * x, 2 * y + 1)], up[(2 * x + 1, 2 * y + 1)]], axis=1)], axis=0)
                level[(x, y)] = q.reshape(W, 2, W, 2, 3).mean(axis=(1, 3))
                save(level[(x, y)], args.out, z, x, y)
    print("küresel: z0–z3")

    # z4–z7: 500 m pafta (yalnız tümü B1 içinde kalan paftalar; dışında motor kaba düzeye iner).
    tile = Image.open(args.tile).convert("RGB")
    tppd = tile.width / 90.0
    # Tutarlılık: B1 bölgesinin ortalaması 3 km haritadakiyle aynı ölçekte mi?
    region = glob.crop((round(90.0 * ppd), 0, round(180.0 * ppd), round(90.0 * ppd)))
    ratio = mean_luma(region) / max(mean_luma(tile.resize(region.size, Image.BOX)), 1e-12)
    print(f"3 km / 500 m ortalama oranı (B1 bölgesi): {ratio:.3f}")
    count = {4: 4, 5: 6, 6: 6, 7: 6}
    made = 0
    for z in range(4, 8):
        for x, y in around(z, lat, lon, count[z]):
            w, s, e, n = tile_bounds(z, x, y)
            if w < B1[0] or e > B1[2] or s < B1[1] or n > B1[3]:
                continue
            box = (round((w - B1[0]) * tppd), round((B1[3] - n) * tppd), round((e - B1[0]) * tppd), round((B1[3] - s) * tppd))
            save(resize_linear(lights(tile.crop(box)) * k * ratio, (W, W)), args.out, z, x, y)
            made += 1
    print(f"saha: z4–z7, {made} pafta (z7 ~ {span(7) * 111.32e3 / W:.0f} m/piksel)")
    with open(os.path.join(args.out, "pafta.txt"), "w", encoding="utf-8") as f:
        f.write("tile 512\nellipsoid 6378137 6356752.314245\n")


if __name__ == "__main__":
    main()
