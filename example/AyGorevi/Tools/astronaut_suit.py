"""Muhafız pilotunun zırhlı uzay giysisi (kurgu, özgün tasarım): Assets/Models/Araclar/Astronot/<parça>.glb.

Her iskelet parçası ayrı modeldir (motorda Animation/Humanoid BodyPart adları); kökeni eklemidir, uzuvlar −Y yönünde uzanır, ön −Z.
Eklem yerleri Humanoid.h ölçüleriyle aynıdır (aşağıda J).

  Alt giysi   boğumlu koyu kumaş: eklemlerde halka halka körük (basınçlı giysinin bükülme yerleri).
  Zırh        grafit karbon levhalar, inci beyazı üst levhalar, sol kolda amber şerit, camgöbeği ışık hatları.
  Miğfer      tam yüz, altın kaplamalı koyu siperlik (güneş süzgeci), iki yanda ışık.
  Sırt        ince yaşam destek çantası: iki tank, soğutucu ızgarası, durum ışıkları.

Yüzeyler enine kesitlerden germe (loft) ile kurulur: kesit süper elips |x/a|^n + |z/b|^n = 1 (Farin, "Curves and Surfaces for CAGD",
germe yüzeyi); zırh levhası aynı yüzeyin ötelenmiş ve kenarı kalınlıklı parçasıdır, bu yüzden gövdeye oturur.
Kullanım: python -I Tools/astronaut_suit.py
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import generate_moon_assets as g
import muhafiz_model as mm
import vehicle_textures as tex

OUT = os.path.join(tex.ROOT, "Assets", "Models", "Araclar", "Astronot")

FABRIC = mm.interior("giysi_kumas", (0.115, 0.12, 0.135), 1.0, "hali", 0.12)
RUBBER = mm.interior("giysi_koruk", (0.055, 0.058, 0.066), 1.0, "deri", 0.10)
PLATE = mm.interior("zirh_grafit", (0.20, 0.215, 0.25), 0.62, "ic_panel", 0.5)
CARBON = mm.interior("zirh_karbon", (0.24, 0.245, 0.265), 0.9, "karbon", 0.05)
PEARL = mm.interior("zirh_inci", (0.86, 0.87, 0.88), 0.60, "ic_panel", 0.5)
STRIPE = mm.interior("zirh_amber", (0.98, 0.50, 0.07), 0.65, "ic_panel", 0.5)
STEEL = g.Material("zirh_celik", (0.62, 0.64, 0.68), 1.0, 0.30)
VISOR = g.Material("siperlik_altin", (0.95, 0.62, 0.25), 1.0, 0.07)
LINE = mm.glow("zirh_isik", (0.10, 0.80, 1.0), 1.5)
WARM = mm.glow("zirh_isik_amber", (1.0, 0.55, 0.10), 1.3)

# Humanoid.h
J = dict(thigh=0.44, shin=0.41, ankle=0.09, waist=0.10, neck=0.42, shoulder_y=0.34, shoulder_x=0.215, upper=0.28, fore=0.26, hip=0.095)


class Loft:
    """Süper elips kesitlerden germe yüzeyi. kesit: (y, yarı en, yarı derinlik, x kayma, z kayma, üs). Açı 0 = +X, 90° = ön (−Z)."""

    def __init__(self, sections, power=2.4):
        self.s = [tuple(q) + (0.0, 0.0, power)[len(q) - 3:] if len(q) < 6 else tuple(q) for q in sections]

    def at(self, v, deg, out=0.0):
        """v ∈ [0, 1] kesitler boyunca (Catmull–Rom), deg açı, out dışa öteleme."""
        n = len(self.s) - 1
        t = min(max(v, 0.0), 1.0) * n
        i = min(int(t), n - 1)
        u = t - i
        q = [self.s[max(i - 1, 0)], self.s[i], self.s[i + 1], self.s[min(i + 2, n)]]
        y, a, b, cx, cz, p = (0.5 * (2 * q[1][k] + (q[2][k] - q[0][k]) * u + (2 * q[0][k] - 5 * q[1][k] + 4 * q[2][k] - q[3][k]) * u * u
                                     + (3 * q[1][k] - q[0][k] - 3 * q[2][k] + q[3][k]) * u * u * u) for k in range(6))
        c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
        e = 2.0 / max(p, 1.2)
        return (cx + (a + out) * math.copysign(abs(c) ** e, c), y, cz - (b + out) * math.copysign(abs(s) ** e, s))

    def normal(self, v, deg):
        h, e = 1e-3, 0.7
        dv = g.sub(self.at(v + h, deg), self.at(v - h, deg))
        da = g.sub(self.at(v, deg + e), self.at(v, deg - e))
        n = g.norm(g.cross(da, dv))
        p, c = self.at(v, deg), self.at(v, deg + 180)
        return n if g.dot(n, g.sub(p, c)) >= 0 else g.mul(n, -1)


def grid(m, mat, pts, flip=None):
    """pts[j][i] = (konum, normal)."""
    for j in range(len(pts) - 1):
        for i in range(len(pts[0]) - 1):
            a, b, c, d = pts[j][i], pts[j][i + 1], pts[j + 1][i + 1], pts[j + 1][i]
            m.tri(mat, a[0], b[0], c[0], a[1], b[1], c[1], outward=g.add(g.add(a[1], b[1]), c[1]))
            m.tri(mat, a[0], c[0], d[0], a[1], c[1], d[1], outward=g.add(g.add(a[1], c[1]), d[1]))


def skin(m, mat, loft, nv=16, na=36, v0=0.0, v1=1.0, out=0.0, ribs=0, depth=0.0):
    """Kapalı yüzey; ribs > 0: boyunca körük halkaları (yarıçap = |sin|)."""
    pts = []
    rows = nv if not ribs else ribs * 6
    for j in range(rows + 1):
        v = v0 + (v1 - v0) * j / rows
        r = depth * abs(math.sin(math.pi * ribs * j / rows)) if ribs else 0.0
        slope = depth * math.pi * ribs * math.cos(math.pi * ribs * (j / rows)) * (1 if math.sin(math.pi * ribs * j / rows) >= 0 else -1) if ribs else 0.0
        length = abs(loft.at(v1, 0)[1] - loft.at(v0, 0)[1]) or 1.0
        up = 1.0 if loft.at(v1, 0)[1] > loft.at(v0, 0)[1] else -1.0
        row = []
        for i in range(na + 1):
            a = 360.0 * i / na
            n = loft.normal(v, a)
            if ribs:
                n = g.norm(g.add(n, (0.0, -up * 0.8 * slope / length, 0.0)))
            row.append((loft.at(v, a, out + r), n))
        pts.append(row)
    grid(m, mat, pts)
    for v, j in ((v0, 0), (v1, -1)):      # uç kapakları
        ring = [p for p, _ in pts[j]]
        c = g.mul((sum(p[0] for p in ring[:-1]), sum(p[1] for p in ring[:-1]), sum(p[2] for p in ring[:-1])), 1.0 / (len(ring) - 1))
        other = pts[-1 if j == 0 else 0][0][0]
        n = (0.0, 1.0 if c[1] > other[1] else -1.0, 0.0)
        for i in range(len(ring) - 1):
            m.tri(mat, c, ring[i], ring[i + 1], n, n, n, outward=n)


def plate(m, mat, loft, v0, v1, a0, a1, lift=0.012, thick=0.010, nv=10, na=14, cut=0.0, crown=0.0, edge=None):
    """Zırh levhası: yüzeyin (v, açı) dikdörtgeni, `lift` kadar yukarıda, kenarı `thick` kalınlıkta ve pahlı.
    cut: köşe kırpma (0–0,5): levha uçları daralır. crown: ortası dışa bombeli (m)."""
    bevel = 0.35 * thick

    def point(s, t, h):
        # köşe kırpma: uçlara doğru açı aralığı daralır
        k = 1.0 - cut * max(0.0, abs(2 * t - 1) - 0.55) / 0.45
        a = 0.5 * (a0 + a1) + (a1 - a0) * (s - 0.5) * k
        v = v0 + (v1 - v0) * t
        c = crown * (1 - (2 * s - 1) ** 2) * (1 - (2 * t - 1) ** 4)
        return loft.at(v, a, h + c), loft.normal(v, a)
    inset = 0.03
    top = [[point(inset + (1 - 2 * inset) * i / na, inset + (1 - 2 * inset) * j / nv, lift) for i in range(na + 1)] for j in range(nv + 1)]
    grid(m, mat, top)
    # Pah ve yan yüz
    border = [(i / na, 0.0) for i in range(na)] + [(1.0, j / nv) for j in range(nv)] + [(1 - i / na, 1.0) for i in range(na)] + [(0.0, 1 - j / nv) for j in range(nv)]
    n = len(border)
    middle = point(0.5, 0.5, lift)[0]
    for q in range(n):
        (s, t), (s2, t2) = border[q], border[(q + 1) % n]

        def ring(ss, tt):
            i = lambda x: inset + (1 - 2 * inset) * x
            hi, nn = point(i(ss), i(tt), lift)
            mid = point(ss, tt, lift - bevel)[0]
            low = point(ss, tt, lift - thick)[0]
            return hi, mid, low
        A, B = ring(s, t), ring(s2, t2)
        for k in range(2):
            c = g.mul(g.add(g.add(A[k], A[k + 1]), g.add(B[k], B[k + 1])), 0.25)
            nrm = g.cross(g.sub(B[k], A[k]), g.sub(A[k + 1], A[k]))
            if g.length(nrm) < 1e-12:
                continue
            if g.dot(nrm, g.sub(c, g.sub(middle, g.mul(point(0.5, 0.5, 0)[1], 0.03)))) < 0:
                nrm = g.mul(nrm, -1)
            m.poly(edge or mat, [A[k], B[k], B[k + 1], A[k + 1]], nrm)


def strip(m, mat, loft, path, width=0.006, lift=0.014):
    """Yüzey üstünde ince ışık hattı: path = [(v, açı), …]."""
    pts = []
    for q, (v, a) in enumerate(path):
        p, n = loft.at(v, a, lift), loft.normal(v, a)
        b, c = path[min(q + 1, len(path) - 1)], path[max(q - 1, 0)]
        d = g.norm(g.sub(loft.at(*b, lift), loft.at(*c, lift)))
        s = g.mul(g.norm(g.cross(n, d)), 0.5 * width)
        pts.append([(g.sub(p, s), n), (g.add(p, s), n)])
    grid(m, mat, pts)


def pad(*args, **kw):
    """Az üçgenli yastık (küçük parçalar)."""
    return mm.yastik(*args, **kw, n=2)


def line(v0, a0, v1, a1, n=10):
    return [(v0 + (v1 - v0) * i / n, a0 + (a1 - a0) * i / n) for i in range(n + 1)]


def mirrored(model, sx):
    """sx = −1: x'te ayna (sol parça)."""
    if sx > 0:
        return model
    out = g.Model()
    for name in model.order:
        mat, P, N, I = model.parts[name]
        _, P2, N2, I2 = out._part(mat)
        P2.extend((-p[0], p[1], p[2]) for p in P)
        N2.extend((-n[0], n[1], n[2]) for n in N)
        for t in range(0, len(I), 3):
            I2.extend((I[t], I[t + 2], I[t + 1]))
    return out


