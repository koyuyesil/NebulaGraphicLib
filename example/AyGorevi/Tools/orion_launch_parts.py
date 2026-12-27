"""Artemis II kalkış yığınının Orion parçaları (SLS kalkış sahnesi, Tools/SceneBuilder/MissionScenes.cpp BuildArtemisLaunch).

Üretilenler (Assets/Models/Araclar/SLS/):
  SLS_Orion_ESM.glb  Kaplamaların altındaki Orion: mürettebat modülü (CM), modül adaptörü, Avrupa servis modülü (ESM). Dört
                     kanat sahnede baştan katlı duran ayrı nesnelerdir (orion_kanat_*.glb), T+18 dk'da açılır. Köken sahnedeki "Orion" varlığının merkezi (yığında 80,3 m);
                     ısı kalkanı düzlemi +2,0 m'de (yığında 82,3 m).
  ../orion_govde.glb, ../orion_kanat_kok.glb, ../orion_kanat_panel.glb: yörüngedeki Orion gövdesi ve kanat parçaları
                     (Vehicle/Appendages ile açılır); ../orion_artemis.glb: kanatları açık tek parça (diğer bölümler).
  SLS_SAJ_1..3.glb   Servis modülü kaplamaları (spacecraft adapter jettisoned fairings): ESM'yi saran üç eş silindir kabuk
                     parçası, her biri 120°. Dış yarıçap 2,80 m, boy 4,58 m (yığında 77,72–82,30 m): CSA/NASA SLS baskı
                     modelinin (SLS_Orion.glb) kaplama bölgesinden ölçüldü. Her dosyanın kökeni panelin kütle merkezidir
                     (kabuk yayının ağırlık merkezi d = R sin α / α).

Mürettebat modülü (CM): NASA baskı modeli (Kanada Uzay Ajansı, "3D printing – model of the Orion spacecraft", Credit: NASA;
https://www.asc-csa.gc.ca/eng/multimedia/search/image/19824, Tools/kaynak/Orion_capsule_no_fbc.stl, 1:30, cm). Ölçek taban
çapı 5,02 m (16,30 cm → 0,30798 m/cm); koni (32,4°, baskı modelinden uydurma) gövdenin konisiyle aynı yere oturur (STL y = 0 →
gövde y = 0,12). Y çevresinde 180° döndürülür: iki pencere (baskı modelinde 45° ve 135°) −Z (yerel düşey, dışa) yüzüne gelir.
Malzemeler baskı modelinde yok: omuz çizgisinin altı ısı kalkanı (Avcoat, koyu kahve), üstü gümüş kaplama; pencere girintilerinin
tabanı cam. STL yoksa eski döndürülmüş profil kullanılır.

Kaynaklar: NASA "Orion Reference Guide" (2022) ölçüleri; NASA Artemis II kalkış akışı (kaplamalar T+3:13, LAS T+3:30).
Kullanım: python -I Tools/orion_launch_parts.py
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


# Kanat mekanizması (NTRS 20170009574; AAS Artemis I OCS: iki eksenli SADM, iç eksen −40…23°, dış eksen 360°). Hareketli
# parçalar kök çerçevesinde: açılma menteşesi gövdesi (eksen +Z, köken), dış eksen döndürme tamburu (kanat ekseni +X boyunca),
# tamburdan 1. panele kol ve çatal. ESM'ye sabit taban plakası gövdede (orion_body). Ölçüler görüntülerden (yakın değer).
SADM_DRUM_X0, SADM_DRUM_X1, SADM_DRUM_R = 0.08, 0.34, 0.11
HINGE_KNUCKLE_Z = (-0.75, 0.0, 0.75)


def panel_hinges(m):
    """Paneller arası menteşe yuvaları: köken menteşe ekseni (+Z) üzerinde, kenar boyunca üç yuva."""
    for z in HINGE_KNUCKLE_Z:
        m.merge(g.tube(g.DARK, (0.0, 0.0, z - 0.07), (0.0, 0.0, z + 0.07), 0.022, 10))


def wing_root():
    m = g.Model()
    m.merge(g.tube(g.DARK, (0.0, 0.0, -0.16), (0.0, 0.0, 0.16), 0.06, 16))          # açılma menteşesi
    m.merge(g.tube(g.DARK, (0.03, 0.0, 0.0), (SADM_DRUM_X0, 0.0, 0.0), 0.07, 16))    # menteşeden tambura boyun
    m.merge(g.tube(g.DARK, (SADM_DRUM_X0, 0, 0), (SADM_DRUM_X1, 0, 0), SADM_DRUM_R, 24))  # dış eksen tamburu
    for x in (SADM_DRUM_X0 + 0.03, SADM_DRUM_X1 - 0.03):                            # tambur flanşları
        m.merge(g.tube(g.SILVER, (x - 0.012, 0, 0), (x + 0.012, 0, 0), SADM_DRUM_R + 0.015, 24))
    m.merge(g.tube(g.SILVER, (SADM_DRUM_X1, 0, 0), (BOOM - 0.12, 0, 0), 0.05, 12))   # kol
    yoke = (BOOM - 0.12, 0.0, 0.0)                                                     # çatal: kol ucundan panel kenarına
    for z in (-0.7, 0.7):
        m.merge(g.tube(g.SILVER, yoke, (BOOM + 0.01, 0.0, z), 0.025, 8))
    m.merge(g.tube(g.SILVER, (BOOM + 0.01, 0.0, -0.75), (BOOM + 0.01, 0.0, 0.75), 0.025, 8))
    panel_box(m, BOOM)
    return m


def wing_panel():
    m = g.Model()
    panel_box(m, 0.5 * GAP)
    panel_hinges(m)
    return m


# ---------------------------------------------------------------------------------------------------------------------
# ESM itici ayrıntıları. Yerler motordaki itici tanımıyla (Tools/SceneBuilder/MissionScenes.cpp AddOrionThrusters) birebir aynıdır:
# nozul ağzı tanımdaki "mount" noktasında, ekseni "direction" boyunca; böylece alev nozuldan çıkar.
#  - 24 RCS (220 N) altı kümede (NTRS 20170009574, 20180004488 Şekil 6): alt sıra dört küme 0/90/180/270°, y −1,9 m,
#    nozullar ±45° (ileri+dışa, geri+dışa), teğette ±0,12 m; üst sıra iki yuvarlanma kümesi 0/180°, y −1,15 m, egzoz ±teğet.
#  - 8 yardımcı itici (R-4D-11, 490 N): alt yüzde r 1,35 m, 45° arayla, ağız y −4,70 m, egzoz −Y; çıkış yarıçapı ~0,13 m.
# ---------------------------------------------------------------------------------------------------------------------
SM_RADIUS = 2.05          # ESM yan yüzeyi (prizma)
RCS_MOUNT_R = 2.15        # nozul ağızlarının eksene uzaklığı (itici tanımı)
RCS_CANT = math.radians(45.0)


def bell(mat, exit_pt, axis, length, r_throat, r_exit, chamber_len, chamber_r, segments=14):
    """Çan nozul + yanma odası: ağız exit_pt'de, egzoz axis yönünde. Kalınlıklı kapalı profil (içi görünür)."""
    L, t = length, 0.12 * r_exit
    prof = [(0.0, -chamber_len), (chamber_r, -chamber_len), (chamber_r, 0.0), (r_throat * 1.15, 0.04 * L)]
    for k in range(1, 6):                     # parabolik çan: r = r_t + (r_e − r_t)·s^0,6
        s = k / 5.0
        prof.append((r_throat + (r_exit - r_throat) * s ** 0.6, 0.04 * L + 0.96 * L * s))
    inner = [(max(r - t, 0.003), y) for r, y in reversed(prof[4:])]
    prof += inner + [(0.0, 0.04 * L + 0.02 * L)]
    part = g.lathe(mat, prof, segments, closed=True, crease_deg=25)
    ax = g.norm(axis)
    out = g.Model()
    out.merge(part, g.basis_from_axis(ax), g.sub(exit_pt, g.mul(ax, L)))
    return out


