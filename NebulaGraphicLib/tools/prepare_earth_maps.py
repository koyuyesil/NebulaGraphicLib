"""NASA Blue Marble Next Generation haritalarını motorun okuyacağı biçime çevirir (Assets/Earth/).

Kaynak (NASA Earth Observatory, Blue Marble: Next Generation; atıf: "NASA Earth Observatory"):
  https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/base-topography/
  world.topo.200412.3x21600x10800.jpg  Aralık 2004 yüzey rengi (MODIS), kabartma gölgeli, 21600×10800 (~2 km/piksel)
  https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/topography-bathymetry-maps/
  gebco_08_rev_elev_21600x10800.tif    kara yüksekliği (GEBCO, British Oceanographic Data Centre), 8 bit,
                                        0–6400 m doğrusal (0 = deniz seviyesi ve denizler)
Her iki harita eşdikdörtgen: sütun 0 = 180° B, satır 0 = 90° K; enlem JEODEZİK (WGS 84).

Motorun yükseklik haritası (Physics/ReliefMap.h) satırları JEOSANTRİK enlemle dizer (birim yön → enlem) ve yarıçap
taşır: r = taban + ölçek × değer. Bu yüzden:
  - Her çıktı satırının jeosantrik enlemi ψ jeodezik enleme çevrilir: tan φ = tan ψ / (1 − f)² (yüzeydeki nokta için
    kesin; Torge & Müller, "Geodesy", 4. bs., §6.2.1). Kaynak bu enlemde doğrusal ara değerlemeyle örneklenir.
  - Yarıçap = WGS 84 elipsoidinin ψ yönündeki yarıçapı + yükseklik: r_e(ψ) = a b / √((b cos ψ)² + (a sin ψ)²)
    (a = 6 378 137 m, f = 1/298,257223563). Yükseklik elipsoid normali boyunca ölçülür; yarıçap yönüyle arasındaki açı
    en çok 0,19°, 6,4 km'de fark < 0,04 m.
  - YAKLAŞIK YÖNTEM: GEBCO yüksekliği ortalama deniz seviyesine (geoide) göredir; geoit–elipsoit farkı (en çok ~±100 m,
    EGM96) eklenmez. Yörüngeden görünmez; yüzeye inişte 100 m mertebesinde yükseklik hatasıdır.
  Renk haritası aynı jeosantrik enlem düzenine taşınır (öbek UV'si birim yönden hesaplanır).
Çıktı 8192×4096 (Ay haritalarıyla aynı boy; ekvatorda ~4,9 km/piksel). Yatayda önce Lanczos ile 8192'ye, düşeyde
8192'ye küçültülür (2× aşırı örnekleme), sonra enlem düzeltmesiyle 4096 satıra doğrusal ara değerlenir.

Kullanım:
    python -I tools/prepare_earth_maps.py --color world.topo.200412.3x21600x10800.jpg --dem gebco_08_rev_elev_21600x10800.tif

Çıktı:
    Assets/Earth/dunya_renk_8k.jpg        sRGB JPEG (kalite 92)
    Assets/Earth/dunya_yukseklik_8k.png   16 bit gri PNG, yarıçap = 6 352 000 m + 0,5 m × değer
    Assets/Earth/KAYNAK.txt               kaynak, birim ve kullanım notu
"""

import argparse
import math
import os

import numpy as np
from PIL import Image

Image.MAX_IMAGE_PIXELS = None

A = 6378137.0
F = 1.0 / 298.257223563
B = A * (1.0 - F)
BASE = 6352000.0
SCALE = 0.5
W, H = 8192, 4096


def geocentric_rows(src_h):
    """Çıktı satırlarının kaynak satır koordinatı (kesirli) ve jeosantrik enlemleri (radyan)."""
    psi = np.radians(90.0 - (np.arange(H) + 0.5) * 180.0 / H)
    phi = np.arctan(np.tan(psi) / (1.0 - F) ** 2)
    rows = (math.pi / 2.0 - phi) / math.pi * src_h - 0.5
    return np.clip(rows, 0.0, src_h - 1.0), psi


