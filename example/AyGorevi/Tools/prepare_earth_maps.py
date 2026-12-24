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

Gece ışıkları (--night): NASA Earth Observatory, Black Marble 2016 renkli harita (Suomi NPP VIIRS gün/gece bandı;
  Joshua Stevens, Miguel Román, NASA GSFC), BlackMarble_2016_3km.jpg 13500×6750:
  https://science.nasa.gov/earth/earth-observatory/earth-at-night/maps/
  YAKLAŞIK YÖNTEM: JPEG kalibre radyans değil, gerilmiş bir görselleştirmedir ve karaları gösteren soluk bir taban
  katmanı içerir. (1) Taban katmanı ayrılır: doğrusal ışıma e = c · max(0, R − R₀) / R (R kırmızı kanalın doğrusal
  değeri, R₀ = taban düzeyi, sRGB 48; Sahra/Avustralya çölünde taban R ≤ 40, ışık çekirdekleri > 200). (2) Kalan
  doğrusal değer radyansla orantılı sayılır; 1,0 = GECE_TEPE radyansı (motor: Tools/SceneBuilder/MissionScenes.cpp). Kalibre veri: VIIRS
  VNP46A4 yıllık radyans (LAADS DAAC, Earthdata hesabı gerekir).
Bulutlar (--clouds): NASA Earth Observatory, The Blue Marble (2002; Reto Stöckli), cloud.W.2001210.21600x21600.png ve cloud.E…
  (43200×21600, ~1 km/piksel; MODIS görünür bant iki gün + kutuplarda termal kızılötesi): değer = bulut yansıtıcılığı ≈ örtücülük.
  W/E yarıları 0° boylamında birbirini tutmaz, kutupları boştur. --clouds-base cloud_combined_2048.jpg (aynı ürünün dikişsiz,
  kutupları termal kızılötesiyle dolu birleşik haritası) verilirse çok bantlı harmanlama: çıktı = B + (H − alçak geçiren(H));
  geniş yapı B'den, ~20 km altı ayrıntı W/E'den (Burt & Adelson 1983, "A Multiresolution Spline", ACM ToG 2(4)).
  NASA sunucusu kapandığı için dosyalar Internet Archive kopyasından alınır (imagerecords/57000/57747).
  https://science.nasa.gov/earth/earth-observatory/the-blue-marble-true-color-global-imagery-at-1km-resolution/

Kullanım (her girdi isteğe bağlıdır; verilen haritalar yeniden üretilir):
    python -I Tools/prepare_earth_maps.py --color world.topo.200412.3x21600x10800.jpg --dem gebco_08_rev_elev_21600x10800.tif
    python -I Tools/prepare_earth_maps.py --night BlackMarble_2016_3km.jpg --clouds cloud.W.2001210.21600x21600.png cloud.E.2001210.21600x21600.png --clouds-base cloud_combined_2048.jpg

Çıktı:
    Assets/Earth/dunya_renk_8k.jpg        sRGB JPEG (kalite 92)
    Assets/Earth/dunya_yukseklik_8k.png   16 bit gri PNG, yarıçap = 6 352 000 m + 0,5 m × değer
    Assets/Earth/dunya_gece_8k.jpg        sRGB JPEG: gece ışıkları (yalnız ışık; taban katmanı ayrılmış)
    Assets/Earth/dunya_bulut.jpg          8 bit gri JPEG: bulut örtücülüğü (0 açık, 255 tam), 16384×8192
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


def srgb_to_linear(v):
    """IEC 61966-2-1, v ∈ [0, 1]."""
    return np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4)


def linear_to_srgb(v):
    return np.where(v <= 0.0031308, v * 12.92, 1.055 * np.power(np.maximum(v, 0.0), 1.0 / 2.4) - 0.055)


NIGHT_BASE = 48.0 / 255.0   # Black Marble taban katmanının üst düzeyi (sRGB)


