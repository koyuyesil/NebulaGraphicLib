"""ISS savunma bölümünün kurgu araçları (Assets/Models/Araclar/Savas/). Hepsi kurgudur, gerçek bir araca dayanmaz.

Eksenler motorun araç kuralıyla aynı (Engine/Control/VehicleControl.h): +Y burun (ana motorun itki yönü, silahların atış
ekseni), +X sağ, +Z geri (alt yüz). Köken kütle merkezi. Birim metre.

  muhafiz.glb       "Muhafız" devriye aracı (oyuncu): sekizgen gövde 2,1 m çap × 5,9 m, burunda lazer aynası (0,2 m),
                    üstte kinetik top, yanlarda iki önleyici kovanı (2'şer tüp), altta ağ atıcı, ±X'te iki radyatör kanadı
                    (her biri 3,0 × 1,6 m, iki yüz: toplam ışınım alanı ~19 m² — lazerin ısıl modelindeki A ile aynı).
  avci_uydu.glb     "Avcı" düşman uydusu: 1,6 × 2,0 × 1,6 m kutu gövde (altın ısıl örtü), burunda top, tek eksenli iki güneş
                    paneli, algılayıcı çanağı, kırmızı tanıtım şeritleri.
  kamikaze_dron.glb Kamikaze dron: 0,7 m çaplı, 1,7 m boylu silindir, harp başlığı burun konisi, dört kanatçık (anten), motor.

Silah ağızları (WeaponSpec::mount) ve isabet kutuları (HitBox) bu ölçülere göre Tools/SceneBuilder/MissionScenes.cpp'de (IssSavunma) verilir.
Kullanım: python -I Tools/combat_vehicles.py
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import generate_moon_assets as g  # noqa: E402

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
OUT = os.path.join(ROOT, "Assets", "Models", "Araclar", "Savas")

HULL = g.Material("muhafiz_govde", (0.30, 0.32, 0.35), 0.55, 0.45)
STRIPE = g.Material("muhafiz_serit", (0.95, 0.55, 0.10), 0.0, 0.5)
RADIATOR = g.Material("radyator", (0.93, 0.94, 0.95), 0.0, 0.35)
MIRROR = g.Material("lazer_aynasi", (0.95, 0.85, 0.55), 1.0, 0.05)
ENEMY_RED = g.Material("dusman_kirmizi", (0.62, 0.06, 0.05), 0.1, 0.5)
WARHEAD = g.Material("harp_basligi", (0.55, 0.52, 0.45), 0.6, 0.4)


def octagon_body(m, r, y0, y1, mat):
    m.merge(g.prism(mat, 8, r, r, y0, y1, phase_deg=22.5))


def rcs_quad(m, center, outward):
    """Dört nozullu RCS kümesi: kutu gövde ve dört küçük nozul (öteleme ve dönme)."""
    m.merge(g.box(g.DARK, (0.22, 0.22, 0.22), center))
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
    octagon_body(m, r, -2.6, 2.4, HULL)
    m.merge(g.prism(HULL, 8, r, 0.45, 2.4, 3.15, phase_deg=22.5))
    m.merge(g.prism(g.DARK, 8, 0.85, r, -3.0, -2.6, phase_deg=22.5))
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
    m.merge(g.box(g.DARK, (0.36, 1.0, 0.30), (0, 1.9, -1.15)))
    m.merge(g.tube(g.DARK, (0, 2.4, -1.15), (0, 3.45, -1.15), 0.055, 12))
    m.merge(g.tube(g.DARK, (0, 3.3, -1.15), (0, 3.5, -1.15), 0.085, 12))
    # Önleyici kovanları (±X): iki tüp, ağızlar +Y'de
    for sx in (1, -1):
        cx = sx * 1.35
        m.merge(g.box(HULL, (0.42, 1.6, 0.62), (cx, 0.9, 0)))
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
        m.merge(g.box(RADIATOR, (3.0, 1.6, 0.04), (sx * 2.65, -0.6, 0)))
        m.merge(g.box(g.SILVER, (3.04, 0.04, 0.06), (sx * 2.65, 0.2, 0)))
        m.merge(g.box(g.SILVER, (3.04, 0.04, 0.06), (sx * 2.65, -1.4, 0)))
    # RCS kümeleri: dört köşede, önde ve arkada
    for y in (2.0, -2.2):
        for ang in (45, 135, 225, 315):
            a = math.radians(ang)
            out = (math.cos(a), 0.0, math.sin(a))
            rcs_quad(m, (out[0] * (r + 0.05), y, out[2] * (r + 0.05)), out)
    # Kokpit penceresi (sensör/kamera camı, burnun altında)
    m.merge(g.box(g.WINDOW, (0.5, 0.35, 0.02), (0, 2.65, 0.88), g.rot_x(-25)))
    # Seyir lambaları
    m.merge(g.box(g.LAMP_RED, (0.06, 0.06, 0.06), (-4.17, -0.6, 0)))
    m.merge(g.box(g.LAMP_GREEN, (0.06, 0.06, 0.06), (4.17, -0.6, 0)))
    return m


def avci_uydu():
    m = g.Model()
    # Gövde: altın ısıl örtü, üst ve alt güverte
    m.merge(g.box(g.GOLD, (1.6, 2.0, 1.6), (0, 0, 0)))
    m.merge(g.box(g.PANEL, (1.64, 0.06, 1.64), (0, 1.0, 0)))
    m.merge(g.box(g.PANEL, (1.64, 0.06, 1.64), (0, -1.0, 0)))
    # Kırmızı tanıtım şeritleri (dört yan yüzde dikey şerit)
    for c, size in (((0.81, 0, 0), (0.02, 1.8, 0.3)), ((-0.81, 0, 0), (0.02, 1.8, 0.3)), ((0, 0, 0.81), (0.3, 1.8, 0.02)), ((0, 0, -0.81), (0.3, 1.8, 0.02))):
        m.merge(g.box(ENEMY_RED, size, c))
    # Top: burunda (+Y), kundak ve namlu
    m.merge(g.box(g.DARK, (0.4, 0.3, 0.4), (0, 1.18, 0)))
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
        m.merge(g.box(g.SOLAR, (2.4, 0.03, 1.2), (sx * 2.5, -0.2, 0)))
        m.merge(g.box(g.SILVER, (2.44, 0.045, 0.04), (sx * 2.5, -0.2, 0.6)))
        m.merge(g.box(g.SILVER, (2.44, 0.045, 0.04), (sx * 2.5, -0.2, -0.6)))
    # İtici (−Y) ve RCS
    m.merge(g.lathe(g.DARK, [(0.1, -1.0), (0.12, -1.03), (0.3, -1.5), (0.27, -1.5)], 24, closed=True, crease_deg=20))
    for ang in (45, 135, 225, 315):
        a = math.radians(ang)
        out = (math.cos(a), 0.0, math.sin(a))
        rcs_quad(m, (out[0] * 1.13, 0.75, out[2] * 1.13), out)
    m.merge(g.box(g.LAMP_RED, (0.07, 0.07, 0.07), (0, 1.07, 0.75)))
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
        m.merge(g.box(g.DARK, (0.3, 0.45, 0.025), c, g.rot_y(-math.degrees(a))))
    m.merge(g.lathe(g.DARK, [(0.08, -0.7), (0.1, -0.72), (0.24, -1.05), (0.21, -1.05)], 20, closed=True, crease_deg=20))
    m.merge(g.box(g.LAMP_RED, (0.05, 0.05, 0.05), (0, 0.4, 0.36)))
    return m


def main():
    os.makedirs(OUT, exist_ok=True)
    for name, fn in (("muhafiz", muhafiz), ("avci_uydu", avci_uydu), ("kamikaze_dron", kamikaze_dron)):
        path = os.path.join(OUT, name + ".glb")
        g.write_glb(fn(), path, name)
        print("yazıldı:", os.path.relpath(path, ROOT))


if __name__ == "__main__":
    main()
