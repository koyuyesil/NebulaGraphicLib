"""Araç enkazı parçaları (Assets/Models/Araclar/Savas/enkaz_*.glb): yırtık gövde levhası, bükülmüş kafes kiriş, silindir gövde
kıymığı, kırık güneş paneli, motor bölmesi kalıntısı. Her biri ~1 m boyundadır (Lc); motor parçanın boyuyla ölçekler
(sahnede "debrisTemplate"). Yerleşim tohumlu rastgeledir: her üretimde aynı dosya çıkar. Hepsi kurgudur.

Kullanım: python -I Tools/debris_models.py
"""
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import combat_vehicles as cv  # noqa: E402
import generate_moon_assets as g  # noqa: E402


def yirtik(ust, alt, w, h, bukum, tohum, kalinlik=0.012, n=26, tirtik=0.22):
    """Kenarı düzensiz kopmuş, bir eksende bükülmüş levha (iki yüz ve kenar). ust/alt: yüz malzemeleri."""
    r = random.Random(tohum)
    m = g.Model()
    dis = []
    for i in range(n):
        a = 2 * math.pi * i / n
        # Dikdörtgen çevre (süper elips) ve kopma tırtığı
        c, s = math.cos(a), math.sin(a)
        k = (abs(c) ** 5 + abs(s) ** 5) ** (-1 / 5) * (1 - tirtik * r.random())
        dis.append((0.5 * w * c * k, 0.5 * h * s * k))
    halkalar = [[(x * f, y * f) for x, y in dis] for f in (0.0, 0.5, 1.0)]

    def yer(p, d):
        x, y = p
        z = bukum * (x * x) + 0.35 * bukum * x * y
        return (x, y, z + d)

    for yuz, mat, d in ((1, ust, 0.5 * kalinlik), (-1, alt, -0.5 * kalinlik)):
        yon = (0, 0, yuz)
        for i in range(n):
            j = (i + 1) % n
            m.tri(mat, yer((0, 0), d), yer(halkalar[1][i], d), yer(halkalar[1][j], d), outward=yon)
            a, b, c, e = (yer(q, d) for q in (halkalar[1][i], halkalar[2][i], halkalar[2][j], halkalar[1][j]))
            m.tri(mat, a, b, c, outward=yon)
            m.tri(mat, a, c, e, outward=yon)
    for i in range(n):
        p, q = dis[i], dis[(i + 1) % n]
        a, b, c, e = yer(p, 0.5 * kalinlik), yer(q, 0.5 * kalinlik), yer(q, -0.5 * kalinlik), yer(p, -0.5 * kalinlik)
        yon = (p[0] + q[0], p[1] + q[1], 0)
        m.tri(g.SILVER, a, b, c, outward=yon)
        m.tri(g.SILVER, a, c, e, outward=yon)
    return m


def panel():
    m = yirtik(cv.HULL, g.DARK, 1.0, 0.72, 0.35, 11)
    for y in (-0.18, 0.12):
        m.merge(cv.kutu(g.SILVER, (0.62, 0.035, 0.05), (0, y, -0.02)))
    m.merge(g.tube(g.DARK, (0.1, 0.1, -0.03), (0.34, 0.27, -0.16), 0.014, 6))
    m.merge(g.tube(cv.ENEMY_RED, (-0.1, -0.1, -0.03), (-0.2, -0.3, -0.2), 0.011, 6))
    return m


def kafes():
    m = g.Model()
    r = random.Random(23)

    def eksen(t):   # bükülmüş omurga
        return (t - 0.5, 0.22 * (t - 0.4) ** 2, 0.10 * math.sin(2.4 * t))

    kose = [(0.09, 0.09), (0.09, -0.09), (-0.09, -0.09), (-0.09, 0.09)]
    adim = 6
    for k, (y, z) in enumerate(kose):
        for i in range(adim):
            if i == adim - 1 and k in (1, 2):
                continue   # kopuk uç
            a, b = eksen(i / adim), eksen((i + 1) / adim)
            m.merge(g.tube(g.SILVER, (a[0], a[1] + y, a[2] + z), (b[0], b[1] + y, b[2] + z), 0.014, 6))
            y2, z2 = kose[(k + 1) % 4]
            if r.random() < 0.8:
                m.merge(g.tube(g.DARK, (a[0], a[1] + y, a[2] + z), (b[0], b[1] + y2, b[2] + z2), 0.009, 6))
    m.merge(yirtik(g.GOLD, g.GOLD, 0.34, 0.26, 1.2, 5, 0.006), g.rot_x(70), (-0.22, 0.12, 0.05))
    return m


