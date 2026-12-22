"""NASA CGI Moon Kit haritalarını motorun okuyacağı biçime çevirir (Assets/Moon/).

Kaynak (kamu malı, NASA Goddard SVS 4720, "CGI Moon Kit", Ernie Wright 2019):
  https://svs.gsfc.nasa.gov/4720
  ldem_16_uint.tif        LRO LOLA yükseklik haritası, 5760×2880 (derece başına 16 piksel, ~1,9 km/piksel ekvatorda),
                          işaretsiz 16 bit, birim yarım metre, referans yarıçap 1 727 400 m.
  lroc_color_poles_8k.tif LRO LROC WAC renk mozaiği (kutuplar dahil), 8192×4096, 24 bit RGB.
Her iki harita da eşdikdörtgen (equirectangular): sütun 0 = 180° B, satır 0 = 90° K; boylam 0 ortada.

Kullanım (dosyalar önce elle ya da curl ile indirilir):
    python Tools/prepare_moon_maps.py --dem ldem_16_uint.tif --color lroc_color_poles_8k.tif

Çıktı:
    Assets/Moon/ay_yukseklik_16ppd.png  16 bit gri PNG, kaynakla aynı değerler (kayıpsız)
    Assets/Moon/ay_renk_8k.jpg          sRGB JPEG (kalite 92)
    Assets/Moon/KAYNAK.txt              kaynak, birim ve kullanım notu
"""

import argparse
import os

from PIL import Image

Image.MAX_IMAGE_PIXELS = None   # 8k ve 16 ppd haritalar PIL'in varsayılan sınırını aşar


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
    ap.add_argument("--dem", required=True, help="ldem_16_uint.tif")
    ap.add_argument("--color", required=True, help="lroc_color_poles_8k.tif")
    args = ap.parse_args()
    out = os.path.join(args.root, "Assets", "Moon")
    os.makedirs(out, exist_ok=True)

    dem = Image.open(args.dem)
    if dem.mode not in ("I;16", "I;16L", "I;16B", "I"):
        raise SystemExit("Beklenmeyen yükseklik biçimi: %s" % dem.mode)
    w, h = dem.size
    if w != 2 * h:
        raise SystemExit("Eşdikdörtgen bekleniyordu (genişlik = 2 × yükseklik): %dx%d" % (w, h))
    lo, hi = dem.getextrema()
    dem_out = os.path.join(out, "ay_yukseklik_16ppd.png")
    dem.save(dem_out, optimize=True)
    print("Yükseklik: %s (%dx%d), %0.1f … %0.1f m (R = 1737,4 km'ye göre)" % (dem_out, w, h, lo * 0.5 - 10000.0, hi * 0.5 - 10000.0))

    color = Image.open(args.color).convert("RGB")
    color_out = os.path.join(out, "ay_renk_8k.jpg")
    color.save(color_out, quality=92, optimize=True, subsampling=0)
    print("Renk: %s (%dx%d)" % (color_out, color.size[0], color.size[1]))

    with open(os.path.join(out, "KAYNAK.txt"), "w", encoding="utf-8") as f:
        f.write("NASA Goddard Scientific Visualization Studio, CGI Moon Kit (SVS 4720), https://svs.gsfc.nasa.gov/4720\n"
                "Kamu malı (NASA). Veri: LRO LOLA (yükseklik) ve LRO LROC WAC (renk), 2019.\n\n"
                "ay_yukseklik_16ppd.png: ldem_16_uint.tif ile aynı değerler. 16 bit işaretsiz, birim 0,5 m,\n"
                "  yarıçap = 1 727 400 m + 0,5 × değer. Eşdikdörtgen 5760×2880, sütun 0 = 180° B, satır 0 = 90° K,\n"
                "  piksel merkezi: boylam = −180 + (i + 0,5)/16, enlem = 90 − (j + 0,5)/16 (derece).\n"
                "ay_renk_8k.jpg: lroc_color_poles_8k.tif, sRGB, aynı eşdikdörtgen düzen (8192×4096).\n")


if __name__ == "__main__":
    main()
