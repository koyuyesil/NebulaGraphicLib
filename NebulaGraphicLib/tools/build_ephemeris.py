"""JPL DE440 efemerisinden motorun okuyacağı kesiti üretir (Engine/Physics/EphemerisKernel).

Kaynak: Park, Folkner, Williams & Boggs 2021, "The JPL Planetary and Lunar Ephemerides DE440 and DE441", AJ 161, 105.
Dosya:  https://ssd.jpl.nasa.gov/ftp/eph/planets/bsp/de440s.bsp (NASA/JPL, kamu malı, 32 MB; depoya konmaz)
Biçim:  NAIF "SPK Required Reading", tip 2 (yalnız konum, Chebyshev katsayıları); DAF ikili kabı.

Katsayılar olduğu gibi kopyalanır (double, km); yalnız istenen yıllar alınır.

Kullanım: python tools/build_ephemeris.py <de440s.bsp> [--years 1968 2040] [--out Assets/Ephemerides/de440_1968_2040.neph]

Çıktı (little endian): "NEPH0001", uint32 parça sayısı, uint32 0; parça başına
  int32 hedef, int32 merkez (NAIF), double ilk kaydın başı (TDB, J2000'den saniye), double aralık (s), uint32 kayıt sayısı,
  uint32 bileşen başına katsayı sayısı; ardından parçaların katsayıları (kayıt başına x, y, z).
"""
import argparse
import datetime
import pathlib
import struct
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
RECORD = 1024
# NAIF: 1–9 gezegen sistemi barisentrleri, 10 Güneş, 3 Dünya–Ay barisentri, 301 Ay, 399 Dünya, 199/299 Merkür/Venüs
# (uydusuz: barisentr ile aynı). Plüton (9) motorda yoktur.
WANTED = {(1, 0), (2, 0), (3, 0), (4, 0), (5, 0), (6, 0), (7, 0), (8, 0), (10, 0), (301, 3), (399, 3)}


def segments(data: bytes):
    if data[:7] != b"DAF/SPK" or data[88:96] != b"LTL-IEEE":
        sys.exit("DAF/SPK (little endian) dosyası değil")
    nd, ni = struct.unpack_from("<ii", data, 8)
    record = struct.unpack_from("<i", data, 76)[0]
    size = nd + (ni + 1) // 2
    while record:
        base = (record - 1) * RECORD
        following, _, count = struct.unpack_from("<ddd", data, base)
        for i in range(int(count)):
            at = base + 24 + i * size * 8
            target, center, frame, kind, begin, end = struct.unpack_from("<6i", data, at + nd * 8)
            yield target, center, frame, kind, begin, end
        record = int(following)


def seconds(year: int) -> float:
    return (datetime.datetime(year, 1, 1) - datetime.datetime(2000, 1, 1, 12)).total_seconds()


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("bsp", type=pathlib.Path)
    parser.add_argument("--years", nargs=2, type=int, default=[1968, 2040])
    parser.add_argument("--out", type=pathlib.Path)
    args = parser.parse_args()
    out = args.out or ROOT / "Assets" / "Ephemerides" / f"de440_{args.years[0]}_{args.years[1]}.neph"
    data = args.bsp.read_bytes()
    t0, t1 = seconds(args.years[0]), seconds(args.years[1])
    headers, bodies, found = [], [], set()
    for target, center, frame, kind, begin, end in segments(data):
        if (target, center) not in WANTED:
            continue
        if kind != 2 or frame != 1:
            sys.exit(f"{target}/{center}: beklenen tip 2 ve ICRF, bulunan {kind}, {frame}")
        first, interval, size, count = struct.unpack_from("<4d", data, (end - 4) * 8)
        size, count = int(size), int(count)
        i0 = max(0, int((t0 - first) // interval))
        i1 = min(count, int((t1 - first) // interval) + 1)
        coefficients = (size - 2) // 3
        chunk = bytearray()
        for i in range(i0, i1):
            at = (begin - 1 + i * size) * 8
            middle, radius = struct.unpack_from("<dd", data, at)
            if abs(middle - (first + (i + 0.5) * interval)) > 1e-3 or abs(radius - interval / 2) > 1e-3:
                sys.exit("kayıt aralığı beklenenden farklı")
            chunk += data[at + 16:at + size * 8]
        headers.append(struct.pack("<iiddII", target, center, first + i0 * interval, interval, i1 - i0, coefficients))
        bodies.append(bytes(chunk))
        found.add((target, center))
    if found != WANTED:
        sys.exit(f"eksik parça: {sorted(WANTED - found)}")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(b"NEPH0001" + struct.pack("<II", len(headers), 0) + b"".join(headers) + b"".join(bodies))
    print(f"{out}: {len(headers)} parça, {out.stat().st_size / 1e6:.2f} MB")


if __name__ == "__main__":
    main()