def govde():
    m = g.Model()
    n = 9
    r = random.Random(37)
    for i in range(n):   # silindir kabuğun 130 derecelik parçası, ucu tırtıklı
        a0, a1 = math.radians(130 * i / n - 65), math.radians(130 * (i + 1) / n - 65)
        u0, u1 = 0.32 + 0.16 * r.random(), 0.32 + 0.16 * r.random()
        for mat, rad, yuz in ((cv.ARMOR, 0.42, 1), (g.DARK, 0.40, -1)):
            p = [(rad * math.sin(a), y, rad * math.cos(a) - 0.3) for a, y in ((a0, -0.42), (a1, -0.42), (a1, u1), (a0, u0))]
            yon = (yuz * math.sin(a0), 0, yuz * math.cos(a0))
            m.tri(mat, p[0], p[1], p[2], outward=yon)
            m.tri(mat, p[0], p[2], p[3], outward=yon)
    for y in (-0.36, -0.05, 0.22):
        for i in range(n):
            a0, a1 = math.radians(130 * i / n - 65), math.radians(130 * (i + 1) / n - 65)
            m.merge(g.tube(g.SILVER, (0.385 * math.sin(a0), y, 0.385 * math.cos(a0) - 0.3), (0.385 * math.sin(a1), y, 0.385 * math.cos(a1) - 0.3), 0.016, 6))
    m.merge(cv.kutu(g.DARK, (0.2, 0.16, 0.12), (0.05, 0.05, 0.0)))
    return m


def hucre():
    m = yirtik(g.SOLAR, g.WHITE, 1.0, 0.6, 0.12, 53, 0.016, 22, 0.32)
    m.merge(cv.kutu(g.SILVER, (0.7, 0.03, 0.035), (0.0, -0.2, -0.02)))
    m.merge(g.tube(g.SILVER, (0.1, -0.2, -0.02), (0.18, -0.46, -0.1), 0.02, 8))
    return m


def motor():
    m = g.Model()
    m.merge(g.lathe(g.DARK, [(0.07, 0.0), (0.09, -0.03), (0.22, -0.40), (0.20, -0.40)], 20, closed=True, crease_deg=20))
    m.merge(cv.kutu(cv.HULL, (0.42, 0.10, 0.34), (0.02, 0.06, 0), g.rot_z(9)))
    m.merge(g.tube(g.GOLD, (-0.12, 0.10, 0.02), (-0.12, 0.44, 0.06), 0.10, 14))
    m.merge(g.tube(g.SILVER, (0.10, 0.10, -0.06), (0.22, 0.42, -0.14), 0.022, 8))
    m.merge(g.tube(g.DARK, (0.05, 0.10, 0.10), (0.16, 0.30, 0.22), 0.014, 6))
    m.merge(yirtik(cv.ARMOR, g.DARK, 0.46, 0.36, 0.9, 71), g.rot_x(80), (0.14, 0.14, 0.02))
    return m


def main():
    os.makedirs(cv.OUT, exist_ok=True)
    for ad, fn in (("enkaz_panel", panel), ("enkaz_kafes", kafes), ("enkaz_govde", govde), ("enkaz_hucre", hucre), ("enkaz_motor", motor)):
        yol = os.path.join(cv.OUT, ad + ".glb")
        g.write_glb(fn(), yol, ad)
        print("yazıldı:", os.path.relpath(yol, cv.ROOT))


if __name__ == "__main__":
    main()
