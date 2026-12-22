"""Gökyüzü doğrulama: yakalamanın telemetrisindeki beklenen konumları görüntünün üstüne çizer (elle karşılaştırma).

Kullanım:  python Tools/sky_overlay.py captures/gokyuzu
Her <ad>.png + <ad>.json için <ad>_isaretli.png yazar ve özet tablo basar:
  - Gök cisimleri (Güneş, Ay, gezegenler): motorun efemerisinden azimut/yükseklik, açısal çap; görüntüde daire + ad.
  - Parlak yıldızlar (V ≤ 3,5): katalog yönü (J2000 + özdevinim) → yerel ufuk; küçük daire + V kadri.
    Yıldız çiziminden ayrı yol: daire ile görüntüdeki yıldız üst üste düşmelidir.
  - Bağımsız denetim: Güneş'in azimut/yüksekliği NOAA güneş konumu algoritmasıyla (Meeus, "Astronomical Algorithms"
    böl. 25'in kısaltılmışı; ~0,01°) yeniden hesaplanır ve motorla farkı yazılır.
Elle doğrulama: aynı yer ve UTC anı için Stellarium'da azimut/yükseklik değerleri tabloyla karşılaştırılır
(Stellarium'da atmosferik kırılmayı kapatın: motor kırılma uygulamaz).
"""
import glob
import json
import math
import os
import sys

from PIL import Image, ImageDraw


def sun_horizon(jd, lat, lon):
    """NOAA / Meeus böl. 25 kısaltılmış: Güneş'in görünen azimutu (kuzeyden doğuya) ve yüksekliği, kırılmasız."""
    t = (jd - 2451545.0) / 36525.0
    l0 = (280.46646 + t * (36000.76983 + 0.0003032 * t)) % 360.0
    m = math.radians(357.52911 + t * (35999.05029 - 0.0001537 * t))
    c = (1.914602 - t * (0.004817 + 0.000014 * t)) * math.sin(m) + (0.019993 - 0.000101 * t) * math.sin(2 * m) + 0.000289 * math.sin(3 * m)
    omega = math.radians(125.04 - 1934.136 * t)
    lam = math.radians(l0 + c - 0.00569 - 0.00478 * math.sin(omega))
    eps0 = 23.0 + (26.0 + (21.448 - t * (46.815 + t * (0.00059 - t * 0.001813))) / 60.0) / 60.0
    eps = math.radians(eps0 + 0.00256 * math.cos(omega))
    ra = math.atan2(math.cos(eps) * math.sin(lam), math.cos(lam))
    dec = math.asin(math.sin(eps) * math.sin(lam))
    # Greenwich ortalama yıldız zamanı (Meeus denk. 12.4)
    gmst = (280.46061837 + 360.98564736629 * (jd - 2451545.0) + t * t * (0.000387933 - t / 38710000.0)) % 360.0
    h = math.radians(gmst + lon) - ra
    phi = math.radians(lat)
    alt = math.asin(math.sin(phi) * math.sin(dec) + math.cos(phi) * math.cos(dec) * math.cos(h))
    az = math.atan2(-math.sin(h) * math.cos(dec), math.cos(phi) * math.sin(dec) - math.sin(phi) * math.cos(dec) * math.cos(h))
    return math.degrees(az) % 360.0, math.degrees(alt)


def jd_to_utc(jd):
    z = int(jd + 0.5); f = jd + 0.5 - z
    a = z if z < 2299161 else z + 1 + int((z - 1867216.25) / 36524.25) - int(int((z - 1867216.25) / 36524.25) / 4)
    b = a + 1524; c = int((b - 122.1) / 365.25); d = int(365.25 * c); e = int((b - d) / 30.6001)
    day = b - d - int(30.6001 * e) + f
    month = e - 1 if e < 14 else e - 13
    year = c - 4716 if month > 2 else c - 4715
    hours = (day % 1) * 24
    return f"{year:04d}-{month:02d}-{int(day):02d} {int(hours):02d}:{int((hours % 1) * 60):02d} UTC"


def main(folder):
    for js in sorted(glob.glob(os.path.join(folder, "*.json"))):
        with open(js, encoding="utf-8") as f:
            rec = json.load(f)
        sky = rec.get("sky")
        png = os.path.join(folder, rec.get("files", {}).get("image", ""))
        if not sky or not os.path.exists(png):
            continue
        img = Image.open(png).convert("RGB")
        dr = ImageDraw.Draw(img)
        h = rec["height"]
        pix_per_deg = h / sky["view"]["verticalFovDeg"]
        site = sky.get("site", {})
        print(f"\n== {rec['shot']}  {site.get('label', '')}  {jd_to_utc(sky['julianDate'])}  "
              f"bakış az {sky['view']['azimuthDeg']:.1f}° yük {sky['view']['altitudeDeg']:.1f}°  "
              f"algılayıcı {rec['exposure'].get('sensor')} EV100 {rec['exposure'].get('ev100', float('nan')):.1f}")
        if rec.get("note"):
            print("   NOT:", rec["note"])
        for s in sky.get("stars", []):
            x, y = s["pixelX"], s["pixelY"]
            r = 7
            dr.ellipse([x - r, y - r, x + r, y + r], outline=(80, 200, 255))
            if s["vmag"] < 2.0:
                dr.text((x + 9, y - 6), f"V{s['vmag']:.1f}", fill=(80, 200, 255))
        for b in sky["bodies"]:
            flag = "görüntüde" if "pixelX" in b else ("ufkun altında" if b["altitudeDeg"] < 0 else "kadraj dışında")
            print(f"   {b['name']:8s} az {b['azimuthDeg']:7.2f}°  yük {b['altitudeDeg']:7.2f}°  çap {b['angularDiameterDeg'] * 60:6.2f}′  {flag}")
            if b["name"] == "Güneş" and site:
                az, alt = sun_horizon(sky["julianDate"], site["latitudeDeg"], site["longitudeDeg"])
                daz = (b["azimuthDeg"] - az + 180) % 360 - 180
                print(f"            bağımsız (NOAA): az {az:7.2f}°  yük {alt:7.2f}°   fark az {daz:+.3f}° yük {b['altitudeDeg'] - alt:+.3f}°")
            if "pixelX" in b:
                x, y = b["pixelX"], b["pixelY"]
                r = max(10, 0.5 * b["angularDiameterDeg"] * pix_per_deg + 6)
                dr.ellipse([x - r, y - r, x + r, y + r], outline=(255, 220, 0), width=2)
                dr.text((x + r + 4, y - 6), b["name"], fill=(255, 220, 0))
        print(f"   yıldız (V≤3,5) kadrajda: {len(sky.get('stars', []))}")
        out = png[:-4] + "_isaretli.png"
        img.save(out)


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "captures/gokyuzu")