# ---------------------------------------------------------------------------------------------------------------------
def hips():
    m = g.Model()
    b = Loft([(-0.105, 0.085, 0.085, 0, 0.005), (-0.07, 0.150, 0.110, 0, 0.005), (-0.01, 0.172, 0.122, 0, 0.004), (0.05, 0.158, 0.113), (0.10, 0.143, 0.104), (0.13, 0.140, 0.102)])
    skin(m, FABRIC, b, 14, 40)
    belt = Loft([(0.035, 0.168, 0.122), (0.055, 0.170, 0.124), (0.085, 0.164, 0.120)])
    skin(m, PLATE, belt, 4, 40)
    plate(m, PEARL, belt, 0.0, 1.0, 68, 112, 0.016, 0.014, 4, 8, 0.2)
    m.merge(g.chamfer_box(LINE, (0.036, 0.010, 0.006), (0, 0.060, -0.143), bevel=0.002))
    for a in (30, 150):      # kemer kesesi
        p, n = belt.at(0.5, a, 0.018), belt.normal(0.5, a)
        m.merge(mm.yastik(CARBON, (0.075, 0.075, 0.036), g.add(p, (0, -0.012, 0)), g.rot_y(math.degrees(math.atan2(n[0], n[2]))), 0.012, 0.004))
    plate(m, CARBON, b, 0.16, 0.66, 62, 118, 0.010, 0.010, 8, 10, 0.55)      # ön koruma
    plate(m, CARBON, b, 0.22, 0.66, 238, 302, 0.010, 0.010, 8, 10, 0.4)
    for a in (0, 180):       # yan kalça levhası
        plate(m, PLATE, b, 0.30, 0.74, a - 34, a + 34, 0.014, 0.012, 8, 12, 0.35)
        strip(m, LINE, b, line(0.40, a, 0.62, a), 0.006, 0.0155)
    return m