def remap(img):
    """(src_h, W, ...) dizisini jeosantrik satırlara doğrusal ara değerler."""
    rows, psi = geocentric_rows(img.shape[0])
    r0 = np.floor(rows).astype(np.int64)
    r1 = np.minimum(r0 + 1, img.shape[0] - 1)
    t = (rows - r0).reshape((-1,) + (1,) * (img.ndim - 1))
    return img[r0] * (1.0 - t) + img[r1] * t, psi


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
    ap.add_argument("--color", required=True)
    ap.add_argument("--dem", required=True)
    args = ap.parse_args()
    out = os.path.join(args.root, "Assets", "Earth")
    os.makedirs(out, exist_ok=True)

    color = Image.open(args.color).convert("RGB")
    if color.size[0] != 2 * color.size[1]:
        raise SystemExit("Renk haritası 2:1 değil: %s" % (color.size,))
    color = np.asarray(color.resize((W, 2 * H), Image.LANCZOS), dtype=np.float32)
    color, _ = remap(color)
    Image.fromarray(np.clip(np.rint(color), 0, 255).astype(np.uint8), "RGB").save(
        os.path.join(out, "dunya_renk_8k.jpg"), quality=92)

    dem = Image.open(args.dem)
    if dem.mode != "L" or dem.size[0] != 2 * dem.size[1]:
        raise SystemExit("Beklenmeyen yükseklik biçimi: %s %s" % (dem.mode, dem.size))
    elevation = np.asarray(dem, dtype=np.float32) * (6400.0 / 255.0)
    elevation = np.asarray(Image.fromarray(elevation, "F").resize((W, 2 * H), Image.LANCZOS), dtype=np.float64)
    elevation = np.maximum(elevation, 0.0)   # Lanczos kıyıda deniz seviyesinin altına salınabilir
    elevation, psi = remap(elevation)
    re = A * B / np.sqrt((B * np.cos(psi)) ** 2 + (A * np.sin(psi)) ** 2)
    radius = re[:, None] + elevation
    value = np.rint((radius - BASE) / SCALE)
    if value.min() < 0 or value.max() > 65535:
        raise SystemExit("Değer aralık dışı: %g..%g" % (value.min(), value.max()))
    Image.fromarray(value.astype(np.uint16)).save(os.path.join(out, "dunya_yukseklik_8k.png"))

    with open(os.path.join(out, "KAYNAK.txt"), "w", encoding="utf-8") as f:
        f.write(
            "NASA Earth Observatory, Blue Marble: Next Generation (Reto Stöckli; atıf: \"NASA Earth Observatory\").\n"
            "https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/\n"
            "Renk: world.topo.200412 (Aralık 2004, MODIS). Yükseklik: gebco_08_rev_elev (GEBCO, British Oceanographic\n"
            "Data Centre; görüntü Jesse Allen, NASA Earth Observatory), 0–6400 m.\n"
            "Hazırlayan: tools/prepare_earth_maps.py\n\n"
            "dunya_yukseklik_8k.png: 16 bit işaretsiz, yarıçap = 6 352 000 m + 0,5 m × değer (WGS 84 elipsoidi + kara\n"
            "  yüksekliği; denizler elipsoit yüzeyinde, geoit farkı eklenmez: yaklaşık yöntem, en çok ~±100 m).\n"
            "  Eşdikdörtgen 8192×4096, satırlar JEOSANTRİK enlem: sütun 0 = 180° B, satır 0 = 90° K,\n"
            "  piksel merkezi: boylam = −180 + (i + 0,5)·360/8192, enlem = 90 − (j + 0,5)·180/4096 (derece).\n"
            "dunya_renk_8k.jpg: sRGB, aynı düzen.\n")
    print("Yazıldı:", out)


if __name__ == "__main__":
    main()
