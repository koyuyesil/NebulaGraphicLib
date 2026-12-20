"""Artemis II kalkış yığınının Orion parçaları (SLS kalkış sahnesi, Editor/MissionPresets.cpp BuildArtemisLaunch).

Üretilenler (Assets/Models/Araclar/SLS/):
  SLS_Orion_ESM.glb  Kaplamaların altındaki Orion: mürettebat modülü (CM), modül adaptörü, Avrupa servis modülü (ESM) ve
                     katlı (Z katlama) dört güneş paneli kanadı. Köken sahnedeki "Orion" varlığının merkezi (yığında 80,3 m);
                     ısı kalkanı düzlemi +2,0 m'de (yığında 82,3 m).
  ../orion_govde.glb, ../orion_kanat_kok.glb, ../orion_kanat_panel.glb: yörüngedeki Orion gövdesi ve kanat parçaları
                     (Vehicle/Appendages ile açılır); ../orion_artemis.glb: kanatları açık tek parça (diğer bölümler).
  SLS_SAJ_1..3.glb   Servis modülü kaplamaları (spacecraft adapter jettisoned fairings): ESM'yi saran üç eş silindir kabuk
                     parçası, her biri 120°. Dış yarıçap 2,80 m, boy 4,58 m (yığında 77,72–82,30 m): CSA/NASA SLS baskı
                     modelinin (SLS_Orion.glb) kaplama bölgesinden ölçüldü. Her dosyanın kökeni panelin kütle merkezidir
                     (kabuk yayının ağırlık merkezi d = R sin α / α).

Kaynaklar: NASA "Orion Reference Guide" (2022) ölçüleri; NASA Artemis II kalkış akışı (kaplamalar T+3:13, LAS T+3:30).
Kullanım: python -I tools/orion_launch_parts.py
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import generate_moon_assets as g  # noqa: E402

# Yığın ölçüleri (Orion varlığının merkezine göre, m)
HEAT_SHIELD_Y = 2.0                   # 82,3 − 80,3
FAIRING_Y0, FAIRING_Y1 = -2.58, 2.0   # 77,72 – 82,30
FAIRING_R_OUT, FAIRING_R_IN = 2.80, 2.74
PANEL_HALF_ANGLE = math.radians(59.8)  # 120° − 0,4° derz
PANEL_CENTERS_DEG = (90.0, 210.0, 330.0)


def panel_centroid_radius():
    r = 0.5 * (FAIRING_R_OUT + FAIRING_R_IN)
    return r * math.sin(PANEL_HALF_ANGLE) / PANEL_HALF_ANGLE


# Güneş paneli kanatları (Avrupa servis modülü): dört kanat X düzeninde (45° + 90°k), her biri kök kolu (0,7 m) ve üç panel
# (2,2 × 2,0 m). Kanat parçaları kanonik çerçevede: +X kanat boyunca, +Y panel normali, +Z menteşe ekseni; köken menteşe.
# Sahnede Vehicle/Appendages zinciri: kök (Orion'a bağlı) → panel 2 → panel 3. Kök menteşesi ESM yüzeyinde (r = 2,10 m,
# ısı kalkanının 1,0 m altı); katlıyken kök −90° (kanat −Y boyunca ESM'ye yatık), paneller Z katlama (±180°).
WING_ROOT_R, WING_ROOT_Y = 2.10, -1.0
WING_AZ_DEG = (45.0, 135.0, 225.0, 315.0)
BOOM, PANEL_L, PANEL_W, GAP, FOLD = 0.7, 2.2, 2.0, 0.05, 0.025
LINK1_HINGE = (BOOM + PANEL_L + 0.5 * GAP, FOLD, 0.0)      # panel 2 menteşesi, kök çerçevesinde
LINK2_HINGE = (0.5 * GAP + PANEL_L + 0.5 * GAP, -FOLD, 0.0)  # panel 3 menteşesi, panel 2 çerçevesinde
STOWED = (-90.0, 180.0, -180.0)


def panel_box(m, x0):
    c = (x0 + 0.5 * PANEL_L, 0.0, 0.0)
    m.merge(g.box(g.SOLAR, (PANEL_L, 0.03, PANEL_W), c))
    for z in (-0.5 * PANEL_W, 0.5 * PANEL_W):
        m.merge(g.box(g.SILVER, (PANEL_L + 0.04, 0.045, 0.05), (c[0], 0.0, z)))


def wing_root():
    m = g.Model()
    m.merge(g.tube(g.SILVER, (0, 0, 0), (BOOM, 0, 0), 0.06, 8))
    m.merge(g.box(g.DARK, (0.16, 0.16, 0.3), (0.05, 0, 0)))   # menteşe ve döndürme mekanizması (SADM)
    panel_box(m, BOOM)
    return m


def wing_panel():
    m = g.Model()
    panel_box(m, 0.5 * GAP)
    return m


def wing_poses(az_deg, angles):
    """İleri kinematik (motordaki Appendages ile aynı): her parçanın (dönüş, menteşe konumu), Orion gövde ekseninde."""
    mount = g.rot_y(-az_deg)
    a = math.radians(az_deg)
    root = (WING_ROOT_R * math.cos(a), WING_ROOT_Y, WING_ROOT_R * math.sin(a))
    r1 = g.mat_mul(mount, g.rot_z(angles[0]))
    p2 = g.add(root, g.apply(r1, LINK1_HINGE))
    r2 = g.mat_mul(r1, g.rot_z(angles[1]))
    p3 = g.add(p2, g.apply(r2, LINK2_HINGE))
    r3 = g.mat_mul(r2, g.rot_z(angles[2]))
    return [(r1, root), (r2, p2), (r3, p3)]


def add_wings(body, angles):
    parts = (wing_root(), wing_panel(), wing_panel())
    for az in WING_AZ_DEG:
        for part, (r, t) in zip(parts, wing_poses(az, angles)):
            body.merge(part, r, t)


def orion_body():
    """generate_moon_assets.orion() ile aynı gövde (CM, adaptör, ESM, motor), kanatlar hariç."""
    m = g.Model()
    base_r, top_r = 2.51, 0.95
    cone_h = (base_r - top_r) / math.tan(math.radians(32.5))
    m.merge(g.lathe(g.SILVER, [(0.0, 0.0), (base_r, 0.0), (base_r, 0.12), (top_r, 0.12 + cone_h), (0.0, 0.12 + cone_h)], 48, closed=True, crease_deg=30))
    top = 0.12 + cone_h
    m.merge(g.tube(g.PANEL, (0, top, 0), (0, top + 0.45, 0), 0.62, 32))
    m.merge(g.tube(g.DARK, (0, top + 0.45, 0), (0, top + 0.55, 0), 0.72, 32))
    lean = 32.5
    for k in range(4):
        ang = math.radians(25 + 90 * k)
        y = 1.2
        r = base_r - (y - 0.12) * math.tan(math.radians(lean)) + 0.012
        c = (r * math.cos(ang), y, r * math.sin(ang))
        m.merge(g.box(g.WINDOW, (0.32, 0.30, 0.02), c, g.mat_mul(g.rot_y(-math.degrees(ang) - 90), g.rot_x(-(90 - lean)))))
    m.merge(g.tube(g.DARK, (0, -0.12, 0), (0, 0.0, 0), 2.53, 48))
    m.merge(g.prism(g.WHITE, 32, 2.05, 2.45, -0.95, -0.12))
    m.merge(g.prism(g.PANEL, 32, 2.05, 2.05, -4.2, -0.95))
    m.merge(g.prism(g.GOLD, 32, 2.07, 2.07, -3.0, -2.2))
    for k in range(8):
        ang = math.radians(22.5 + 45 * k)
        c = (2.08 * math.cos(ang), -1.7, 2.08 * math.sin(ang))
        m.merge(g.box(g.WHITE, (0.9, 1.1, 0.03), c, g.rot_y(-math.degrees(ang) - 90)))
    m.merge(g.prism(g.DARK, 32, 1.6, 1.6, -4.35, -4.2))
    m.merge(g.lathe(g.DARK, [(0.22, -4.35), (0.26, -4.38), (0.62, -5.6), (0.58, -5.6)], 32, closed=True, crease_deg=20))
    for k in range(8):
        ang = math.radians(45 * k)
        b = (1.35 * math.cos(ang), -4.35, 1.35 * math.sin(ang))
        m.merge(g.cone(g.DARK, b, g.add(b, (0, -0.35, 0)), 0.06, 0.13, 10))
    return m


def orion_stowed():
    """Kalkış yığınındaki Orion: gövde + katlı kanatlar; köken yığındaki varlık merkezi (ısı kalkanı +2,0 m)."""
    body = orion_body()
    add_wings(body, STOWED)
    out = g.Model()
    out.merge(body, g.IDENTITY, (0.0, HEAT_SHIELD_Y, 0.0))
    return out


def fairing_panel(center_deg, segments=24):
    """Silindir kabuk parçası; köken panelin kütle merkezi."""
    m = g.Model()
    phi = math.radians(center_deg)
    d = panel_centroid_radius()
    yc = 0.5 * (FAIRING_Y0 + FAIRING_Y1)
    origin = (d * math.cos(phi), yc, d * math.sin(phi))

    def p(r, th, y):
        return g.sub((r * math.cos(th), y, r * math.sin(th)), origin)

    ths = [phi - PANEL_HALF_ANGLE + 2 * PANEL_HALF_ANGLE * i / segments for i in range(segments + 1)]
    for i in range(segments):
        a, b = ths[i], ths[i + 1]
        mid = 0.5 * (a + b)
        out_n = (math.cos(mid), 0.0, math.sin(mid))
        in_n = g.mul(out_n, -1.0)
        m.poly(g.WHITE, [p(FAIRING_R_OUT, a, FAIRING_Y0), p(FAIRING_R_OUT, b, FAIRING_Y0), p(FAIRING_R_OUT, b, FAIRING_Y1), p(FAIRING_R_OUT, a, FAIRING_Y1)], out_n)
        m.poly(g.PANEL, [p(FAIRING_R_IN, a, FAIRING_Y0), p(FAIRING_R_IN, a, FAIRING_Y1), p(FAIRING_R_IN, b, FAIRING_Y1), p(FAIRING_R_IN, b, FAIRING_Y0)], in_n)
        for y, n in ((FAIRING_Y0, (0, -1, 0)), (FAIRING_Y1, (0, 1, 0))):
            m.poly(g.WHITE, [p(FAIRING_R_IN, a, y), p(FAIRING_R_OUT, a, y), p(FAIRING_R_OUT, b, y), p(FAIRING_R_IN, b, y)], n)
    for th, sgn in ((ths[0], -1.0), (ths[-1], 1.0)):
        n = (-math.sin(th) * sgn, 0.0, math.cos(th) * sgn)
        m.poly(g.WHITE, [p(FAIRING_R_IN, th, FAIRING_Y0), p(FAIRING_R_OUT, th, FAIRING_Y0), p(FAIRING_R_OUT, th, FAIRING_Y1), p(FAIRING_R_IN, th, FAIRING_Y1)], n)
    # Ayırma çizgisi: alt kenarda koyu kuşak (pirotekniğin yarık hattı)
    for i in range(segments):
        a, b = ths[i], ths[i + 1]
        mid = 0.5 * (a + b)
        out_n = (math.cos(mid), 0.0, math.sin(mid))
        r = FAIRING_R_OUT + 0.004
        m.poly(g.DARK, [p(r, a, FAIRING_Y0), p(r, b, FAIRING_Y0), p(r, b, FAIRING_Y0 + 0.12), p(r, a, FAIRING_Y0 + 0.12)], out_n)
    return m


def main():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    out = os.path.join(root, "Assets", "Models", "Araclar", "SLS")
    g.write_glb(orion_stowed(), os.path.join(out, "SLS_Orion_ESM.glb"), "Orion (kalkış, kanatlar katlı)")
    craft = os.path.join(root, "Assets", "Models", "Araclar")
    g.write_glb(orion_body(), os.path.join(craft, "orion_govde.glb"), "Orion gövdesi (kanatsız)")
    g.write_glb(wing_root(), os.path.join(craft, "orion_kanat_kok.glb"), "Orion kanadı: kök ve 1. panel")
    g.write_glb(wing_panel(), os.path.join(craft, "orion_kanat_panel.glb"), "Orion kanadı: panel")
    deployed = orion_body()
    add_wings(deployed, (0.0, 0.0, 0.0))
    g.write_glb(deployed, os.path.join(craft, "orion_artemis.glb"), "Orion (Artemis)")
    for i, c in enumerate(PANEL_CENTERS_DEG):
        g.write_glb(fairing_panel(c), os.path.join(out, "SLS_SAJ_%d.glb" % (i + 1)), "Servis modülü kaplaması %d" % (i + 1))
    print("kütle merkezi yarıçapı d = %.4f m, yükseklik %.3f m" % (panel_centroid_radius(), 0.5 * (FAIRING_Y0 + FAIRING_Y1)))


if __name__ == "__main__":
    main()