def chest():
    m = g.Model()
    b = Loft([(-0.02, 0.140, 0.102), (0.05, 0.142, 0.104), (0.12, 0.158, 0.114), (0.20, 0.180, 0.128, 0, -0.004), (0.28, 0.190, 0.130, 0, -0.004), (0.34, 0.178, 0.116),
              (0.385, 0.125, 0.092), (0.42, 0.074, 0.076), (0.445, 0.066, 0.070)])
    skin(m, RUBBER, b, na=44, v0=0.0, v1=0.26, ribs=5, depth=0.006)
    skin(m, FABRIC, b, 22, 44, 0.25, 1.0)
    # Göğüs: iki yan kanat, ortada inci levha, karın dilimleri
    for s in (0, 1):
        A = (lambda a, c: (a, c)) if s == 0 else (lambda a, c: (180 - c, 180 - a))
        plate(m, PLATE, b, 0.31, 0.70, *A(8, 80), 0.016, 0.014, 14, 16, 0.25, 0.010)
        plate(m, PEARL, b, 0.50, 0.72, *A(22, 72), 0.027, 0.012, 8, 14, 0.45, 0.010)
        plate(m, CARBON, b, 0.13, 0.30, *A(14, 62), 0.013, 0.011, 6, 10, 0.25)
        plate(m, PLATE, b, 0.32, 0.66, *(A(-52, 4)), 0.013, 0.012, 10, 10, 0.3)
        plate(m, CARBON, b, 0.64, 0.80, *A(20, 74), 0.016, 0.012, 6, 10, 0.3)
        a = A(77, 77)[0]
        strip(m, LINE, b, line(0.35, a, 0.66, a), 0.007, 0.0245)
        strip(m, LINE, b, line(0.35, a, 0.30, A(50, 50)[0], 6), 0.007, 0.0205)
    plate(m, CARBON, b, 0.14, 0.31, 70, 110, 0.015, 0.012, 6, 8, 0.2)
    plate(m, CARBON, b, 0.33, 0.70, 82.5, 97.5, 0.014, 0.012, 10, 6, 0.2)
    # Amblem: iç içe iki V (kalkan), sağ göğüste
    c = b.at(0.61, 47, 0.0395)
    n = b.normal(0.61, 47)
    r = g.norm(g.cross((0, 1, 0), n))
    u = g.cross(n, r)
    for k, mat in ((0, STRIPE), (1, LINE)):
        o = g.add(c, g.mul(u, 0.014 - 0.013 * k))
        for sgn in (1, -1):
            e = [g.add(o, g.mul(u, -0.014)), g.add(o, g.mul(u, -0.021)), g.add(g.add(o, g.mul(r, sgn * 0.022)), g.mul(u, 0.001)), g.add(g.add(o, g.mul(r, sgn * 0.022)), g.mul(u, 0.008))]
            m.poly(mat, e, n)
    # Boyun halkası (miğfer kilidi)
    m.merge(g.lathe(PLATE, [(0.078, 0.372), (0.125, 0.366), (0.133, 0.384), (0.122, 0.408), (0.096, 0.420), (0.078, 0.418)], 40, crease_deg=30))
    m.merge(g.lathe(STEEL, [(0.090, 0.416), (0.104, 0.416), (0.104, 0.427), (0.090, 0.427)], 40))
    # Omuz kökü
    for sx in (1, -1):
        m.merge(g.tube(RUBBER, (sx * 0.150, J["shoulder_y"] - 0.005, 0), (sx * 0.200, J["shoulder_y"], 0), 0.066, 28))
    # Sırt çantası
    z = 0.150
    m.merge(mm.yastik(PLATE, (0.270, 0.330, 0.090), (0, 0.215, z), r=0.030, puff=0.006))
    m.merge(mm.yastik(PEARL, (0.150, 0.250, 0.030), (0, 0.235, z + 0.048), r=0.013, puff=0.004))
    for sx in (1, -1):
        m.merge(g.lathe(CARBON, [(0, -0.130), (0.024, -0.126), (0.038, -0.106), (0.038, 0.106), (0.024, 0.126), (0, 0.130)], 24, crease_deg=50), g.IDENTITY, (sx * 0.112, 0.205, z + 0.040))
        for h in (0.125, 0.285):
            m.merge(g.tube(STEEL, (sx * 0.112, h - 0.008, z + 0.040), (sx * 0.112, h + 0.008, z + 0.040), 0.0395, 24))
        m.merge(g.chamfer_box(LINE, (0.006, 0.150, 0.006), (sx * 0.062, 0.240, z + 0.066), bevel=0.0015))
        # hortum: çantadan boyun halkasına
        prev = None
        for i in range(9):
            t = i / 8
            p = (sx * (0.085 - 0.012 * t), 0.360 + 0.050 * math.sin(math.pi * t) + 0.018 * t, z - 0.015 - 0.085 * t)
            if prev:
                m.merge(g.tube(RUBBER, prev, p, 0.011, 10))
            prev = p
    for i in range(6):       # soğutucu ızgarası
        m.merge(g.chamfer_box(CARBON, (0.095, 0.009, 0.010), (0, 0.150 + 0.018 * i, z + 0.066), g.rot_x(25), 0.002))
    for i in range(3):
        m.merge(g.chamfer_box((LINE, LINE, WARM)[i], (0.016, 0.008, 0.005), (-0.024 + 0.024 * i, 0.300, z + 0.066), bevel=0.0015))
    return m


