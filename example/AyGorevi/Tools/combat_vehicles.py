"""ISS savunma bölümünün kurgu araçları (Assets/Models/Araclar/Savas/). Hepsi kurgudur, gerçek bir araca dayanmaz.

Eksenler motorun araç kuralıyla aynı (Engine/Control/VehicleControl.h): +Y burun (ana motorun itki yönü, silahların atış
ekseni), +X sağ, +Z geri (alt yüz). Köken kütle merkezi. Birim metre.

  muhafiz.glb       "Muhafız" devriye aracı (oyuncu): sekizgen gövde 2,1 m çap × 5,9 m, burunda lazer aynası (0,2 m),
                    üstte kinetik top, yanlarda iki önleyici kovanı (2'şer tüp), altta ağ atıcı, ±X'te iki radyatör kanadı
                    (her biri 3,0 × 1,6 m, iki yüz: toplam ışınım alanı ~19 m² — lazerin ısıl modelindeki A ile aynı).
  avci_uydu.glb     "Avcı" düşman uydusu: 1,6 × 2,0 × 1,6 m kutu gövde (altın ısıl örtü), burunda top, tek eksenli iki güneş
                    paneli, algılayıcı çanağı, kırmızı tanıtım şeritleri.
  kamikaze_dron.glb Kamikaze dron: 0,7 m çaplı, 1,7 m boylu silindir, harp başlığı burun konisi, dört kanatçık (anten), motor.

  refakatci.glb     Dost refakatçi dron: yassı gövde, iki kısa kanat, burunda top, mavi ışıklar.
  akinci.glb        "Akıncı": oyuncuya saldıran hızlı araç, ince gövde, öne eğik dört kanat.
  bombardiman.glb   "Bombardıman": geniş gövde, iki plazma kovanı, zırh plakaları.
  karistirici.glb   "Karıştırıcı": çevresinde anten halkası ve çanaklar.
  kruvazor.glb      "Kruvazör": komuta gemisi, ~26 m boy, köprü, iki yan gövde, dört motor.
  tiangong.glb, rus_istasyonu.glb, uydu_*.glb: istasyon ve uydu modelleri (space_stations.py).

Silah ağızları (WeaponSpec::mount) ve isabet kutuları (HitBox) bu ölçülere göre Tools/SceneBuilder/MissionScenes.cpp'de (IssSavunma) verilir.
Kullanım: python -I Tools/combat_vehicles.py
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import generate_moon_assets as g  # noqa: E402
import vehicle_textures as tex  # noqa: E402

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
OUT = os.path.join(ROOT, "Assets", "Models", "Araclar", "Savas")

# Boya yalıtkandır (metallik 0); metaller tam metaldir ve rengini F0'dan alır (glTF 2.0 Ek B: ara metallik değeri fiziksel değildir).
HULL = g.Material("muhafiz_govde", (0.66, 0.68, 0.71), 0.0, 0.62)
ARMOR = g.Material("muhafiz_zirh", (0.25, 0.28, 0.33), 0.0, 0.55)
STRIPE = g.Material("muhafiz_serit", (0.95, 0.55, 0.10), 0.0, 0.5)
RADIATOR = g.Material("radyator", (0.93, 0.94, 0.95), 0.0, 0.35)
MIRROR = g.Material("lazer_aynasi", (0.95, 0.85, 0.55), 1.0, 0.05)
ENEMY_RED = g.Material("dusman_kirmizi", (0.66, 0.09, 0.06), 0.0, 0.5)
WARHEAD = g.Material("harp_basligi", (0.55, 0.52, 0.45), 0.6, 0.4)


FRIEND_BLUE = g.Material("dost_mavi", (0.10, 0.35, 0.80), 0.1, 0.45)
BLUE_LAMP = g.Material("isik_mavi", (0.2, 0.6, 1.0), 0.0, 0.4, emissive=(0.2, 0.6, 1.0), emissive_strength=4.0)
CYAN_STRIP = g.Material("kokpit_serit", (0.15, 0.7, 0.9), 0.0, 0.4, emissive=(0.15, 0.7, 0.9), emissive_strength=1.2)
SCREEN = g.Material("kokpit_ekran", (0.02, 0.05, 0.07), 0.0, 0.2, emissive=(0.05, 0.22, 0.30), emissive_strength=0.5)
PLASMA = g.Material("plazma_agiz", (0.9, 0.2, 0.7), 0.0, 0.4, emissive=(1.0, 0.25, 0.8), emissive_strength=4.0)
VIOLET = g.Material("isik_mor", (0.5, 0.2, 1.0), 0.0, 0.4, emissive=(0.5, 0.2, 1.0), emissive_strength=3.5)


tex.apply_common(g)
for _mat, _set, _size in ((HULL, "panel", 2.0), (ARMOR, "panel", 1.4), (ENEMY_RED, "panel", 1.6), (FRIEND_BLUE, "panel", 1.0), (STRIPE, "metal", 0.5),
                          (RADIATOR, "panel", 1.6), (WARHEAD, "metal", 0.5)):
    tex.attach(_mat, _set, _size)


def kutu(mat, size, center=(0, 0, 0), m=g.IDENTITY):
    """Kutu: ince şerit ve lambalar düz, gövde parçaları pahlı."""
    return g.box(mat, size, center, m) if min(size) < 0.06 else g.chamfer_box(mat, size, center, m)


def zirh(m, mat, sides, r_bottom, r_top, y0, y1, rows, phase_deg=0.0, skip=()):
    """Gövde yüzlerine aralıklı, pahlı zırh levhaları (kalınlık 3,5 cm). skip: (yüz, sıra) boş bırakılır."""
    half = math.pi / sides
    slope = math.atan2((r_top - r_bottom) * math.cos(half), y1 - y0)
    for f in range(sides):
        a = math.radians(phase_deg) + 2 * half * (f + 0.5)
        for k in range(rows):
            if (f, k) in skip:
                continue
            c = (k + 0.5) / rows
            r = r_bottom + (r_top - r_bottom) * c
            size = (2 * r * math.sin(half) * 0.84, (y1 - y0) / rows - 0.07, 0.035)
            rot = g.mat_mul(g.rot_y(90 - math.degrees(a)), g.rot_x(math.degrees(slope)))
            ap = r * math.cos(half) + 0.012
            m.merge(g.chamfer_box(mat, size, (ap * math.cos(a), y0 + (y1 - y0) * c, ap * math.sin(a)), rot, 0.012))


def octagon_body(m, r, y0, y1, mat):
    m.merge(g.prism(mat, 8, r, r, y0, y1, phase_deg=22.5))


def rcs_quad(m, center, outward):
    """Dört nozullu RCS kümesi: kutu gövde ve dört küçük nozul (öteleme ve dönme)."""
    m.merge(kutu(g.DARK, (0.22, 0.22, 0.22), center))
    for d in ((0, 1, 0), (0, -1, 0)):
        p = g.add(center, g.mul(d, 0.11))
        m.merge(g.cone(g.DARK, p, g.add(p, g.mul(d, 0.10)), 0.025, 0.05, 8))
    side = g.norm(g.cross(outward, (0, 1, 0)))
    for s in (1, -1):
        p = g.add(center, g.mul(side, 0.11 * s))
        m.merge(g.cone(g.DARK, p, g.add(p, g.mul(side, 0.10 * s)), 0.025, 0.05, 8))
    p = g.add(center, g.mul(outward, 0.11))
    m.merge(g.cone(g.DARK, p, g.add(p, g.mul(outward, 0.10)), 0.025, 0.05, 8))


def muhafiz():
    m = g.Model()
    r = 1.05
    # Gövde: sekizgen kesit, aşağıda motor bölmesi, yukarıda burun konisi
    octagon_body(m, r, -2.6, 2.4, ARMOR)
    m.merge(g.prism(HULL, 8, r, 0.45, 2.4, 3.15, phase_deg=22.5))
    m.merge(g.prism(g.DARK, 8, 0.85, r, -3.0, -2.6, phase_deg=22.5))
    zirh(m, HULL, 8, r, r, -1.66, 1.56, 3, 22.5)
    zirh(m, ARMOR, 8, r, r, -2.58, -1.94, 1, 22.5)
    zirh(m, ARMOR, 8, r, 0.45, 2.44, 3.1, 1, 22.5)
    # Turuncu tanıtım şeritleri
    for y in (-1.9, 1.6):
        m.merge(g.prism(STRIPE, 8, r + 0.01, r + 0.01, y, y + 0.18, phase_deg=22.5))
    # Ana motor çanı
    m.merge(g.lathe(g.DARK, [(0.18, -3.0), (0.22, -3.05), (0.55, -3.95), (0.51, -3.95)], 32, closed=True, crease_deg=20))
    # Lazer aynası (burun): çanak + koruma halkası
    mir = g.dish(MIRROR, 0.24, 0.05, 0.02, 32, 6)
    m.merge(mir, g.IDENTITY, (0, 3.18, 0))
    m.merge(g.tube(g.DARK, (0, 3.12, 0), (0, 3.3, 0), 0.28, 24))
    # Kinetik top (üst, −Z yüzü): kundak, namlu, namlu freni
    m.merge(kutu(g.DARK, (0.36, 1.0, 0.30), (0, 1.9, -1.15)))
    m.merge(g.tube(g.DARK, (0, 2.4, -1.15), (0, 3.45, -1.15), 0.055, 12))
    m.merge(g.tube(g.DARK, (0, 3.3, -1.15), (0, 3.5, -1.15), 0.085, 12))
    # Önleyici kovanları (±X): iki tüp, ağızlar +Y'de
    for sx in (1, -1):
        cx = sx * 1.35
        m.merge(kutu(HULL, (0.42, 1.6, 0.62), (cx, 0.9, 0)))
        for dz in (-0.15, 0.15):
            m.merge(g.tube(g.DARK, (cx, 1.7, dz), (cx, 1.74, dz), 0.12, 16))
            m.merge(g.tube(STRIPE, (cx, 1.71, dz), (cx, 1.75, dz), 0.07, 12))
    # Ağ atıcı (alt, +Z yüzü): silindir kapsül
    m.merge(g.tube(g.PANEL, (0, 0.8, 1.2), (0, 2.25, 1.2), 0.22, 20))
    m.merge(g.tube(STRIPE, (0, 2.2, 1.2), (0, 2.28, 1.2), 0.23, 20))
    # Radyatör kanatları (±X): kol ve iki yüzlü beyaz panel
    for sx in (1, -1):
        root = (sx * r, -0.6, 0)
        m.merge(g.tube(g.SILVER, root, (sx * 1.15, -0.6, 0), 0.05, 8))
        m.merge(kutu(RADIATOR, (3.0, 1.6, 0.04), (sx * 2.65, -0.6, 0)))
        m.merge(kutu(g.SILVER, (3.04, 0.04, 0.06), (sx * 2.65, 0.2, 0)))
        m.merge(kutu(g.SILVER, (3.04, 0.04, 0.06), (sx * 2.65, -1.4, 0)))
    # RCS kümeleri: dört köşede, önde ve arkada
    for y in (2.0, -2.2):
        for ang in (45, 135, 225, 315):
            a = math.radians(ang)
            out = (math.cos(a), 0.0, math.sin(a))
            rcs_quad(m, (out[0] * (r + 0.05), y, out[2] * (r + 0.05)), out)
    kokpit(m)
    # Gövde ışık şeritleri
    for a in (45, 135, 225, 315):
        t = math.radians(a)
        m.merge(kutu(BLUE_LAMP, (0.05, 2.6, 0.05), (1.0 * math.cos(t), -0.2, 1.0 * math.sin(t))))
    # Yan motor yuvaları (kurgu sürücü): gövdenin iki yanında, ana motorla birlikte yanar
    for sx in (1, -1):
        m.merge(g.prism(HULL, 12, 0.26, 0.30, -3.0, -1.2), g.IDENTITY, (sx * 1.32, 0, 0))
        m.merge(g.prism(STRIPE, 12, 0.31, 0.31, -1.5, -1.38), g.IDENTITY, (sx * 1.32, 0, 0))
        m.merge(g.lathe(g.DARK, [(0.14, -3.0), (0.16, -3.03), (0.28, -3.5), (0.25, -3.5)], 24, closed=True, crease_deg=20), g.IDENTITY, (sx * 1.32, 0, 0))
        m.merge(kutu(g.DARK, (0.4, 0.8, 0.12), (sx * 1.1, -2.0, 0)))
    # Seyir lambaları
    m.merge(kutu(g.LAMP_RED, (0.06, 0.06, 0.06), (-4.17, -0.6, 0)))
    m.merge(kutu(g.LAMP_GREEN, (0.06, 0.06, 0.06), (4.17, -0.6, 0)))
    return m


def kokpit(m):
    """Kokpit: burnun altında (+Z), göz (0; 2,7; 0,95), bakış +Y, üst −Z. Gösterge paneli gözün altında (+Z), 0,75-1,0 m
    önde; tavan çubukları ve yan konsollar görüş alanının kenarında (60° düşey görüş açısına göre)."""
    ey, ez = 2.7, 0.95
    # Gösterge paneli: göze eğik levha, üstünde kapak ve dört ekran çerçevesi
    m.merge(kutu(g.DARK, (1.9, 0.05, 0.36), (0, ey + 0.86, ez + 0.46), g.rot_x(-32)))
    m.merge(kutu(g.BLACK, (1.96, 0.30, 0.03), (0, ey + 0.88, ez + 0.285), g.rot_x(6)))
    m.merge(kutu(CYAN_STRIP, (1.7, 0.012, 0.010), (0, ey + 0.735, ez + 0.300)))
    for i, x in enumerate((-0.66, -0.22, 0.22, 0.66)):
        m.merge(kutu(SCREEN, (0.36, 0.012, 0.18), (x, ey + 0.825, ez + 0.43), g.rot_x(-32)))
        for k in range(4):
            m.merge(kutu((g.LAMP_GREEN, g.LAMP_AMBER, g.LAMP_GREEN, g.LAMP_RED)[(i + k) % 4], (0.022, 0.012, 0.012), (x - 0.12 + 0.08 * k, ey + 0.90, ez + 0.555)))
    # Yan konsollar
    for sx in (1, -1):
        m.merge(kutu(g.DARK, (0.16, 0.9, 0.30), (sx * 0.86, ey + 0.35, ez + 0.44)))
        m.merge(kutu(CYAN_STRIP, (0.012, 0.8, 0.012), (sx * 0.775, ey + 0.35, ez + 0.30)))
        for k in range(6):
            m.merge(kutu((g.LAMP_AMBER, g.LAMP_GREEN)[k % 2], (0.03, 0.03, 0.012), (sx * 0.86, ey + 0.05 + 0.11 * k, ez + 0.285)))
        # Tavan çubukları: panel köşesinden yukarı ve geriye
        m.merge(g.tube(HULL, (sx * 0.95, ey + 0.95, ez + 0.32), (sx * 0.62, ey + 0.80, ez - 0.52), 0.032, 10))
        m.merge(g.tube(HULL, (sx * 0.62, ey + 0.80, ez - 0.52), (sx * 0.50, ey - 0.45, ez - 0.55), 0.032, 10))
        m.merge(g.tube(HULL, (sx * 0.95, ey + 0.95, ez + 0.32), (sx * 0.95, ey - 0.45, ez + 0.32), 0.032, 10))
    m.merge(g.tube(HULL, (-0.62, ey + 0.80, ez - 0.52), (0.62, ey + 0.80, ez - 0.52), 0.032, 10))
    m.merge(kutu(CYAN_STRIP, (0.9, 0.012, 0.010), (0, ey + 0.76, ez - 0.50)))
    # Alt tekne ve arka perde (dış görünüş)
    m.merge(kutu(HULL, (1.9, 1.45, 0.06), (0, ey + 0.23, ez + 0.66)))
    m.merge(kutu(HULL, (1.9, 0.06, 1.1), (0, ey - 0.50, ez + 0.12)))


def motor(m, x, z, y, r):
    m.merge(g.lathe(g.DARK, [(0.45 * r, y), (0.5 * r, y - 0.1 * r), (r, y - 1.5 * r), (0.9 * r, y - 1.5 * r)], 24, closed=True, crease_deg=20), g.IDENTITY, (x, 0, z))


def refakatci():
    m = g.Model()
    m.merge(g.prism(g.WHITE, 8, 0.36, 0.24, -0.6, 0.7, phase_deg=22.5))
    m.merge(g.prism(FRIEND_BLUE, 8, 0.375, 0.365, -0.2, -0.05, phase_deg=22.5))
    m.merge(g.prism(g.DARK, 8, 0.24, 0.08, 0.7, 0.95, phase_deg=22.5))
    m.merge(g.tube(g.DARK, (0, 0.7, -0.26), (0, 1.15, -0.26), 0.035, 10))
    for sx in (1, -1):
        m.merge(kutu(g.PANEL, (0.8, 0.5, 0.04), (sx * 0.7, -0.15, 0), g.rot_z(sx * -18)))
        m.merge(kutu(BLUE_LAMP, (0.05, 0.4, 0.05), (sx * 1.09, -0.28, 0)))
    m.merge(kutu(BLUE_LAMP, (0.16, 0.05, 0.03), (0, 0.72, 0.21)))
    motor(m, 0, 0, -0.6, 0.22)
    return m


def akinci():
    m = g.Model()
    m.merge(g.prism(g.DARK, 6, 0.55, 0.42, -1.6, 0.8))
    zirh(m, ARMOR, 6, 0.55, 0.42, -1.5, 0.75, 2)
    m.merge(g.prism(ENEMY_RED, 6, 0.42, 0.10, 0.8, 2.4))
    for sx in (1, -1):
        for sz in (1, -1):
            m.merge(kutu(ENEMY_RED, (1.5, 0.55, 0.06), (sx * 1.0, -0.2, sz * 0.35), g.mat_mul(g.rot_z(sx * 25), g.rot_y(sx * sz * -20))))
            m.merge(g.tube(g.DARK, (sx * 1.6, 0.0, sz * 0.58), (sx * 1.6, 1.1, sz * 0.58), 0.05, 8))
        motor(m, sx * 0.3, 0, -1.6, 0.26)
    m.merge(kutu(g.LAMP_RED, (0.5, 0.06, 0.06), (0, 1.3, -0.32)))
    return m


def bombardiman():
    m = g.Model()
    m.merge(kutu(g.DARK, (2.6, 4.2, 1.5), (0, -0.2, 0)))
    m.merge(g.prism(ENEMY_RED, 4, 1.05, 0.5, 1.9, 2.9, phase_deg=45))
    for sx in (1, -1):
        m.merge(kutu(ENEMY_RED, (0.12, 3.2, 1.8), (sx * 1.4, -0.3, 0)))
        m.merge(g.tube(g.PANEL, (sx * 1.9, -1.6, 0), (sx * 1.9, 2.2, 0), 0.38, 20))
        m.merge(g.tube(PLASMA, (sx * 1.9, 2.18, 0), (sx * 1.9, 2.28, 0), 0.27, 20))
        motor(m, sx * 0.7, 0, -2.3, 0.45)
        m.merge(kutu(g.LAMP_RED, (0.08, 2.6, 0.08), (sx * 1.0, -0.2, -0.78)))
    for y in (-1.4, -0.4, 0.6):
        m.merge(kutu(g.PANEL, (1.7, 0.7, 0.10), (0, y, -0.80)))
        m.merge(kutu(g.PANEL, (1.7, 0.7, 0.10), (0, y, 0.80)))
    return m


def karistirici():
    m = g.Model()
    m.merge(g.prism(g.DARK, 8, 0.8, 0.8, -1.4, 1.0, phase_deg=22.5))
    m.merge(g.prism(VIOLET, 8, 0.82, 0.82, -0.1, 0.05, phase_deg=22.5))
    n = 16
    ring = [(2.2 * math.cos(2 * math.pi * k / n), 0.0, 2.2 * math.sin(2 * math.pi * k / n)) for k in range(n)]
    for k in range(n):
        m.merge(g.tube(g.SILVER, ring[k], ring[(k + 1) % n], 0.05, 8))
        if k % 4 == 0:
            m.merge(g.tube(g.SILVER, (0, 0, 0), ring[k], 0.05, 8))
        if k % 2 == 0:
            m.merge(kutu(VIOLET, (0.12, 0.5, 0.12), ring[k]))
    m.merge(g.dish(g.WHITE, 0.85, 0.28, 0.02, 28, 6), g.IDENTITY, (0, 1.05, 0))
    m.merge(g.tube(g.DARK, (0, 1.0, 0), (0, 1.9, 0), 0.04, 8))
    motor(m, 0, 0, -1.4, 0.4)
    return m


def kruvazor():
    m = g.Model()
    m.merge(g.prism(g.DARK, 6, 2.6, 2.2, -11.0, 6.0))
    m.merge(g.prism(ENEMY_RED, 6, 2.2, 0.5, 6.0, 13.0))
    zirh(m, ARMOR, 6, 2.6, 2.2, -10.9, 5.9, 9)
    for y in (-8.0, -3.0, 2.0):
        m.merge(g.prism(g.PANEL, 6, 2.72, 2.68, y, y + 1.6))
        m.merge(g.prism(g.LAMP_RED, 6, 2.70, 2.70, y + 1.75, y + 1.85))
    # Köprü
    m.merge(kutu(g.PANEL, (1.8, 3.2, 1.4), (0, -4.5, -2.9)))
    m.merge(kutu(g.WARM_WINDOW, (1.5, 0.05, 0.35), (0, -2.88, -3.15)))
    m.merge(g.tube(g.SILVER, (0, -5.4, -3.5), (0, -5.4, -5.4), 0.06, 8))
    for sx in (1, -1):
        m.merge(kutu(g.DARK, (3.2, 3.4, 0.6), (sx * 3.4, -4.0, 0)))
        m.merge(g.prism(ENEMY_RED, 8, 1.1, 0.95, -10.0, 1.0, phase_deg=22.5), g.IDENTITY, (sx * 5.2, 0, 0))
        m.merge(g.prism(g.DARK, 8, 0.95, 0.3, 1.0, 3.4, phase_deg=22.5), g.IDENTITY, (sx * 5.2, 0, 0))
        m.merge(g.tube(PLASMA, (sx * 5.2, 3.35, 0), (sx * 5.2, 3.5, 0), 0.24, 16))
        motor(m, sx * 5.2, 0, -10.0, 0.95)
        motor(m, sx * 1.1, 0, -11.0, 1.05)
        for y in (-6.0, 0.0, 4.0):   # taretler
            m.merge(g.prism(g.PANEL, 10, 0.55, 0.45, 0, 0.5), g.rot_x(-90), (sx * 1.1, y, -2.1))
            m.merge(g.tube(g.DARK, (sx * 1.1, y, -2.45), (sx * 1.1, y + 1.9, -2.6), 0.09, 8))
        for y in range(-9, 6, 2):
            m.merge(kutu(g.WARM_WINDOW, (0.03, 0.5, 0.12), (sx * 2.32, y, 0.35)))
    return m


def avci_uydu():
    m = g.Model()
    # Gövde: altın ısıl örtü, üst ve alt güverte
    m.merge(kutu(g.GOLD, (1.6, 2.0, 1.6), (0, 0, 0)))
    m.merge(kutu(g.PANEL, (1.64, 0.06, 1.64), (0, 1.0, 0)))
    m.merge(kutu(g.PANEL, (1.64, 0.06, 1.64), (0, -1.0, 0)))
    # Kırmızı tanıtım şeritleri (dört yan yüzde dikey şerit)
    for c, size in (((0.81, 0, 0), (0.02, 1.8, 0.3)), ((-0.81, 0, 0), (0.02, 1.8, 0.3)), ((0, 0, 0.81), (0.3, 1.8, 0.02)), ((0, 0, -0.81), (0.3, 1.8, 0.02))):
        m.merge(kutu(ENEMY_RED, size, c))
    # Top: burunda (+Y), kundak ve namlu
    m.merge(kutu(g.DARK, (0.4, 0.3, 0.4), (0, 1.18, 0)))
    m.merge(g.tube(g.DARK, (0, 1.33, 0), (0, 2.35, 0), 0.045, 12))
    m.merge(g.tube(g.DARK, (0, 2.22, 0), (0, 2.4, 0), 0.07, 12))
    # Algılayıcı çanağı (yan, +Z) ve yıldız izleyici
    d = g.dish(g.WHITE, 0.35, 0.1, 0.02, 24, 5)
    m.merge(d, g.rot_x(90), (0.4, 0.5, 0.82))
    m.merge(g.tube(g.DARK, (-0.5, 0.8, -0.8), (-0.5, 1.05, -0.8), 0.08, 12))
    # Güneş panelleri (±X): kol, sürücü, panel
    for sx in (1, -1):
        m.merge(g.tube(g.SILVER, (sx * 0.8, -0.2, 0), (sx * 1.2, -0.2, 0), 0.04, 8))
        m.merge(g.tube(g.DARK, (sx * 1.18, -0.2, 0), (sx * 1.26, -0.2, 0), 0.09, 12))
        m.merge(kutu(g.SOLAR, (2.4, 0.03, 1.2), (sx * 2.5, -0.2, 0)))
        m.merge(kutu(g.SILVER, (2.44, 0.045, 0.04), (sx * 2.5, -0.2, 0.6)))
        m.merge(kutu(g.SILVER, (2.44, 0.045, 0.04), (sx * 2.5, -0.2, -0.6)))
    # İtici (−Y) ve RCS
    m.merge(g.lathe(g.DARK, [(0.1, -1.0), (0.12, -1.03), (0.3, -1.5), (0.27, -1.5)], 24, closed=True, crease_deg=20))
    for ang in (45, 135, 225, 315):
        a = math.radians(ang)
        out = (math.cos(a), 0.0, math.sin(a))
        rcs_quad(m, (out[0] * 1.13, 0.75, out[2] * 1.13), out)
    m.merge(kutu(g.LAMP_RED, (0.07, 0.07, 0.07), (0, 1.07, 0.75)))
    return m


def kamikaze_dron():
    m = g.Model()
    m.merge(g.prism(g.PANEL, 16, 0.35, 0.35, -0.7, 0.5))
    m.merge(g.prism(ENEMY_RED, 16, 0.36, 0.36, 0.2, 0.32))
    # Harp başlığı: burun konisi
    m.merge(g.lathe(WARHEAD, [(0.0, 1.05), (0.12, 0.98), (0.3, 0.72), (0.35, 0.5), (0.0, 0.5)], 24, closed=True, crease_deg=30))
    # Dört kanatçık (anten/algılayıcı) ve motor
    for k in range(4):
        a = math.radians(45 + 90 * k)
        out = (math.cos(a), 0.0, math.sin(a))
        c = (out[0] * 0.5, -0.45, out[2] * 0.5)
        m.merge(kutu(g.DARK, (0.3, 0.45, 0.025), c, g.rot_y(-math.degrees(a))))
    m.merge(g.lathe(g.DARK, [(0.08, -0.7), (0.1, -0.72), (0.24, -1.05), (0.21, -1.05)], 20, closed=True, crease_deg=20))
    m.merge(kutu(g.LAMP_RED, (0.05, 0.05, 0.05), (0, 0.4, 0.36)))
    return m


def main():
    os.makedirs(OUT, exist_ok=True)
    tex.write_all()
    for name, fn in (("muhafiz", muhafiz), ("avci_uydu", avci_uydu), ("kamikaze_dron", kamikaze_dron),
                     ("refakatci", refakatci), ("akinci", akinci), ("bombardiman", bombardiman), ("karistirici", karistirici), ("kruvazor", kruvazor)):
        path = os.path.join(OUT, name + ".glb")
        g.write_glb(fn(), path, name)
        print("yazıldı:", os.path.relpath(path, ROOT))


if __name__ == "__main__":
    main()
