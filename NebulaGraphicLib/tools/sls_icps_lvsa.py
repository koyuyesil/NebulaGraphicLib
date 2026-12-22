"""SLS ICPS (geçici kriyojenik itki katı) ve LVSA (fırlatma aracı kat bağdaştırıcısı) modelleri.

Önceki SLS_ICPS.glb baskı modelinden (CSA/NASA STL) geliyordu: ICPS'in dış kabuğu ile LVSA konisinin alt kısmı tek parça
ve içi boştu (sıvı oksijen tankı ve RL10B-2 lülesi yok). Gerçekte LVSA çekirdek katın tepesine bağlıdır ve çekirdek
katla birlikte atılır; ICPS'in alt kısmı ve RL10B-2 lülesi ayrılmadan sonra açıkta kalır.

Üretilenler (Assets/Models/Araclar/SLS/), ikisi de ICPS varlığının merkezine göre (yığında 71,45 m; y = yığın − 71,45):
  SLS_ICPS.glb  Orion kat bağdaştırıcısı (OSA), sıvı hidrojen tankı (5,1 m), arka kubbe, kafes, sıvı oksijen tankı,
                RL10B-2 (güç başlığı, sabit lüle, uzatılmış karbon–karbon lüle uzantısı).
  SLS_LVSA.glb  LVSA: 8,4 m tabandan 5,2 m tepeye konik kabuk (iç ve dış yüzey). Sahnede çekirdek kata menteşeli eklenti
                olarak bağlanır (tools/SceneBuilder/MissionScenes.cpp), ayrılınca onunla gider.

Ölçüler: NASA "Space Launch System Reference Guide" (2022): ICPS boyu 13,7 m, çap 5 m; LVSA taban 8,4 m, boy 8,9 m.
ULA "Delta IV Payload Planners Guide" (DCSS 5 m): LH2 tankı 5,1 m çap, LOX tankı ~3,2 m çap, kafesle asılı.
Aerojet Rocketdyne RL10B-2: lüle uzatılmış boy 4,15 m, çıkış çapı 2,15 m.
Kullanım: python -I tools/sls_icps_lvsa.py
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import generate_moon_assets as g  # noqa: E402

LH2_R = 2.55          # m: 5,1 m çap
LH2_Y0, LH2_Y1 = 1.0, 5.0
OSA_Y1 = 7.85         # Orion bağdaştırıcısının tepesi (yığında 79,3 m)
LOX_R, LOX_C, LOX_H = 1.6, -1.8, 1.2   # yarıçap, merkez, yarı yükseklik
NOZZLE_EXIT_R, NOZZLE_EXIT_Y = 1.075, -6.75
LVSA_BOTTOM_R, LVSA_BOTTOM_Y = 4.2, -6.85   # çekirdek kat tepesi (yığında 64,6 m)
LVSA_TOP_R, LVSA_TOP_Y = 2.6, 0.9

WHITE = g.WHITE
CC = g.Material("karbon_karbon", (0.09, 0.09, 0.10), 0.2, 0.7)


def shell(mat, outer, thickness, segments=48):
    """İnce kabuk: dış profil (r, y) boyunca, içte thickness kadar içeride geri dönen kapalı profil (iki yüz görünür)."""
    inner = [(max(r - thickness, 0.0), y) for r, y in reversed(outer)]
    return g.lathe(mat, outer + inner, segments, closed=True, crease_deg=60)


def ellipse_profile(r, cy, h, top_to_bottom=True, n=12, upper=True, lower=True):
    pts = []
    a0 = 0.0 if upper else math.pi / 2
    a1 = math.pi if lower else math.pi / 2
    for i in range(n + 1):
        a = a0 + (a1 - a0) * i / n
        pts.append((r * math.sin(a), cy + h * math.cos(a)))
    return pts


def icps():
    m = g.Model()
    # OSA: hafif konik kabuk (LH2 tankının üstünden Orion'a)
    m.merge(shell(WHITE, [(2.80, OSA_Y1), (2.62, LH2_Y1)], 0.04))
    # LH2 tankı: silindir + elips arka kubbe (oran 1/√2)
    depth = LH2_R / math.sqrt(2.0)
    prof = [(0.0, LH2_Y1), (LH2_R, LH2_Y1), (LH2_R, LH2_Y0)]
    for i in range(1, 13):
        a = (math.pi / 2) * i / 12
        prof.append((LH2_R * math.cos(a), LH2_Y0 - depth * math.sin(a)))
    m.merge(g.lathe(WHITE, prof, 48, closed=True, crease_deg=30))
    # LOX tankı (çok katmanlı yalıtım: altın folyo)
    m.merge(g.lathe(g.GOLD, ellipse_profile(LOX_R, LOX_C, LOX_H, n=16), 40, closed=True, crease_deg=40))
    # Kafes: LH2 kubbe kenarından LOX ekvatoruna 8 dikme
    for k in range(8):
        a = 2 * math.pi * k / 8
        b = a + math.pi / 8
        top = (2.2 * math.cos(a), LH2_Y0 - 0.6, 2.2 * math.sin(a))
        bot = (LOX_R * 0.98 * math.cos(b), LOX_C, LOX_R * 0.98 * math.sin(b))
        m.merge(g.tube(g.SILVER, top, bot, 0.045, 8))
    # Motor yapısı ve RL10B-2
    lox_bottom = LOX_C - LOX_H
    m.merge(g.prism(g.DARK, 16, 0.45, 0.35, lox_bottom - 0.25, lox_bottom + 0.05))          # itki yapısı
    m.merge(g.prism(g.DARK, 16, 0.42, 0.42, lox_bottom - 0.85, lox_bottom - 0.25))          # güç başlığı
    m.merge(g.box(g.SILVER, (0.35, 0.45, 0.30), (0.55, lox_bottom - 0.55, 0.0)))            # turbopompa
    throat_y = lox_bottom - 0.95
    fixed = [(0.16, throat_y + 0.10), (0.13, throat_y), (0.30, throat_y - 0.35), (0.62, throat_y - 1.05)]
    m.merge(shell(g.DARK, fixed, 0.025, 32))
    # Uzatılmış lüle uzantısı (çan profili, karbon–karbon): sabit lüle ağzından çıkışa
    y0 = throat_y - 1.05
    bell = []
    for i in range(9):
        t = i / 8
        r = 0.62 + (NOZZLE_EXIT_R - 0.62) * (1.0 - (1.0 - t) ** 1.6)
        bell.append((r, y0 + (NOZZLE_EXIT_Y - y0) * t))
    m.merge(shell(CC, bell, 0.02, 40))
    return m


def lvsa():
    m = g.Model()
    m.merge(shell(WHITE, [(LVSA_TOP_R, LVSA_TOP_Y), (LVSA_BOTTOM_R, LVSA_BOTTOM_Y)], 0.05, 64))
    # Kat ayrılma halkaları (koyu şerit)
    for y, r in ((LVSA_TOP_Y - 0.15, LVSA_TOP_R + 0.03), (LVSA_BOTTOM_Y + 0.15, LVSA_BOTTOM_R - 0.03)):
        m.merge(g.prism(g.DARK, 64, r + 0.01, r + 0.01, y - 0.08, y + 0.08, cap_top=False, cap_bottom=False))
    return m


def main():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    out = os.path.join(root, "Assets", "Models", "Araclar", "SLS")
    g.write_glb(icps(), os.path.join(out, "SLS_ICPS.glb"), "ICPS (RL10B-2 ile)")
    g.write_glb(lvsa(), os.path.join(out, "SLS_LVSA.glb"), "LVSA (çekirdek kat bağdaştırıcısı)")
    print("RL10B-2 lüle çıkışı y = %.2f m (yığında %.2f m), LVSA %.2f–%.2f m" % (NOZZLE_EXIT_Y, 71.45 + NOZZLE_EXIT_Y,
          71.45 + LVSA_BOTTOM_Y, 71.45 + LVSA_TOP_Y))


if __name__ == "__main__":
    main()
