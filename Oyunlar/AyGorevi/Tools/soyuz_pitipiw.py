"""Kırık panelli Soyuz ("PITIPITIPIW PIW PIW"): Artemis II yörünge bölümündeki şaka konuğu (Assets/Models/Araclar/soyuz_kirik.glb).

Ölçüler Soyuz MS (RSC Energia / NASA): toplam boy ~7,48 m, en büyük çap 2,72 m, kanat açıklığı ~10,7 m. Bölümler: yörünge
modülü (BO, ~2,26 m çaplı küremsi, önde kenetlenme sondası), iniş modülü (SA, 2,17 m çap, 2,24 m boy, "far" biçimi), alet-
itki modülü (PAO, 2,26 m boy, 2,72 m etek). Görsel model: ayrıntı düzeyi yaklaşık, ölçüler gerçek.
Şaka: −X kanadı kökünden 35° eğik, bir panel eksik, uç panel tek köşesinden sarkıyor; bir anten bükük.
Eksen: +Y burun (yörünge modülü), köken PAO–SA ekleminin 1 m altı.
Kullanım: python -I Tools/soyuz_pitipiw.py
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import generate_moon_assets as g  # noqa: E402

GREEN = g.Material("soyuz_yesil", (0.42, 0.47, 0.38), 0.0, 0.8)       # ısı yalıtım örtüsü (yeşilimsi)
GREEN_DARK = g.Material("soyuz_koyu", (0.24, 0.27, 0.22), 0.0, 0.85)
SOLAR = g.SOLAR
SILVER = g.SILVER
DARK = g.DARK
WHITE = g.WHITE


def soyuz():
    m = g.Model()
    # PAO: silindir + etek (2,2 → 2,72 m), altında motor bölmesi
    m.merge(g.prism(GREEN, 32, 1.36, 1.10, -2.26, -1.2))
    m.merge(g.prism(WHITE, 32, 1.10, 1.10, -1.2, 0.0))
    m.merge(g.prism(DARK, 32, 1.0, 1.36, -2.45, -2.26))
    m.merge(g.lathe(DARK, [(0.15, -2.45), (0.2, -2.5), (0.42, -2.95), (0.38, -2.95)], 20, closed=True, crease_deg=20))
    # SA: far biçimi (2,17 m çap, 2,24 m boy)
    m.merge(g.lathe(GREEN_DARK, [(0.0, 0.0), (1.05, 0.0), (1.085, 0.25), (0.95, 1.3), (0.62, 2.1), (0.4, 2.24), (0.0, 2.24)], 32, closed=True, crease_deg=40))
    # BO: küremsi yörünge modülü (çap ~2,26 m) ve kenetlenme sondası
    prof = [(0.0, 2.24)]
    for i in range(1, 12):
        a = math.pi * i / 12.0
        prof.append((1.13 * math.sin(a), 2.24 + 1.13 * (1.0 - math.cos(a)) * 1.15))
    prof.append((0.0, 2.24 + 2.26 * 1.15))
    m.merge(g.lathe(GREEN, prof, 32, closed=True, crease_deg=50))
    top = 2.24 + 2.26 * 1.15
    m.merge(g.tube(SILVER, (0, top - 0.05, 0), (0, top + 0.5, 0), 0.08, 10))
    m.merge(g.cone(SILVER, (0, top + 0.5, 0), (0, top + 0.65, 0), 0.08, 0.02, 10))
    # Kurs antenleri: biri düz, biri bükük
    m.merge(g.tube(SILVER, (0.6, top - 0.6, 0.6), (1.4, top - 0.2, 1.4), 0.02, 6))
    m.merge(g.tube(SILVER, (-0.6, top - 0.6, 0.6), (-1.0, top - 0.3, 1.0), 0.02, 6))
    m.merge(g.tube(SILVER, (-1.0, top - 0.3, 1.0), (-1.1, top - 0.9, 1.6), 0.02, 6))   # bükük uç
    # Güneş paneli kanatları: PAO'nun ortasından ±X, dört panel (1,0 × 1,3 m) ve kök kolu
    y = -0.7
    for side in (1.0, -1.0):
        root = (side * 1.12, y, 0.0)
        m.merge(g.tube(SILVER, root, (side * 1.55, y, 0.0), 0.04, 8))
        if side > 0:
            for i in range(4):
                c = (side * (1.55 + 0.55 + 1.05 * i), y, 0.0)
                m.merge(g.box(SOLAR, (1.0, 0.02, 1.3), c))
                m.merge(g.box(SILVER, (1.02, 0.03, 0.03), (c[0], y, 0.66)))
                m.merge(g.box(SILVER, (1.02, 0.03, 0.03), (c[0], y, -0.66)))
        else:
            # Kırık kanat: kökten 35° aşağı eğik; 2. panel yok, 3. panel çatlak (iki parça), uç panel tek köşesinden sarkık
            bend = g.rot_z(35.0)
            def place(local_center, size, mat, extra=g.IDENTITY):
                c = g.add((side * 1.55, y, 0.0), g.apply(bend, local_center))
                m.merge(g.box(mat, size, c, g.mat_mul(bend, extra)))
            place((-0.55, 0.0, 0.0), (1.0, 0.02, 1.3), SOLAR)
            place((-0.55, 0.0, 0.66), (1.02, 0.03, 0.03), SILVER)
            place((-1.1, 0.0, 0.0), (0.03, 0.03, 1.3), SILVER)                        # boş çerçeve (eksik panel)
            place((-2.15, 0.0, 0.0), (0.03, 0.03, 1.3), SILVER)
            place((-1.62, 0.0, 0.66), (1.05, 0.03, 0.03), SILVER)
            place((-2.65, 0.0, 0.32), (1.0, 0.02, 0.62), SOLAR, g.rot_x(8.0))          # çatlak panelin yarısı
            place((-2.65, -0.06, -0.34), (1.0, 0.02, 0.6), SOLAR, g.rot_x(-14.0))      # öbür yarısı
            hinge = g.add((side * 1.55, y, 0.0), g.apply(bend, (-3.15, 0.0, -0.65)))
            dangle = g.mat_mul(bend, g.rot_x(70.0))
            m.merge(g.box(SOLAR, (1.0, 0.02, 1.3), g.add(hinge, g.apply(dangle, (-0.5, 0.0, 0.65))), dangle))
    return m


def main():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    g.write_glb(soyuz(), os.path.join(root, "Assets", "Models", "Araclar", "soyuz_kirik.glb"), "PITIPITIPIW PIW PIW (kırık panelli Soyuz)")


if __name__ == "__main__":
    main()
