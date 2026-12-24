"""ISS Muhafızı bölümlerinin istasyonları ve uyduları (Assets/Models/Araclar/Istasyonlar/).

Basitleştirilmiş, elle kurulmuş görünümlerdir; dış model kullanılmaz, dokular yordamsaldır (vehicle_textures.py). Eksenler: +Y yörünge boyunca, X yanal, Z düşey.
Birim metre, köken merkezde.

  tiangong.glb       Tiangong'un T düzeni: Tianhe çekirdek modülü (16,6 m, en geniş 4,2 m), düğümden iki yana Wentian ve Mengtian
                     (17,9 m; uçlarında büyük güneş panelleri), Shenzhou ve Tianzhou benzeri iki yanaşmış araç.
                     Ölçüler: CMSA'nın açıkladığı modül boyutları (yaklaşık; ayrıntılar temsilî).
  rus_istasyonu.glb  KONSEPT (kurgu): Rus Yörünge İstasyonu fikrinden esinlenen özgün düzen; küresel düğüm, dört modül, kafes kiriş.
  uydu_iletisim.glb, uydu_gozlem.glb, uydu_enerji.glb: kurgu uydular.
Kullanım: python -I Tools/space_stations.py
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import generate_moon_assets as g  # noqa: E402
import vehicle_textures as tex  # noqa: E402

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
OUT = os.path.join(ROOT, "Assets", "Models", "Araclar", "Istasyonlar")
I = g.IDENTITY

GREEN_BLANKET = g.Material("yesil_ortu", (0.32, 0.40, 0.30), 0.0, 0.8)
RED = g.Material("kirmizi_serit", (0.70, 0.05, 0.04), 0.0, 0.5)
BLUE = g.Material("mavi_serit", (0.05, 0.16, 0.55), 0.0, 0.5)
GOLD_CELL = g.Material("esnek_panel", (0.62, 0.42, 0.20), 0.0, 0.45)
CYAN = g.Material("isik_turkuaz", (0.2, 0.9, 1.0), 0.0, 0.4, emissive=(0.2, 0.9, 1.0), emissive_strength=4.0)
BEAM = g.Material("enerji_cekirdek", (1.0, 0.8, 0.3), 0.0, 0.4, emissive=(1.0, 0.75, 0.25), emissive_strength=6.0)

tex.apply_common(g)
tex.attach(GREEN_BLANKET, "folyo", 1.6)
tex.attach(GOLD_CELL, "panel", 1.0)


def orient(axis):
    """+Y eksenini verilen yöne çeviren dönme (yalnız ana eksenler)."""
    return {"+y": I, "-y": g.rot_x(180), "+x": g.rot_z(-90), "-x": g.rot_z(90), "+z": g.rot_x(90), "-z": g.rot_x(-90)}[axis]


def module(m, mat, r, length, axis, base, band=None, windows=True, taper=0.6):
    """Basınçlı modül: silindir, iki ucu konik, bilezikler, tutamaklar ve ışıklı lombozlar. base: başlangıç ucu."""
    k = g.Model()
    k.merge(g.lathe(mat, [(0.0, 0.0), (taper * r, 0.0), (r, 0.6 * r), (r, length - 0.6 * r), (taper * r, length), (0.0, length)], 32, closed=True, crease_deg=25))
    n = max(2, int(length / 2.6))
    for i in range(n):
        y = 0.8 * r + (length - 1.6 * r) * i / max(1, n - 1)
        k.merge(g.prism(g.PANEL, 32, r + 0.03, r + 0.03, y - 0.06, y + 0.06))
        for a in (30, 150, 270):
            t = math.radians(a)
            k.merge(g.tube(g.SILVER, (r * 1.03 * math.cos(t), y + 0.15, r * 1.03 * math.sin(t)), (r * 1.03 * math.cos(t), y + 0.9, r * 1.03 * math.sin(t)), 0.02, 6))
    if band:
        k.merge(g.prism(band, 32, r + 0.035, r + 0.035, 0.55 * length, 0.55 * length + 0.35))
    if windows:
        for i in range(max(1, n - 1)):
            y = r + (length - 2 * r) * (i + 0.5) / max(1, n - 1)
            for a in (0, 180):
                t = math.radians(a)
                k.merge(g.tube(g.WARM_WINDOW, (0.985 * r * math.cos(t), y, 0.985 * r * math.sin(t)), (1.015 * r * math.cos(t), y, 1.015 * r * math.sin(t)), 0.16, 14))
    m.merge(k, orient(axis), base)


def solar_wing(m, cell, center, span_axis, length, width, normal_tilt=0.0, bays=8):
    """Güneş kanadı: orta direk ve iki yanda bölmeli yüzeyler. span_axis: 'x' ya da 'z'."""
    k = g.Model()
    k.merge(g.tube(g.SILVER, (0, 0, 0), (length, 0, 0), 0.07, 8))
    for s in (1, -1):
        for i in range(bays):
            x = length * (i + 0.5) / bays
            k.merge(g.box(cell, (length / bays - 0.08, 0.03, 0.5 * width - 0.15), (x, 0, s * (0.25 * width + 0.05))))
    rot = g.rot_x(normal_tilt)
    if span_axis == "-x":
        rot = g.mat_mul(g.rot_y(180), rot)
    elif span_axis == "z":
        rot = g.mat_mul(g.rot_y(-90), rot)
    elif span_axis == "-z":
        rot = g.mat_mul(g.rot_y(90), rot)
    m.merge(k, rot, center)


def capsule(m, base, axis, mat, wing=2.6):
    k = g.Model()
    k.merge(g.lathe(mat, [(0, 0), (0.5, 0), (1.05, 0.9), (1.1, 2.0), (1.1, 4.6), (1.3, 5.0), (0, 5.0)], 24, closed=True, crease_deg=25))
    k.merge(g.prism(g.DARK, 24, 1.12, 1.12, 2.2, 2.35))
    for sx in (1, -1):
        k.merge(g.box(g.SOLAR, (wing, 1.0, 0.03), (sx * (1.15 + 0.5 * wing), 3.6, 0)))
    m.merge(k, orient(axis), base)


def lamps(m, points, mat):
    for p in points:
        m.merge(g.box(mat, (0.28, 0.28, 0.28), p))


def tiangong():
    m = g.Model()
    m.merge(g.prism(g.WHITE, 24, 1.4, 1.4, -1.4, 1.4))             # ön düğüm
    module(m, g.WHITE, 1.4, 5.5, "-y", (0, -1.2, 0), RED)          # Tianhe dar bölüm
    module(m, g.WHITE, 2.1, 9.5, "-y", (0, -6.4, 0), RED)          # Tianhe geniş bölüm
    module(m, g.WHITE, 2.1, 17.0, "+x", (1.3, 0, 0), RED)          # Wentian
    module(m, g.WHITE, 2.1, 17.0, "-x", (-1.3, 0, 0), RED)         # Mengtian
    capsule(m, (0, 1.3, 0), "+y", GREEN_BLANKET)                   # Shenzhou benzeri
    capsule(m, (0, -15.8, 0), "-y", g.WHITE, 3.4)                  # Tianzhou benzeri
    for sx in (1, -1):
        # Laboratuvar uçlarındaki büyük esnek paneller (~23 m)
        m.merge(g.tube(g.SILVER, (sx * 18.2, 0, 0), (sx * 20.0, 0, 0), 0.35, 12))
        solar_wing(m, GOLD_CELL, (sx * 19.6, 0, 0), "z", 23.0, 4.6, 0, 12)
        solar_wing(m, GOLD_CELL, (sx * 19.6, 0, 0), "-z", 23.0, 4.6, 0, 12)
        solar_wing(m, GOLD_CELL, (sx * 1.4, -4.4, 0), "x" if sx > 0 else "-x", 9.0, 2.8, 20, 6)
    # Robot kol
    m.merge(g.tube(g.WHITE, (0.5, -5.5, -1.6), (2.0, -4.0, -5.0), 0.16, 10))
    m.merge(g.tube(g.WHITE, (2.0, -4.0, -5.0), (5.5, -1.5, -4.0), 0.16, 10))
    lamps(m, [(0, 0, -1.7), (18.4, 0, -2.0), (-18.4, 0, -2.0)], g.LAMP_RED)
    lamps(m, [(0, -10, -2.4), (9, 0, -2.4), (-9, 0, -2.4)], g.LAMP_AMBER)
    return m


def rus_istasyonu():
    m = g.Model()
    # Küresel düğüm ve dört modül (yıldız düzeni), üstte kafes kiriş
    profile = [(2.3 * math.sin(math.pi * k / 16), -2.3 * math.cos(math.pi * k / 16)) for k in range(17)]
    m.merge(g.lathe(GREEN_BLANKET, profile, 32, closed=True, crease_deg=60))
    module(m, GREEN_BLANKET, 2.05, 13.0, "+y", (0, 1.9, 0), BLUE)
    module(m, g.PANEL, 2.05, 11.0, "-y", (0, -1.9, 0), BLUE)
    module(m, g.PANEL, 1.7, 8.0, "+x", (1.9, 0, 0), BLUE)
    module(m, GREEN_BLANKET, 1.7, 8.0, "-x", (-1.9, 0, 0), BLUE)
    capsule(m, (0, 0, 2.1), "+z", GREEN_BLANKET, 3.0)
    n = 10
    for i in range(n):   # kafes kiriş (−Z)
        z0, z1 = -2.2 - 1.6 * i, -2.2 - 1.6 * (i + 1)
        q = [(0.6, 0.6), (-0.6, 0.6), (-0.6, -0.6), (0.6, -0.6)]
        for k in range(4):
            a, b = q[k], q[(k + 1) % 4]
            m.merge(g.tube(g.SILVER, (a[0], a[1], z0), (a[0], a[1], z1), 0.05, 6))
            m.merge(g.tube(g.SILVER, (a[0], a[1], z0), (b[0], b[1], z1), 0.035, 6))
    for z in (-10.5, -17.5):
        for ax in ("x", "-x"):
            solar_wing(m, g.SOLAR, (0.6 if ax == "x" else -0.6, 0, z), ax, 17.0, 4.4, 35, 9)
    m.merge(g.dish(g.WHITE, 1.4, 0.4, 0.03, 32, 6), g.rot_x(-90), (0, 0, -18.6))
    for y in (6.0, -7.0):   # radyatörler
        m.merge(g.box(g.WHITE, (0.06, 5.0, 3.0), (2.4, y, -2.6)))
        m.merge(g.box(g.WHITE, (0.06, 5.0, 3.0), (-2.4, y, -2.6)))
    lamps(m, [(0, 15.1, 0), (10.1, 0, 0), (-10.1, 0, 0)], g.LAMP_RED)
    lamps(m, [(0, 4, 2.3), (0, -6, 2.3), (0, 10, 2.3)], CYAN)
    return m


def uydu_iletisim():
    m = g.Model()
    m.merge(g.box(g.GOLD, (2.4, 3.6, 2.4)))
    m.merge(g.box(g.PANEL, (2.5, 0.1, 2.5), (0, 1.85, 0)))
    for sx in (1, -1):
        m.merge(g.dish(g.WHITE, 1.9, 0.5, 0.03, 36, 7), g.rot_z(sx * -55), (sx * 1.9, 1.6, 0))
        m.merge(g.tube(g.SILVER, (sx * 1.2, 1.2, 0), (sx * 2.0, 1.7, 0), 0.08, 8))
        solar_wing(m, g.SOLAR, (0, -0.6, sx * 1.2), "z" if sx > 0 else "-z", 11.0, 2.6, 0, 6)
    m.merge(g.tube(g.SILVER, (0, 1.9, 0), (0, 4.6, 0), 0.05, 8))
    lamps(m, [(0, 4.7, 0)], CYAN)
    lamps(m, [(1.25, -1.6, 1.25), (-1.25, -1.6, -1.25)], g.LAMP_GREEN)
    return m


def uydu_gozlem():
    m = g.Model()
    m.merge(g.prism(g.SILVER, 8, 1.5, 1.5, -2.6, 1.0, phase_deg=22.5))
    m.merge(g.tube(g.BLACK, (0, 1.0, 0), (0, 4.4, 0), 1.25, 32, False))
    m.merge(g.prism(g.WHITE, 32, 1.28, 1.28, 1.0, 1.3))
    m.merge(g.prism(g.WHITE, 32, 1.28, 1.28, 4.2, 4.4, cap_top=False, cap_bottom=False))
    m.merge(g.dish(g.WINDOW, 1.1, 0.2, 0.02, 32, 6), I, (0, 1.4, 0))
    m.merge(g.box(g.SILVER, (2.6, 0.06, 2.6), (0, 4.9, -1.6), g.rot_x(55)))   # ağız kapağı
    for ax, sx in (("x", 1), ("-x", -1)):
        solar_wing(m, g.SOLAR, (sx * 1.5, -1.0, 0), ax, 7.5, 3.0, 0, 5)
    lamps(m, [(0, -2.7, 0)], g.LAMP_AMBER)
    lamps(m, [(1.2, 0.8, 1.2), (-1.2, 0.8, 1.2)], CYAN)
    return m


def uydu_enerji():
    m = g.Model()
    m.merge(g.prism(g.DARK, 12, 1.6, 1.6, -2.0, 2.0))
    m.merge(g.prism(BEAM, 12, 1.63, 1.63, -0.35, 0.35))
    m.merge(g.prism(BEAM, 24, 0.7, 0.7, 2.0, 2.15))
    n = 6
    for k in range(n):
        a = 360.0 * k / n
        kanat = g.Model()
        solar_wing(kanat, g.SOLAR, (1.6, 0, 0), "x", 13.0, 5.0, 90, 6)
        m.merge(kanat, g.rot_y(a), (0, 0, 0))
    r = 6.0
    for k in range(24):
        a, b = math.radians(15 * k), math.radians(15 * (k + 1))
        m.merge(g.tube(g.SILVER, (r * math.cos(a), 0, r * math.sin(a)), (r * math.cos(b), 0, r * math.sin(b)), 0.08, 8))
    lamps(m, [(0, 2.3, 1.0), (0, 2.3, -1.0), (0, -2.2, 0)], g.LAMP_AMBER)
    return m


def main():
    os.makedirs(OUT, exist_ok=True)
    for fn in (tiangong, rus_istasyonu, uydu_iletisim, uydu_gozlem, uydu_enerji):
        path = os.path.join(OUT, fn.__name__ + ".glb")
        g.write_glb(fn(), path, fn.__name__)
        print("yazıldı:", os.path.relpath(path, ROOT), os.path.getsize(path) // 1024, "KB")
    with open(os.path.join(OUT, "KAYNAK.txt"), "w", encoding="utf-8") as f:
        f.write("Bu klasördeki modeller Tools/space_stations.py ile üretilir; dış model içermez, dokular yordamsaldır (../Dokular).\n"
                "tiangong.glb gerçek istasyonun modül düzenini yaklaşık ölçülerle temsil eder. rus_istasyonu.glb kurgu konsepttir.\n"
                "Uydular kurgudur.\n")


if __name__ == "__main__":
    main()