def rcs_pod_local(roll):
    """Bir RCS kümesi, yerel çerçevede (x dışa radyal, y gövde ekseni, z teğet); kökeni gövde ekseninde."""
    m = g.Model()
    noz = lambda p, d: m.merge(bell(g.DARK, p, d, 0.09, 0.008, 0.03, 0.05, 0.022, 12))
    if roll:
        yc = -1.15
        m.merge(g.box(g.WHITE, (0.16, 0.36, 0.13), (SM_RADIUS + 0.08, yc, 0.0)))      # muhafaza (r 2,05–2,21)
        m.merge(g.box(g.GOLD, (0.008, 0.30, 0.11), (SM_RADIUS + 0.164, yc, 0.0)))     # ısıl örtü (dış yüz)
        for sense in (1.0, -1.0):
            for up in (-0.1, 0.1):
                noz((RCS_MOUNT_R, yc + up, 0.1 * sense), (0.0, 0.0, sense))
    else:
        yc = -1.9
        m.merge(g.box(g.WHITE, (0.06, 0.44, 0.40), (SM_RADIUS + 0.03, yc, 0.0)))      # muhafaza (r 2,05–2,11)
        m.merge(g.box(g.GOLD, (0.008, 0.14, 0.36), (SM_RADIUS + 0.064, yc, 0.0)))     # ısıl örtü (nozul sıraları arası)
        for axial in (1.0, -1.0):
            d = (math.cos(RCS_CANT), axial * math.sin(RCS_CANT), 0.0)
            for side in (-0.12, 0.12):
                noz((RCS_MOUNT_R, yc + 0.1 * axial, side), d)
    return m