def head():
    """Köken boyunda; göz (0; 0,16; −0,10)."""
    m = g.Model()
    skin(m, RUBBER, Loft([(-0.02, 0.070, 0.074), (0.03, 0.072, 0.078), (0.07, 0.078, 0.086)]), na=36, ribs=4, depth=0.005)
    b = Loft([(0.030, 0.062, 0.075, 0, 0.008), (0.050, 0.092, 0.112, 0, 0.004), (0.095, 0.112, 0.138, 0, -0.002), (0.150, 0.122, 0.146, 0, 0.0), (0.205, 0.121, 0.144, 0, 0.004), (0.255, 0.104, 0.124, 0, 0.010),
              (0.290, 0.070, 0.086, 0, 0.014), (0.306, 0.028, 0.036, 0, 0.016), (0.309, 0.004, 0.005, 0, 0.016)], 2.3)
    skin(m, PLATE, b, 34, 56)
    # Siperlik: yüzün önü, altın kaplama; çevresinde karbon çerçeve
    plate(m, CARBON, b, 0.225, 0.665, 14, 166, 0.0075, 0.010, 18, 36, 0.30)
    plate(m, VISOR, b, 0.265, 0.625, 20, 160, 0.0125, 0.008, 20, 40, 0.34, 0.006)
    # Tepe ve yan levhalar
    plate(m, PEARL, b, 0.68, 0.93, 40, 140, 0.009, 0.010, 10, 18, 0.35)
    plate(m, PEARL, b, 0.42, 0.90, 236, 304, 0.009, 0.010, 14, 14, 0.35)
    plate(m, STRIPE, b, 0.70, 0.90, 82, 98, 0.0125, 0.005, 10, 4, 0.0)
    for s in (0, 1):
        A = (lambda a, c: (a, c)) if s == 0 else (lambda a, c: (180 - c, 180 - a))
        plate(m, PEARL, b, 0.26, 0.60, *A(-46, 6), 0.012, 0.012, 12, 12, 0.35)
        plate(m, CARBON, b, 0.10, 0.24, *A(30, 82), 0.012, 0.012, 6, 14, 0.4)      # çene solunum süzgeci
        a = A(-20, -20)[0]
        p, n = b.at(0.43, a, 0.013), b.normal(0.43, a)
        m.merge(g.tube(STEEL, p, g.add(p, g.mul(n, 0.010)), 0.024, 28))
        m.merge(g.tube(LINE, g.add(p, g.mul(n, 0.0101)), g.add(p, g.mul(n, 0.0115)), 0.015, 24))
        strip(m, LINE, b, line(0.655, A(24, 24)[0], 0.690, A(60, 60)[0], 8), 0.005, 0.0105)
    plate(m, CARBON, b, 0.09, 0.225, 84, 96, 0.016, 0.014, 5, 5, 0.1)
    return m