def prepare_night(path, out):
    img = Image.open(path).convert("RGB")
    if img.size[0] != 2 * img.size[1]:
        raise SystemExit("Gece haritası 2:1 değil: %s" % (img.size,))
    lin = srgb_to_linear(np.asarray(img, dtype=np.float32) / 255.0)
    red = lin[..., 0]
    base = srgb_to_linear(np.float32(NIGHT_BASE))
    keep = np.maximum(red - base, 0.0) / np.maximum(red, 1e-6)
    lights = lin * keep[..., None]
    lights /= max(float(lights.max()), 1e-6)
    # Doğrusal değerde küçültülür (ışık enerjisi korunur), sonra jeosantrik satırlar.
    channels = [np.asarray(Image.fromarray(lights[..., c].astype(np.float32), "F").resize((W, 2 * H), Image.LANCZOS))
                for c in range(3)]
    lights = np.maximum(np.stack(channels, axis=-1), 0.0)
    lights, _ = remap(lights)
    lights = np.clip(lights / max(float(lights.max()), 1e-6), 0.0, 1.0)
    Image.fromarray(np.rint(linear_to_srgb(lights) * 255.0).astype(np.uint8), "RGB").save(
        os.path.join(out, "dunya_gece_8k.jpg"), quality=92)


def prepare_clouds(paths, out, base=None):
    """Tek dosya ya da batı + doğu yarısı (21600×21600 iki pafta). Çıktı en çok 16384×8192 (~2,4 km/piksel); büyütülmez."""
    halves = [Image.open(p) for p in paths]
    if sum(h.size[0] for h in halves) != 2 * halves[0].size[1]:
        raise SystemExit("Bulut haritası 2:1 değil: %s" % ([h.size for h in halves],))
    w = min(16384, sum(h.size[0] for h in halves))
    h = w // 2
    low = np.asarray(Image.open(base).convert("L")) if base else None
    if low is not None and low.shape[1] != 2 * low.shape[0]:
        raise SystemExit("Birleşik bulut haritası 2:1 değil: %s" % (low.shape,))
    parts = []
    while halves:
        img = halves.pop(0).convert("L")   # yarılar sırayla açılır: ikisi birden bellekte ~1 GB tutar
        k = len(parts)
        # Yatay ve düşey küçültme; sınırda komşu yarıdan örnek alınmaz (180° ve 0° boylamında yarım piksellik fark).
        parts.append(np.array(img.resize((w // len(paths), h), Image.LANCZOS) if img.size != (w // len(paths), h) else img))
        del img
        if low is not None:
            # Yarı başına alçak geçiren: kenar kopyalanır, 0° boylamındaki basamak ayrıntı bandına girmez.
            lw, lh = low.shape[1] // len(paths), low.shape[0]
            size = (w // len(paths), h)
            blur = Image.fromarray(parts[k], "L").resize((lw, lh), Image.BOX)
            blur = np.asarray(blur.resize(size, Image.BICUBIC))
            full = np.concatenate([low[:, -8:], low, low[:, :8]], axis=1)   # boylamda sarılır
            x0 = 8 + k * lw
            b = np.asarray(Image.fromarray(full, "L").resize(size, Image.BICUBIC, box=(x0, 0, x0 + lw, lh)))
            for y in range(0, h, 256):
                s = slice(y, y + 256)
                parts[k][s] = np.clip(b[s].astype(np.int16) + parts[k][s] - blur[s], 0, 255).astype(np.uint8)
    a = np.concatenate(parts, axis=1)
    rows = np.arange(h) + 0.5
    # Aynı jeosantrik eşleme.
    psi = np.radians(90.0 - rows * 180.0 / h)
    phi = np.arctan(np.tan(psi) / (1.0 - F) ** 2)
    src = np.clip((math.pi / 2.0 - phi) / math.pi * h - 0.5, 0.0, h - 1.0)
    r0 = np.floor(src).astype(np.int64)
    r1 = np.minimum(r0 + 1, h - 1)
    t = (src - r0).astype(np.float32)[:, None]
    mapped = np.empty_like(a)
    for y in range(0, h, 256):   # satır blokları: bütün harita kayan noktaya birden çevrilmez
        s = slice(y, y + 256)
        mapped[s] = np.clip(np.rint(a[r0[s]] * (1.0 - t[s]) + a[r1[s]] * t[s]), 0, 255).astype(np.uint8)
    target = os.path.join(out, "dunya_bulut.jpg")
    # Derlemenin sabit bağladığı dosya yerinde değiştirilmez: yeni dosya yazılıp yerine konur.
    Image.fromarray(mapped, "L").save(target + ".yeni", "JPEG", quality=90)
    os.replace(target + ".yeni", target)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
    ap.add_argument("--color")
    ap.add_argument("--dem")
    ap.add_argument("--night")
    ap.add_argument("--clouds", nargs="+")
    ap.add_argument("--clouds-base")
    args = ap.parse_args()
    out = os.path.join(args.root, "Assets", "Earth")
    os.makedirs(out, exist_ok=True)
    if args.night:
        prepare_night(args.night, out)
    if args.clouds:
        prepare_clouds(args.clouds, out, args.clouds_base)
    if args.color and args.dem:
        prepare_surface(args.color, args.dem, out)
    write_source_note(out)
    print("Yazıldı:", out)


def prepare_surface(color_path, dem_path, out):
    color = Image.open(color_path).convert("RGB")
    if color.size[0] != 2 * color.size[1]:
        raise SystemExit("Renk haritası 2:1 değil: %s" % (color.size,))
    color = np.asarray(color.resize((W, 2 * H), Image.LANCZOS), dtype=np.float32)
    color, _ = remap(color)
    Image.fromarray(np.clip(np.rint(color), 0, 255).astype(np.uint8), "RGB").save(
        os.path.join(out, "dunya_renk_8k.jpg"), quality=92)

    dem = Image.open(dem_path)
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


def write_source_note(out):
    with open(os.path.join(out, "KAYNAK.txt"), "w", encoding="utf-8") as f:
        f.write(
            "NASA Earth Observatory, Blue Marble: Next Generation (Reto Stöckli; atıf: \"NASA Earth Observatory\").\n"
            "https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/\n"
            "Renk: world.topo.200412 (Aralık 2004, MODIS). Yükseklik: gebco_08_rev_elev (GEBCO, British Oceanographic\n"
            "Data Centre; görüntü Jesse Allen, NASA Earth Observatory), 0–6400 m.\n"
            "Hazırlayan: Tools/prepare_earth_maps.py\n\n"
            "dunya_yukseklik_8k.png: 16 bit işaretsiz, yarıçap = 6 352 000 m + 0,5 m × değer (WGS 84 elipsoidi + kara\n"
            "  yüksekliği; denizler elipsoit yüzeyinde, geoit farkı eklenmez: yaklaşık yöntem, en çok ~±100 m).\n"
            "  Eşdikdörtgen 8192×4096, satırlar JEOSANTRİK enlem: sütun 0 = 180° B, satır 0 = 90° K,\n"
            "  piksel merkezi: boylam = −180 + (i + 0,5)·360/8192, enlem = 90 − (j + 0,5)·180/4096 (derece).\n"
            "dunya_renk_8k.jpg: sRGB, aynı düzen.\n\n"
            "dunya_gece_8k.jpg: NASA Earth Observatory, Black Marble 2016 (Suomi NPP VIIRS; Joshua Stevens, Miguel Román,\n"
            "  NASA GSFC). https://science.nasa.gov/earth/earth-observatory/earth-at-night/maps/  BlackMarble_2016_3km.jpg.\n"
            "  Yalnız ışık: kara taban katmanı ayrılmış (yaklaşık yöntem); doğrusal değer radyansla orantılı, 1,0 = tepe.\n"
            "  sRGB, aynı düzen 8192×4096.\n"
            "dunya_bulut.jpg: NASA Earth Observatory, The Blue Marble (2002; Reto Stöckli), imagerecords/57000/57747\n"
            "  (cloud.W / cloud.E 2001210, 43200×21600; geniş yapı ve kutuplar cloud_combined_2048; Internet Archive kopyası).\n"
            "  https://science.nasa.gov/earth/earth-observatory/the-blue-marble-true-color-global-imagery-at-1km-resolution/\n"
            "  Gri: bulut örtücülüğü (0 açık, 255 tam). 16384×8192 (~2,4 km/piksel), satırlar jeosantrik enlem.\n")


if __name__ == "__main__":
    main()