def add_esm_details(m):
    for az in (0.0, 90.0, 180.0, 270.0):
        m.merge(rcs_pod_local(False), g.rot_y(-az))
    for az in (0.0, 180.0):
        m.merge(rcs_pod_local(True), g.rot_y(-az))
    # Yardımcı iticiler: ağız y −4,70, r 1,35 (itici tanımı); oda alt bölmeye (y −4,35) oturur.
    for k in range(8):
        a = math.radians(45.0 * k)
        exit_pt = (1.35 * math.cos(a), -4.70, 1.35 * math.sin(a))
        m.merge(bell(g.DARK, exit_pt, (0.0, -1.0, 0.0), 0.28, 0.025, 0.13, 0.07, 0.055, 18))
    # SADM taban plakaları: kanat kökü menteşesinin (r 2,10, y −1,0) arkasında, ESM yüzeyine sabit
    for az in WING_AZ_DEG:
        m.merge(g.box(g.DARK, (0.05, 0.30, 0.40), (SM_RADIUS + 0.015, WING_ROOT_Y, 0.0)), g.rot_y(-az))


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


CM_STL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "kaynak", "Orion_capsule_no_fbc.stl")
CM_SCALE = 5.02 / 16.30
CM_Y = 0.12
HEAT_SHIELD = g.Material("isi_kalkani_avcoat", (0.20, 0.15, 0.11), 0.0, 0.85)