def upper_arm(sx):
    m = g.Model()
    L = J["upper"]
    b = Loft([(0.055, 0.030, 0.034), (0.030, 0.062, 0.064), (-0.02, 0.068, 0.070), (-0.09, 0.060, 0.064), (-0.17, 0.053, 0.058), (-0.23, 0.050, 0.054), (-L - 0.02, 0.048, 0.050)])
    skin(m, FABRIC, b, 18, 28, 0.0, 0.80)
    skin(m, RUBBER, b, na=28, v0=0.78, v1=1.0, ribs=4, depth=0.005)
    # Omuzluk: üst üste üç dilim (dışa bakar: açı 0)
    cap = Loft([(0.080, 0.018, 0.022, 0.012), (0.066, 0.060, 0.064, 0.012), (0.025, 0.086, 0.088, 0.010), (-0.030, 0.092, 0.092, 0.008), (-0.080, 0.084, 0.086, 0.006), (-0.12, 0.074, 0.076, 0.004)])
    plate(m, CARBON, cap, 0.52, 1.0, -78, 78, 0.000, 0.012, 8, 20, 0.45)
    plate(m, PLATE, cap, 0.28, 0.80, -88, 88, 0.007, 0.012, 10, 22, 0.35)
    plate(m, PEARL, cap, 0.03, 0.56, -96, 96, 0.014, 0.013, 12, 24, 0.25)
    strip(m, LINE, cap, line(0.615, -62, 0.615, 62, 16), 0.006, 0.0085)
    if sx < 0:               # sol kol: amber şerit
        plate(m, STRIPE, cap, 0.06, 0.55, -13, 13, 0.0165, 0.004, 12, 6)
    plate(m, PLATE, b, 0.42, 0.76, -62, 62, 0.010, 0.010, 10, 14, 0.4)
    if sx < 0:
        plate(m, STRIPE, b, 0.44, 0.74, -9, 9, 0.0125, 0.004, 8, 4)
    return mirrored(m, sx)


