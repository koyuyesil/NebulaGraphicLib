"""Ay'ın bir bölgesinin ince yükseklik verisini (118 m/piksel) hazırlar: Assets/Moon/ay_yukseklik_us_256ppd.png.

Kaynak (kamu malı): LRO LOLA, "Moon LRO LOLA DEM 118m v1" (Mart 2014), NASA GSFC / USGS Astrogeology.
  https://astrogeology.usgs.gov/search/map/moon_lro_lola_dem_118m
Dosya 8,5 GB'tır; sıkıştırmasız ve satır satır dizili olduğundan yalnız istenen pencere HTTP aralık istekleriyle okunur.
Biçim: 92160×46080, derece başına 256 piksel, işaretli 16 bit, 0,5 m birim, referans yarıçap 1 737 400 m, eşdikdörtgen,
sütun 0 = 180° B, satır 0 = 90° K, piksel merkezleri yarımda.

Çıktı değeri v = kaynak + 20000: yarıçap = 1 727 400 m + 0,5 v (küresel ay_yukseklik_16ppd.png ile aynı taban ve ölçek).

Kullanım: python Tools/prepare_moon_region.py [--lat -67 --lon -44.5 --half-lat 2.5 --half-lon 6.25]
Yazdığı satır ("reliefpatch ...") sahnedeki cismin "relief" satırının altına konur.
"""
import argparse
import concurrent.futures
import http.client
import os
import struct
import threading

import numpy as np
from PIL import Image

HOST = "planetarymaps.usgs.gov"
PATH = "/mosaic/Lunar_LRO_LOLA_Global_LDEM_118m_Mar2014.tif"
WIDTH, HEIGHT, PPD, NODATA = 92160, 46080, 256, -32768
local = threading.local()


def fetch(host_path, first, count):
    for attempt in range(5):
        try:
            if not hasattr(local, "c"):
                local.c = http.client.HTTPSConnection(local_host[0], timeout=40)
            local.c.request("GET", host_path, headers={"Range": "bytes=%d-%d" % (first, first + count - 1)})
            r = local.c.getresponse()
            data = r.read() if r.status == 206 else b""
            if r.status == 206 and len(data) == count:
                return data
            r.close()
            raise OSError("HTTP %d" % r.status)
        except (OSError, http.client.HTTPException):
            if hasattr(local, "c"):
                local.c.close()
                del local.c
            if attempt == 4:
                raise


local_host = [HOST]


def resolve():
    """Yönlendirmeyi izler; son adresin (sunucu, yol) çiftini döndürür."""
    host, path = HOST, PATH
    for _ in range(5):
        c = http.client.HTTPSConnection(host, timeout=40)
        c.request("HEAD", path)
        r = c.getresponse()
        r.read()
        location = r.getheader("Location")
        c.close()
        if r.status // 100 != 3 or not location:
            return host, path
        if location.startswith("https://"):
            host, path = location[8:].split("/", 1)
            path = "/" + path
        else:
            path = location
    raise SystemExit("Çok fazla yönlendirme")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lat", type=float, default=-67.0)
    ap.add_argument("--lon", type=float, default=-44.5)
    ap.add_argument("--half-lat", type=float, default=2.5)
    ap.add_argument("--half-lon", type=float, default=6.25)
    ap.add_argument("--blend", type=float, default=0.4, help="kenarda küresel haritaya geçiş (derece enlem)")
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Assets", "Moon", "ay_yukseklik_us_256ppd.png"))
    a = ap.parse_args()
    x0, x1 = round((a.lon - a.half_lon + 180) * PPD), round((a.lon + a.half_lon + 180) * PPD)
    y0, y1 = round((90 - a.lat - a.half_lat) * PPD), round((90 - a.lat + a.half_lat) * PPD)
    if x0 < 0 or x1 > WIDTH or y0 < 0 or y1 > HEIGHT:
        raise SystemExit("Pencere haritanın dışına taşıyor")

    host, path = resolve()
    local_host[0] = host
    head = fetch(path, 0, 16)
    if head[:4] != b"II+\0":
        raise SystemExit("Beklenmeyen dosya biçimi (BigTIFF bekleniyordu)")
    ifd = struct.unpack("<Q", head[8:16])[0]
    n = struct.unpack("<Q", fetch(path, ifd, 8))[0]
    tags = {}
    body = fetch(path, ifd + 8, 20 * n)
    for i in range(n):
        t, _, c, v = struct.unpack("<HHQQ", body[i * 20:i * 20 + 20])
        tags[t] = (c, v)
    if tags[256][1] != WIDTH or tags[257][1] != HEIGHT or tags[259][1] != 1 or tags[273][0] != HEIGHT:
        raise SystemExit("Kaynak düzeni değişmiş: boyut, sıkıştırma ya da satır dizilişi beklenen gibi değil")
    offsets = struct.unpack("<%dQ" % (y1 - y0), fetch(path, tags[273][1] + 8 * y0, 8 * (y1 - y0)))

    w = x1 - x0
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        rows = list(pool.map(lambda o: fetch(path, o + 2 * x0, 2 * w), offsets))
    dn = np.frombuffer(b"".join(rows), dtype="<i2").reshape(y1 - y0, w).astype(np.int32)
    if (dn == NODATA).any():
        raise SystemExit("Pencerede veri olmayan piksel var")
    v = dn + 20000
    if v.min() < 0 or v.max() > 65535:
        raise SystemExit("Değer 16 bit aralığının dışında")
    Image.fromarray(v.astype(np.uint16)).save(a.out, optimize=True)
    print("%dx%d, %.1f … %.1f m, %.1f MB" % (w, y1 - y0, dn.min() * 0.5, dn.max() * 0.5, os.path.getsize(a.out) / 1e6))
    west, east, north, south = x0 / PPD - 180, x1 / PPD - 180, 90 - y0 / PPD, 90 - y1 / PPD
    print("  reliefpatch Assets/Moon/%s %.10g %.10g %.10g %.10g %.10g" % (os.path.basename(a.out), west, south, east, north, a.blend))


if __name__ == "__main__":
    main()