def nasa_crew_module():
    """NASA baskı modelinden CM: ölçek, 180° dönme, malzeme ayrımı, 30° kırışık açılı yumuşak normaller."""
    import numpy as np
    d = np.fromfile(CM_STL, dtype=np.uint8)
    n = int(np.frombuffer(d[80:84].tobytes(), np.uint32)[0])
    rec = np.dtype([('n', '<f4', 3), ('v', '<f4', (3, 3)), ('a', '<u2')])
    T = np.frombuffer(d[84:84 + n * 50].tobytes(), rec)['v'].astype(np.float64)
    # Malzeme sınıfı baskı modeli ekseninde: koni r = −0,635 y + 8,117 (uydurma); pencere girintileri 45°/135°, y 3,25–4,15
    C = T.mean(1)
    r = np.hypot(C[:, 0], C[:, 2])
    az = np.degrees(np.arctan2(C[:, 2], C[:, 0])) % 360.0
    depth = (-0.635 * C[:, 1] + 8.117) - r
    window = (C[:, 1] > 3.3) & (C[:, 1] < 4.1) & (depth > 0.15) & (depth < 0.6) & \
             ((np.abs(az - 45.0) < 6.0) | (np.abs(az - 135.0) < 6.0))
    shield = C[:, 1] < -0.45
    # Ölçek, Y çevresinde 180° (x → −x, z → −z), öteleme
    P = T * CM_SCALE
    P[..., 0] *= -1.0
    P[..., 2] *= -1.0
    P[..., 1] += CM_Y
    fn = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    ln = np.linalg.norm(fn, axis=1)
    keep = ln > 1e-14
    fn[keep] /= ln[keep, None]
    # Köşe kaynaştırma (1e-5 m) ve kırışık açılı ortalama normal (yalnız yüz normali 30° içindeki komşular)
    key = np.round(P.reshape(-1, 3) / 1e-5).astype(np.int64)
    _, vid = np.unique(key, axis=0, return_inverse=True)
    vid = vid.reshape(-1)
    groups = {}
    for corner, v in enumerate(vid):
        groups.setdefault(int(v), []).append(corner)
    cos_crease = math.cos(math.radians(30.0))
    normals = np.zeros((n * 3, 3))
    for corners in groups.values():
        faces = [c // 3 for c in corners]
        F = fn[faces]
        for c, f in zip(corners, faces):
            near = F[F @ fn[f] > cos_crease]
            s = near.sum(0)
            l = np.linalg.norm(s)
            normals[c] = s / l if l > 0 else fn[f]
    m = g.Model()
    for i in range(n):
        if not keep[i]:
            continue
        mat = g.WINDOW if window[i] else (HEAT_SHIELD if shield[i] else g.SILVER)
        a, b, c = (tuple(P[i, k]) for k in range(3))
        na, nb, nc = (tuple(normals[3 * i + k]) for k in range(3))
        m.tri(mat, a, b, c, na, nb, nc, outward=tuple(fn[i]))
    return m


def orion_body():
    """generate_moon_assets.orion() ile aynı gövde (CM, adaptör, ESM, motor), kanatlar hariç. CM NASA baskı modelinden."""
    m = g.Model()
    base_r, top_r = 2.51, 0.95
    cone_h = (base_r - top_r) / math.tan(math.radians(32.5))
    top = 0.12 + cone_h
    if os.path.exists(CM_STL):
        m.merge(nasa_crew_module())
        # İleri bölme örtüsü (forward bay cover): baskı modelinde yok (paraşüt bölmesi açık). Uçuşta takılı; koniyi (32,5°)
        # bölmenin ağzından (y 1,76 m) kenetlenme tüneline (y 2,57 m) sürdüren kabuk, tepede tünele dek düz halka.
        y0, y1 = 1.74, top
        r0 = base_r - (y0 - 0.12) * math.tan(math.radians(32.5)) + 0.01
        r1 = base_r - (y1 - 0.12) * math.tan(math.radians(32.5)) + 0.01
        m.merge(g.lathe(g.SILVER, [(r0, y0), (r1, y1), (0.0, y1)], 96, closed=False, crease_deg=30))
    else:
        m.merge(g.lathe(g.SILVER, [(0.0, 0.0), (base_r, 0.0), (base_r, 0.12), (top_r, 0.12 + cone_h), (0.0, 0.12 + cone_h)], 48, closed=True, crease_deg=30))
    m.merge(g.tube(g.PANEL, (0, top, 0), (0, top + 0.45, 0), 0.62, 32))
    m.merge(g.tube(g.DARK, (0, top + 0.45, 0), (0, top + 0.55, 0), 0.72, 32))
    m.merge(g.tube(g.DARK, (0, -0.12, 0), (0, 0.0, 0), 2.53, 48))
    m.merge(g.prism(g.WHITE, 64, 2.05, 2.45, -0.95, -0.12))
    m.merge(g.prism(g.PANEL, 64, 2.05, 2.05, -4.2, -0.95))
    m.merge(g.prism(g.GOLD, 64, 2.07, 2.07, -3.0, -2.2))
    for k in range(8):
        ang = math.radians(22.5 + 45 * k)
        c = (2.08 * math.cos(ang), -1.7, 2.08 * math.sin(ang))
        m.merge(g.box(g.WHITE, (0.9, 1.1, 0.03), c, g.rot_y(-math.degrees(ang) - 90)))
    m.merge(g.prism(g.DARK, 64, 1.6, 1.6, -4.35, -4.2))
    m.merge(g.lathe(g.DARK, [(0.22, -4.35), (0.26, -4.38), (0.62, -5.6), (0.58, -5.6)], 32, closed=True, crease_deg=20))
    add_esm_details(m)
    return m


def orion_stacked():
    """Kalkış yığınındaki Orion gövdesi; köken yığındaki varlık merkezi (ısı kalkanı +2,0 m). Kanatlar sahnede ayrı nesnedir."""
    out = g.Model()
    out.merge(orion_body(), g.IDENTITY, (0.0, HEAT_SHIELD_Y, 0.0))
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
    g.write_glb(orion_stacked(), os.path.join(out, "SLS_Orion_ESM.glb"), "Orion (kalkış yığını, kanatsız)")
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