def forearm(sx):
    m = g.Model()
    L = J["fore"]
    b = Loft([(0.030, 0.044, 0.046), (0.0, 0.050, 0.052), (-0.05, 0.053, 0.056), (-0.12, 0.048, 0.050), (-0.20, 0.039, 0.041), (-L, 0.035, 0.037)])
    skin(m, RUBBER, b, na=28, v0=0.0, v1=0.28, ribs=4, depth=0.005)
    skin(m, FABRIC, b, 14, 28, 0.26, 1.0)
    # Dirsek kabı (arka: 270°), kolluk zırhı, bilek ekranı
    plate(m, PEARL, b, 0.02, 0.34, 222, 318, 0.013, 0.012, 8, 14, 0.45, 0.010)
    plate(m, PLATE, b, 0.38, 0.92, -70, 128, 0.013, 0.012, 14, 24, 0.22)
    plate(m, CARBON, b, 0.40, 0.90, 140, 278, 0.010, 0.010, 14, 18, 0.22)
    plate(m, PEARL, b, 0.42, 0.72, -38, 52, 0.021, 0.010, 10, 14, 0.4)
    strip(m, LINE, b, line(0.44, 76, 0.86, 70), 0.006, 0.0145)
    strip(m, LINE, b, line(0.78, -40, 0.78, 50, 12), 0.005, 0.0145)
    m.merge(g.tube(STEEL, (0, -L + 0.022, 0), (0, -L + 0.006, 0), 0.046, 32))
    return mirrored(m, sx)


def hand(sx):
    """Eldiven: hafif kıvrık parmaklar (elin içi içe ve arkaya bakar)."""
    m = g.Model()
    m.merge(pad(RUBBER, (0.040, 0.095, 0.082), (0, -0.050, 0), r=0.018))
    m.merge(pad(PLATE, (0.012, 0.070, 0.070), (0.022, -0.048, 0), r=0.0058))
    m.merge(g.chamfer_box(LINE, (0.003, 0.004, 0.046), (0.0288, -0.026, 0), bevel=0.001))
    for i in range(4):
        z = -0.029 + 0.0193 * i
        length = (0.031, 0.035, 0.033, 0.026)[i]
        p, a = (0.004, -0.095, z), 12.0
        for k in range(3):
            d = (-math.sin(math.radians(a)), -math.cos(math.radians(a)), 0)
            q = g.add(p, g.mul(d, length * (1.0, 0.75, 0.6)[k]))
            m.merge(g.tube(RUBBER, p, q, 0.0098 - 0.0007 * k, 12))
            m.merge(g.lathe(RUBBER, [(0.0104 * math.cos(math.radians(t)), 0.0104 * math.sin(math.radians(t))) for t in range(-90, 91, 30)], 12, closed=True, crease_deg=60), g.IDENTITY, q)
            if k == 0:
                c = g.mul(g.add(p, q), 0.5)
                m.merge(g.chamfer_box(PLATE, (0.008, 0.026, 0.015), g.add(c, (0.0085, 0, 0)), g.rot_z(-a), 0.003))
            p, a = q, a + 32.0
    p = (-0.004, -0.030, -0.040)
    for d, l in (((-0.35, -0.75, -0.55), 0.036), ((-0.5, -0.85, -0.12), 0.030)):
        q = g.add(p, g.mul(g.norm(d), l))
        m.merge(g.tube(RUBBER, p, q, 0.0115, 12))
        m.merge(g.lathe(RUBBER, [(0.0118 * math.cos(math.radians(t)), 0.0118 * math.sin(math.radians(t))) for t in range(-90, 91, 30)], 12, closed=True, crease_deg=60), g.IDENTITY, q)
        p = q
    return mirrored(m, sx)


def thigh(sx):
    m = g.Model()
    L = J["thigh"]
    b = Loft([(0.050, 0.068, 0.080), (0.0, 0.088, 0.100), (-0.08, 0.091, 0.102), (-0.20, 0.080, 0.088), (-0.32, 0.066, 0.072), (-0.39, 0.060, 0.066), (-L - 0.03, 0.058, 0.062)])
    skin(m, FABRIC, b, 22, 34, 0.0, 0.84)
    skin(m, RUBBER, b, na=34, v0=0.82, v1=1.0, ribs=4, depth=0.006)
    plate(m, PLATE, b, 0.24, 0.80, 22, 148, 0.013, 0.012, 16, 20, 0.35, 0.004)
    plate(m, PEARL, b, 0.30, 0.62, 44, 118, 0.026, 0.012, 10, 14, 0.5)
    plate(m, CARBON, b, 0.22, 0.72, -58, 14, 0.012, 0.012, 14, 14, 0.35)
    plate(m, CARBON, b, 0.34, 0.74, 205, 300, 0.009, 0.010, 12, 14, 0.4)
    strip(m, LINE, b, line(0.28, 18, 0.72, 18), 0.006, 0.0095)
    strip(m, STRIPE, b, line(0.66, 48, 0.70, 118, 10), 0.012, 0.0165)
    return mirrored(m, sx)


def shin(sx):
    m = g.Model()
    L = J["shin"]
    b = Loft([(0.035, 0.056, 0.060), (0.0, 0.059, 0.064), (-0.06, 0.059, 0.066, 0, 0.004), (-0.14, 0.062, 0.071, 0, 0.012), (-0.25, 0.052, 0.058, 0, 0.008), (-0.35, 0.043, 0.047, 0, 0.002), (-L - 0.01, 0.042, 0.046)])
    skin(m, RUBBER, b, na=34, v0=0.0, v1=0.28, ribs=4, depth=0.005)
    skin(m, FABRIC, b, 18, 34, 0.26, 1.0)
    # Dizlik, kaval zırhı, baldır
    plate(m, PEARL, b, 0.0, 0.27, 36, 144, 0.020, 0.014, 8, 16, 0.45, 0.014)
    plate(m, PLATE, b, 0.28, 0.94, 18, 162, 0.015, 0.013, 18, 22, 0.25, 0.006)
    plate(m, CARBON, b, 0.34, 0.80, 196, 344, 0.010, 0.010, 14, 20, 0.35)
    plate(m, PEARL, b, 0.36, 0.72, 62, 118, 0.029, 0.012, 12, 10, 0.55)
    for a in (34, 146):
        strip(m, LINE, b, line(0.36, a, 0.86, a), 0.006, 0.019)
    return mirrored(m, sx)


def foot(sx):
    """Köken ayak bileği (yerden 0,09 m); manyetik tabanlı çizme."""
    m = g.Model()
    skin(m, RUBBER, Loft([(0.050, 0.048, 0.052), (0.01, 0.051, 0.058), (-0.03, 0.053, 0.066, 0, -0.004)]), na=30, ribs=4, depth=0.004)
    m.merge(pad(PLATE, (0.104, 0.072, 0.150), (0, -0.036, 0.012), r=0.030, puff=0.004))
    m.merge(pad(PLATE, (0.108, 0.056, 0.175), (0, -0.044, -0.105), r=0.026, puff=0.006))
    m.merge(pad(PEARL, (0.096, 0.020, 0.085), (0, -0.018, -0.128), g.rot_x(-7), 0.009, 0.004))
    m.merge(pad(CARBON, (0.112, 0.036, 0.050), (0, -0.046, -0.178), r=0.016))
    m.merge(pad(PEARL, (0.090, 0.050, 0.020), (0, -0.034, 0.088), r=0.009))
    m.merge(pad(RUBBER, (0.114, 0.020, 0.300), (0, -0.079, -0.058), r=0.009))
    for s in (1, -1):
        m.merge(g.chamfer_box(LINE, (0.003, 0.005, 0.130), (s * 0.0572, -0.070, -0.060), bevel=0.001))
    for z in (-0.16, -0.11, 0.04):
        m.merge(g.chamfer_box(STEEL, (0.070, 0.003, 0.026), (0, -0.0890, z), bevel=0.001))
    return mirrored(m, sx)


def handheld():
    """Oyun kumandası (köken ortası, tuşlar +Y, oyuncu +Z)."""
    m = g.Model()
    m.merge(mm.yastik(mm.LEATHER_CREAM, (0.120, 0.030, 0.062), r=0.014))
    for s in (1, -1):
        m.merge(mm.yastik(mm.LEATHER_CREAM, (0.040, 0.028, 0.085), (s * 0.058, -0.006, 0.020), g.rot_y(s * 14), 0.0135))
        m.merge(g.tube(mm.TRIM, (s * 0.030, 0.012, 0.012), (s * 0.030, 0.026, 0.012), 0.009, 14))
    for i, (x, z) in enumerate(((0.052, -0.022), (0.052, 0.0), (0.063, -0.011), (0.041, -0.011))):
        m.merge(g.tube(mm.KEYS[i], (x, 0.013, z), (x, 0.0175, z), 0.0042, 12))
    m.merge(g.chamfer_box(LINE, (0.034, 0.003, 0.004), (0, 0.0158, -0.014), bevel=0.001))
    return m


def build():
    parts = {"hips": hips(), "chest": chest(), "head": head(), "handheld": handheld()}
    for side, sx in (("l", -1), ("r", 1)):
        parts.update({"upperarm_" + side: upper_arm(sx), "forearm_" + side: forearm(sx), "hand_" + side: hand(sx),
                      "thigh_" + side: thigh(sx), "shin_" + side: shin(sx), "foot_" + side: foot(sx)})
    return parts


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    for name, model in build().items():
        g.write_glb(model, os.path.join(OUT, name + ".glb"), name, welded=True)
