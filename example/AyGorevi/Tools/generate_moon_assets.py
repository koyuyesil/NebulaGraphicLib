"""Ay Görevi varlıklarını üretir: yordamsal 3B modeller (glTF 2.0 ikili, .glb), gök cisimleri ve yıldız kataloğu (CSV).

Kullanım (proje klasöründen):
    python Tools/generate_moon_assets.py                    # modeller -> Assets/Models/AyGorevi/ ve GokCisimleri/
    python Tools/generate_moon_assets.py --bsc bsc5.dat.gz  # + yıldızlar -> Assets/Sky/bsc5_stars.csv

Modeller tamamen koddan üretilir (dış dosya yok): katı cisimler düzlemsel çokgenler, dönel yüzeyler (lathe) ve
gürültüyle biçimlenmiş ikosferlerden kurulur. Birim metre, +Y yukarı, ön −Z (motorun kuralı).
glTF 2.0 belirtimi (Khronos): renk çarpanları doğrusal uzaydadır; yayılım şiddeti KHR_materials_emissive_strength ile.
Yıldızlar: Yale Bright Star Catalogue, 5. bs. (Hoffleit & Warren 1991), J2000 konumları, V kadirleri ve B−V renk
indisleri; bayt düzeni katalog ReadMe'sindeki gibidir.
"""

import argparse
import gzip
import json
import math
import os
import random
import struct

# ---------------------------------------------------------------------------------------------------------------------
# Vektör yardımcıları
# ---------------------------------------------------------------------------------------------------------------------

def add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def mul(a, s): return (a[0] * s, a[1] * s, a[2] * s)
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def length(a): return math.sqrt(dot(a, a))
def norm(a):
    l = length(a)
    return (a[0] / l, a[1] / l, a[2] / l) if l > 0 else (0.0, 1.0, 0.0)


def rot_y(deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return ((c, 0, s), (0, 1, 0), (-s, 0, c))


def rot_x(deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return ((1, 0, 0), (0, c, -s), (0, s, c))


def rot_z(deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return ((c, -s, 0), (s, c, 0), (0, 0, 1))


def mat_mul(a, b):
    return tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)) for i in range(3))


def apply(m, v):
    return (m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2], m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
            m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2])


IDENTITY = ((1, 0, 0), (0, 1, 0), (0, 0, 1))


def basis_from_axis(axis):
    """+Y'yi verilen eksene çeviren dönme matrisi (sütunları: x, eksen, z)."""
    y = norm(axis)
    helper = (1.0, 0.0, 0.0) if abs(y[0]) < 0.9 else (0.0, 0.0, 1.0)
    x = norm(cross(y, helper))
    z = cross(x, y)
    return ((x[0], y[0], z[0]), (x[1], y[1], z[1]), (x[2], y[2], z[2]))


def srgb_to_linear(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4

# ---------------------------------------------------------------------------------------------------------------------
# Mesh kurucu: malzeme başına bir glTF primitive'i
# ---------------------------------------------------------------------------------------------------------------------

class Material:
    def __init__(self, name, srgb, metallic, roughness, emissive=None, emissive_strength=0.0, double_sided=False):
        self.name = name
        self.base = [srgb_to_linear(c) for c in srgb] + [1.0]
        self.metallic = metallic
        self.roughness = roughness
        self.emissive = [srgb_to_linear(c) for c in emissive] if emissive else None
        self.emissive_strength = emissive_strength
        self.double_sided = double_sided
        self.maps = None         # {'base','orm','normal'}: GLB'ye göreli doku yolları (vehicle_textures.attach)
        self.alpha = None        # 0-1: yarı saydam (glTF alphaMode BLEND; cam)
        self.screen = None       # canlı ekran: (görüntü adı "display:…", sol üst köşe, sağa kenar, aşağı kenar); UV 0-1 ekranı kaplar
        self.uv_metres = 1.0     # dokunun bir tekrarının yüzeydeki boyu


class Model:
    def __init__(self):
        self.parts = {}   # malzeme adı -> (Material, konumlar, normaller, dizinler)
        self.order = []

    def _part(self, mat):
        if mat.name not in self.parts:
            self.parts[mat.name] = (mat, [], [], [])
            self.order.append(mat.name)
        return self.parts[mat.name]

    def tri(self, mat, a, b, c, na=None, nb=None, nc=None, outward=None):
        """Üçgen ekler. outward verilirse diziliş dışa bakacak (saat yönü tersine) biçimde düzeltilir."""
        face = cross(sub(b, a), sub(c, a))
        if length(face) < 1e-12:
            return
        ref = outward if outward is not None else (na if na is not None else face)
        if dot(face, ref) < 0:
            b, c = c, b
            nb, nc = nc, nb
        fn = norm(cross(sub(b, a), sub(c, a)))
        _, P, N, I = self._part(mat)
        base = len(P)
        for p, n in ((a, na), (b, nb), (c, nc)):
            P.append(p)
            N.append(norm(n) if n is not None else fn)
        I.extend((base, base + 1, base + 2))

    def poly(self, mat, pts, outward):
        """Düzlemsel dışbükey çokgen (yelpaze üçgenleme), düz normal."""
        n = norm(outward)
        for i in range(1, len(pts) - 1):
            self.tri(mat, pts[0], pts[i], pts[i + 1], n, n, n, outward=n)

    def merge(self, other, m=IDENTITY, t=(0, 0, 0)):
        for name in other.order:
            mat, P, N, I = other.parts[name]
            _, P2, N2, I2 = self._part(mat)
            base = len(P2)
            P2.extend(add(apply(m, p), t) for p in P)
            N2.extend(norm(apply(m, n)) for n in N)
            I2.extend(base + i for i in I)

# ---------------------------------------------------------------------------------------------------------------------
# Biçim üreticileri (hepsi yeni bir Model döndürür; yerleştirme merge ile)
# ---------------------------------------------------------------------------------------------------------------------

def chamfer_box(mat, size, center=(0, 0, 0), m=IDENTITY, bevel=0.03):
    """Kenarları 45° pahlı kutu: 6 yüz, 12 kenar şeridi, 8 köşe üçgeni. Pah, kenarda ışığı yakalayan ince yüzey verir."""
    h = [s / 2 for s in size]
    b = min(bevel, 0.2 * min(size))
    out = Model()

    def corner(s, k):   # s köşesinin k eksenli yüzdeki noktası
        return tuple(s[i] * (h[i] if i == k else h[i] - b) for i in range(3))
    for k in range(3):
        i, j = (k + 1) % 3, (k + 2) % 3
        for sk in (1, -1):
            pts = []
            for si, sj in ((1, 1), (-1, 1), (-1, -1), (1, -1)):
                s = [0, 0, 0]
                s[k], s[i], s[j] = sk, si, sj
                pts.append(corner(s, k))
            out.poly(mat, pts, tuple(sk if q == k else 0 for q in range(3)))
        for si in (1, -1):       # k eksenine koşut kenarlar
            for sj in (1, -1):
                lo, hi = [0, 0, 0], [0, 0, 0]
                lo[i] = hi[i] = si
                lo[j] = hi[j] = sj
                lo[k], hi[k] = -1, 1
                n = [0, 0, 0]
                n[i], n[j] = si, sj
                out.poly(mat, [corner(lo, i), corner(hi, i), corner(hi, j), corner(lo, j)], tuple(n))
    for sx in (1, -1):
        for sy in (1, -1):
            for sz in (1, -1):
                s = (sx, sy, sz)
                out.poly(mat, [corner(s, 0), corner(s, 1), corner(s, 2)], s)
    res = Model()
    res.merge(out, m, center)
    return res


def box(mat, size, center=(0, 0, 0), m=IDENTITY):
    hx, hy, hz = size[0] / 2, size[1] / 2, size[2] / 2
    out = Model()
    faces = [((1, 0, 0), [(hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz), (hx, -hy, hz)]),
             ((-1, 0, 0), [(-hx, -hy, hz), (-hx, hy, hz), (-hx, hy, -hz), (-hx, -hy, -hz)]),
             ((0, 1, 0), [(-hx, hy, -hz), (-hx, hy, hz), (hx, hy, hz), (hx, hy, -hz)]),
             ((0, -1, 0), [(-hx, -hy, hz), (-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz)]),
             ((0, 0, 1), [(-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)]),
             ((0, 0, -1), [(hx, -hy, -hz), (-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz)])]
    for n, pts in faces:
        out.poly(mat, pts, n)
    res = Model()
    res.merge(out, m, center)
    return res


def prism(mat, sides, r_bottom, r_top, y0, y1, phase_deg=0.0, cap_top=True, cap_bottom=True):
    """Düz yüzlü kesik piramit / prizma (dik eksen Y)."""
    out = Model()
    ring = lambda r, y: [(r * math.cos(math.radians(phase_deg + 360.0 * i / sides)), y,
                          r * math.sin(math.radians(phase_deg + 360.0 * i / sides))) for i in range(sides)]
    lo, hi = ring(r_bottom, y0), ring(r_top, y1)
    for i in range(sides):
        j = (i + 1) % sides
        mid = mul(add(add(lo[i], lo[j]), add(hi[i], hi[j])), 0.25)
        n = norm(cross(sub(lo[j], lo[i]), sub(hi[i], lo[i])))
        if dot(n, (mid[0], 0.0, mid[2])) < 0:
            n = mul(n, -1)
        out.poly(mat, [lo[i], lo[j], hi[j], hi[i]], n)
    if cap_top:
        out.poly(mat, hi, (0, 1, 0))
    if cap_bottom:
        out.poly(mat, lo[::-1], (0, -1, 0))
    return out


def lathe(mat, profile, segments=32, closed=True, crease_deg=35.0):
    """Dönel yüzey: profil (r, y) noktaları Y ekseni etrafında döndürülür.
    closed=True: profil kapalı bir halka (katı cisim, kalınlıklı); normaller profil yönünden.
    Profil saat yönü tersine (r sağa, y yukarı) verilirse dış normal (dy, −dr) olur."""
    pts = list(profile)
    if closed:
        area = sum(pts[i][0] * pts[(i + 1) % len(pts)][1] - pts[(i + 1) % len(pts)][0] * pts[i][1] for i in range(len(pts)))
        if area < 0:
            pts.reverse()    # saat yönü tersine: dış normal (dy, −dr)
    n = len(pts)
    seg_count = n if closed else n - 1
    seg_normals = []
    for i in range(seg_count):
        (r0, y0), (r1, y1) = pts[i], pts[(i + 1) % n]
        dr, dy = r1 - r0, y1 - y0
        l = math.hypot(dr, dy) or 1.0
        seg_normals.append((dy / l, -dr / l))
    cos_crease = math.cos(math.radians(crease_deg))

    def end_normal(seg, at_start):
        k = seg - 1 if at_start else seg + 1
        if not closed and (k < 0 or k >= seg_count):
            return seg_normals[seg]
        k %= seg_count
        a, b = seg_normals[seg], seg_normals[k]
        if a[0] * b[0] + a[1] * b[1] >= cos_crease:
            s = (a[0] + b[0], a[1] + b[1])
            l = math.hypot(*s) or 1.0
            return (s[0] / l, s[1] / l)
        return a

    out = Model()
    for s in range(seg_count):
        (r0, y0), (r1, y1) = pts[s], pts[(s + 1) % n]
        n0, n1 = end_normal(s, True), end_normal(s, False)
        for j in range(segments):
            a0 = 2 * math.pi * j / segments
            a1 = 2 * math.pi * (j + 1) / segments
            P = lambda r, y, a: (r * math.cos(a), y, r * math.sin(a))
            Nn = lambda nn, a: (nn[0] * math.cos(a), nn[1], nn[0] * math.sin(a))
            p00, p01, p10, p11 = P(r0, y0, a0), P(r0, y0, a1), P(r1, y1, a0), P(r1, y1, a1)
            q00, q01, q10, q11 = Nn(n0, a0), Nn(n0, a1), Nn(n1, a0), Nn(n1, a1)
            out.tri(mat, p00, p01, p11, q00, q01, q11)
            out.tri(mat, p00, p11, p10, q00, q11, q10)
    return out


def tube(mat, p0, p1, radius, segments=10, caps=True):
    """İki nokta arasında silindir (çubuk, payanda)."""
    axis = sub(p1, p0)
    h = length(axis)
    prof = [(0.0, 0.0), (radius, 0.0), (radius, h), (0.0, h)] if caps else [(radius, 0.0), (radius, h)]
    part = lathe(mat, prof, segments, closed=caps)
    res = Model()
    res.merge(part, basis_from_axis(axis), p0)
    return res


def cone(mat, p0, p1, r0, r1, segments=12):
    axis = sub(p1, p0)
    h = length(axis)
    part = lathe(mat, [(0.0, 0.0), (r0, 0.0), (r1, h), (0.0, h)], segments)
    res = Model()
    res.merge(part, basis_from_axis(axis), p0)
    return res


def dish(mat, radius, depth, thickness, segments=32, rings=8):
    """Parabolik çanak (ekseni +Y), kalınlıklı kapalı profil."""
    prof = []
    for i in range(rings + 1):
        r = radius * i / rings
        prof.append((r, depth * (r / radius) ** 2))            # iç (üst) yüzey
    # Kapalı profil: dış (alt) yüzey merkezden kenara, iç (üst) yüzey kenardan merkeze
    loop = [(r, y - thickness) for r, y in prof] + [(r, y) for r, y in reversed(prof)]
    return lathe(mat, loop, segments, closed=True, crease_deg=60.0)

# ---------------------------------------------------------------------------------------------------------------------
# Gürültü (kayalar): değer gürültüsü + fraktal toplam (Perlin 1985 "An Image Synthesizer" fBm fikri)
# ---------------------------------------------------------------------------------------------------------------------

def hash3(i, j, k, seed):
    h = (i * 374761393 + j * 668265263 + k * 2147483647 + seed * 144665) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0


def value_noise(p, seed):
    x, y, z = p
    i, j, k = math.floor(x), math.floor(y), math.floor(z)
    fx, fy, fz = x - i, y - j, z - k
    s = lambda t: t * t * (3 - 2 * t)
    ux, uy, uz = s(fx), s(fy), s(fz)
    acc = 0.0
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                w = (ux if dx else 1 - ux) * (uy if dy else 1 - uy) * (uz if dz else 1 - uz)
                acc += w * hash3(i + dx, j + dy, k + dz, seed)
    return acc * 2.0 - 1.0


def fbm(p, seed, octaves=5):
    total, amp, freq = 0.0, 0.5, 1.0
    for o in range(octaves):
        total += amp * value_noise(mul(p, freq), seed + o * 17)
        amp *= 0.5
        freq *= 2.03
    return total


def icosphere(subdiv):
    t = (1 + math.sqrt(5)) / 2
    verts = [norm(v) for v in [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t), (0, -1, -t), (0, 1, -t),
                                (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1)]]
    faces = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2), (10, 7, 6), (7, 1, 8),
             (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7), (9, 8, 1)]
    for _ in range(subdiv):
        cache = {}

        def mid(a, b):
            key = (min(a, b), max(a, b))
            if key not in cache:
                cache[key] = len(verts)
                verts.append(norm(mul(add(verts[a], verts[b]), 0.5)))
            return cache[key]
        nf = []
        for a, b, c in faces:
            ab, bc, ca = mid(a, b), mid(b, c), mid(c, a)
            nf += [(a, ab, ca), (b, bc, ab), (c, ca, bc), (ab, bc, ca)]
        faces = nf
    return verts, faces


def rock(mat, seed):
    """Kaya: gürültüyle biçimlenmiş, altı düzleştirilmiş ikosfer (yarıçap ~1)."""
    rnd = random.Random(seed)
    verts, faces = icosphere(3)
    stretch = (rnd.uniform(0.8, 1.3), rnd.uniform(0.6, 0.9), rnd.uniform(0.8, 1.3))
    pos = []
    for v in verts:
        d = 1.0 + 0.32 * fbm(mul(v, 1.7), seed) + 0.08 * fbm(mul(v, 6.0), seed + 99)
        p = (v[0] * d * stretch[0], v[1] * d * stretch[1], v[2] * d * stretch[2])
        # Kırık yüzeyler: birkaç düzlemle kesme (kayanın köşeli görünmesi)
        p = (p[0], max(p[1], -0.35), p[2])
        pos.append(p)
    for _ in range(3):
        n = norm((rnd.uniform(-1, 1), rnd.uniform(-0.2, 1), rnd.uniform(-1, 1)))
        lim = rnd.uniform(0.7, 0.95)
        pos = [sub(p, mul(n, dot(p, n) - lim)) if dot(p, n) > lim else p for p in pos]
    # Düzgün normaller: yüz normallerinin köşelerde ortalaması
    acc = [(0.0, 0.0, 0.0)] * len(pos)
    for a, b, c in faces:
        fn = cross(sub(pos[b], pos[a]), sub(pos[c], pos[a]))
        acc[a], acc[b], acc[c] = add(acc[a], fn), add(acc[b], fn), add(acc[c], fn)
    out = Model()
    for a, b, c in faces:
        out.tri(mat, pos[a], pos[b], pos[c], acc[a], acc[b], acc[c], outward=add(add(verts[a], verts[b]), verts[c]))
    return out

def stone(mat, seed, subdiv):
    """Kaya alanının köşeli taşı (yarıçap ~1): rastgele düzlemlerin sınırladığı dışbükey çokyüzlü + ince gürültü, altı gömülü."""
    rnd = random.Random(seed)
    verts, faces = icosphere(subdiv)
    planes = [(norm((rnd.gauss(0, 1), rnd.gauss(0, 1), rnd.gauss(0, 1))), rnd.uniform(0.62, 0.95)) for _ in range(15)]
    stretch = (rnd.uniform(0.85, 1.2), rnd.uniform(0.6, 0.95), rnd.uniform(0.75, 1.1))
    pos = []
    for v in verts:
        r = 1.08
        for n, lim in planes:
            c = dot(n, v)
            if c > 1e-3:
                r = min(r, lim / c)
        r += 0.07 * fbm(mul(v, 2.5), seed) + 0.03 * fbm(mul(v, 7.0), seed + 99)
        pos.append((v[0] * r * stretch[0], max(v[1] * r * stretch[1], -0.4), v[2] * r * stretch[2]))
    out = Model()
    for a, b, c in faces:
        fn = cross(sub(pos[b], pos[a]), sub(pos[c], pos[a]))
        if dot(fn, fn) < 1e-12:
            continue
        out.tri(mat, pos[a], pos[b], pos[c], fn, fn, fn, outward=add(add(verts[a], verts[b]), verts[c]))
    return out


# ---------------------------------------------------------------------------------------------------------------------
# Malzemeler
# ---------------------------------------------------------------------------------------------------------------------

GOLD = Material("altin_folyo", (0.86, 0.66, 0.26), 1.0, 0.36)
SILVER = Material("gumus", (0.80, 0.81, 0.83), 0.9, 0.28)
PANEL = Material("gri_panel", (0.62, 0.63, 0.65), 0.25, 0.55)
DARK = Material("koyu_metal", (0.16, 0.16, 0.17), 0.85, 0.42)
BLACK = Material("siyah", (0.05, 0.05, 0.05), 0.0, 0.85)
WINDOW = Material("cam", (0.02, 0.03, 0.05), 0.0, 0.06, emissive=(0.45, 0.7, 1.0), emissive_strength=0.15)
WHITE = Material("beyaz_kaplama", (0.88, 0.88, 0.86), 0.05, 0.6)
ORANGE = Material("turuncu", (0.95, 0.45, 0.08), 0.0, 0.5)
SOLAR = Material("gunes_hucresi", (0.06, 0.09, 0.22), 0.55, 0.22)
LAMP_GREEN = Material("isik_yesil", (0.2, 1.0, 0.45), 0.0, 0.4, emissive=(0.2, 1.0, 0.45), emissive_strength=3.0)
LAMP_AMBER = Material("isik_amber", (1.0, 0.65, 0.15), 0.0, 0.4, emissive=(1.0, 0.65, 0.15), emissive_strength=4.0)
LAMP_RED = Material("isik_kirmizi", (1.0, 0.1, 0.05), 0.0, 0.4, emissive=(1.0, 0.1, 0.05), emissive_strength=4.0)
WARM_WINDOW = Material("sicak_pencere", (0.05, 0.04, 0.03), 0.0, 0.1, emissive=(1.0, 0.78, 0.5), emissive_strength=2.0)
CONCRETE = Material("sinterlenmis_regolit", (0.47, 0.46, 0.44), 0.0, 0.92)
PAINT_WHITE = Material("boya_beyaz", (0.92, 0.92, 0.9), 0.0, 0.7)
ROCK = Material("kaya", (0.40, 0.39, 0.37), 0.0, 0.95)
REGOLITH = Material("regolit", (0.42, 0.41, 0.39), 0.0, 0.97)
REGOLITH_DARK = Material("regolit_koyu", (0.33, 0.32, 0.31), 0.0, 0.98)
RUBBER = Material("teker", (0.22, 0.22, 0.22), 0.3, 0.75)

# ---------------------------------------------------------------------------------------------------------------------
# Modeller
# ---------------------------------------------------------------------------------------------------------------------

def lander():
    """İniş modülü. Orijin gövde merkezi (çarpışma küresi r = 1,5 m); ayak tabanları y = −1,5; burun +Y, ön −Z."""
    m = Model()
    # İniş katı: sekizgen prizma (altın folyo), alt kapak koyu
    m.merge(prism(GOLD, 8, 1.05, 1.05, -0.75, 0.05, phase_deg=22.5))
    m.merge(prism(DARK, 8, 0.95, 0.95, -0.80, -0.75, phase_deg=22.5, cap_top=False))
    # Folyo kıvrımları: yan yüzlerde ince yatay şeritler
    for y in (-0.55, -0.3, -0.05):
        m.merge(prism(GOLD, 8, 1.07, 1.07, y - 0.012, y + 0.012, phase_deg=22.5))
    # Çıkış katı: altıgen kesik gövde (gri panel), üstte kenet tüneli
    m.merge(prism(PANEL, 6, 0.86, 0.68, 0.05, 1.0, phase_deg=0.0))
    m.merge(prism(SILVER, 6, 0.88, 0.88, 0.05, 0.12, phase_deg=0.0))
    m.merge(tube(PANEL, (0, 1.0, 0), (0, 1.22, 0), 0.32, 20))
    m.merge(tube(DARK, (0, 1.22, 0), (0, 1.26, 0), 0.26, 20))
    # Ön pencereler: ön yüzün (−Z yönündeki yüzler) üzerinde iki üçgen pencere
    # Ön yüz (−Z) düzlemi: kenar orta uzaklığı a(y) = cos 30° · r(y), r: 0,86 → 0,68 (y: 0,05 → 1,0)
    apothem = lambda y: math.cos(math.radians(30)) * (0.86 + (0.68 - 0.86) * (y - 0.05) / 0.95)
    lean = math.degrees(math.atan(math.cos(math.radians(30)) * (0.86 - 0.68) / 0.95))
    face_n = (0.0, math.sin(math.radians(lean)), -math.cos(math.radians(lean)))
    on_face = lambda x, y, lift=0.012: add((x, y, -apothem(y)), mul(face_n, lift))
    for side in (-1, 1):
        m.poly(WINDOW, [on_face(0.06 * side, 0.55), on_face(0.30 * side, 0.55), on_face(0.18 * side, 0.85)], face_n)
    # Ön kapak (giriş)
    m.merge(box(DARK, (0.45, 0.42, 0.03), on_face(0.0, 0.3, 0.02), rot_x(lean)))
    # Tepki denetim (RCS) dörtlüleri: çıkış katının köşegenlerinde, 4 küçük nozul
    for k in range(4):
        ang = math.radians(45 + 90 * k)
        c = (0.9 * math.cos(ang), 0.72, 0.9 * math.sin(ang))
        m.merge(box(DARK, (0.16, 0.16, 0.16), c))
        out = (math.cos(ang), 0.0, math.sin(ang))
        tang = (-math.sin(ang), 0.0, math.cos(ang))
        for d in ((0, 1, 0), (0, -1, 0), tang, mul(tang, -1)):
            base = add(c, mul(d, 0.08))
            m.merge(cone(SILVER, base, add(base, mul(d, 0.12)), 0.025, 0.05, 8))
        m.merge(tube(SILVER, add(c, mul(out, -0.1)), add(c, mul(out, -0.25)), 0.03, 6))
    # Anten direği ve çanak (arka sağ)
    m.merge(tube(SILVER, (0.45, 1.0, 0.35), (0.55, 1.55, 0.45), 0.025, 6))
    d = dish(SILVER, 0.32, 0.08, 0.015, 24, 6)
    m.merge(d, mat_mul(rot_y(-30), rot_x(-35)), (0.55, 1.55, 0.45))
    m.merge(tube(DARK, (0.55, 1.55, 0.45), (0.55, 1.72, 0.33), 0.012, 6))
    # İniş motoru çanı (kalınlıklı dönel profil) ve boğaz
    m.merge(lathe(DARK, [(0.17, -0.80), (0.20, -0.78), (0.47, -1.22), (0.44, -1.22)], 28, closed=True, crease_deg=20))
    m.merge(tube(BLACK, (0, -0.80, 0), (0, -0.76, 0), 0.17, 16))
    # Bacaklar: köşegenlerde ana payanda + iki yan payanda + ayak tabanı + temas sondası
    for k in range(4):
        ang = math.radians(45 + 90 * k)
        u = (math.cos(ang), 0.0, math.sin(ang))
        t = (-math.sin(ang), 0.0, math.cos(ang))
        top = add(mul(u, 0.98), (0, -0.05, 0))
        foot = add(mul(u, 1.72), (0, -1.42, 0))
        m.merge(tube(SILVER, top, foot, 0.05, 10))
        knee = add(mul(top, 0.25), mul(foot, 0.75))
        for s in (-1, 1):
            anchor = add(add(mul(u, 0.92), mul(t, 0.42 * s)), (0, -0.72, 0))
            m.merge(tube(SILVER, anchor, knee, 0.03, 8))
        m.merge(tube(GOLD, add(mul(u, 0.9), (0, -0.74, 0)), knee, 0.035, 8))
        pad = lathe(SILVER, [(0.0, -1.5), (0.30, -1.5), (0.33, -1.44), (0.28, -1.40), (0.0, -1.40)][::-1], 20, closed=True, crease_deg=40)
        m.merge(pad, IDENTITY, (foot[0], 0, foot[2]))
    # Merdiven: ön sol bacakta
    ang = math.radians(225)
    u = (math.cos(ang), 0.0, math.sin(ang))
    t = (-math.sin(ang), 0.0, math.cos(ang))
    top = add(mul(u, 0.98), (0, -0.05, 0))
    foot = add(mul(u, 1.72), (0, -1.42, 0))
    for s in (-1, 1):
        m.merge(tube(SILVER, add(add(top, mul(t, 0.16 * s)), mul(u, 0.04)), add(add(foot, mul(t, 0.16 * s)), (0, 0.2, 0)), 0.015, 6))
    for i in range(1, 7):
        f = i / 7.0
        p = add(mul(add(top, mul(u, 0.04)), 1 - f), mul(add(foot, (0, 0.2, 0)), f))
        m.merge(tube(SILVER, add(p, mul(t, -0.16)), add(p, mul(t, 0.16)), 0.012, 6))
    return m


def orion():
    """Artemis görevlerinin Orion uzay aracı (yörünge hali): mürettebat modülü + modül adaptörü + Avrupa servis modülü,
    dört güneş paneli kanadı, ana motor. Eksen +Y burun (kenetlenme halkası), −Y motor; orijin ısı kalkanı düzlemi.
    Ölçüler NASA "Orion Reference Guide" (2022): kapsül taban çapı 5,02 m, yüksekliği 3,3 m, yan duvar açısı 32,5°;
    servis modülü çapı ~4,1 m, boyu ~4 m; kanat açıklığı ~19 m. Görsel model: ayrıntı düzeyi yaklaşık, ölçüler gerçek."""
    m = Model()
    # Mürettebat modülü: kesik koni (32,5° yan duvar), tepe tüneli ve kenetlenme halkası (NDS)
    base_r, top_r = 2.51, 0.95
    cone_h = (base_r - top_r) / math.tan(math.radians(32.5))
    m.merge(lathe(SILVER, [(0.0, 0.0), (base_r, 0.0), (base_r, 0.12), (top_r, 0.12 + cone_h), (0.0, 0.12 + cone_h)], 48, closed=True, crease_deg=30))
    top = 0.12 + cone_h
    m.merge(tube(PANEL, (0, top, 0), (0, top + 0.45, 0), 0.62, 32))
    m.merge(tube(DARK, (0, top + 0.45, 0), (0, top + 0.55, 0), 0.72, 32))
    # Pencereler: dört yan pencere (yan duvar üzerinde)
    lean = 32.5
    for k in range(4):
        ang = math.radians(25 + 90 * k)
        y = 1.2
        r = base_r - (y - 0.12) * math.tan(math.radians(lean)) + 0.012
        out = (math.cos(math.radians(lean)) * math.cos(ang), math.sin(math.radians(lean)), math.cos(math.radians(lean)) * math.sin(ang))
        c = (r * math.cos(ang), y, r * math.sin(ang))
        m.merge(box(WINDOW, (0.32, 0.30, 0.02), c, mat_mul(rot_y(-math.degrees(ang) - 90), rot_x(-(90 - lean)))))
    # Isı kalkanı kenarı (koyu), modül adaptörü (beyaz kesik koni)
    m.merge(tube(DARK, (0, -0.12, 0), (0, 0.0, 0), 2.53, 48))
    m.merge(prism(WHITE, 32, 2.05, 2.45, -0.95, -0.12))
    # Avrupa servis modülü: silindir, altın folyo kuşak, radyatör panelleri
    m.merge(prism(PANEL, 32, 2.05, 2.05, -4.2, -0.95))
    m.merge(prism(GOLD, 32, 2.07, 2.07, -3.0, -2.2))
    for k in range(8):
        ang = math.radians(22.5 + 45 * k)
        c = (2.08 * math.cos(ang), -1.7, 2.08 * math.sin(ang))
        m.merge(box(WHITE, (0.9, 1.1, 0.03), c, rot_y(-math.degrees(ang) - 90)))
    m.merge(prism(DARK, 32, 1.6, 1.6, -4.35, -4.2))
    # Ana motor (OMS-E) çanı ve sekiz yardımcı itici
    m.merge(lathe(DARK, [(0.22, -4.35), (0.26, -4.38), (0.62, -5.6), (0.58, -5.6)], 32, closed=True, crease_deg=20))
    for k in range(8):
        ang = math.radians(45 * k)
        b = (1.35 * math.cos(ang), -4.35, 1.35 * math.sin(ang))
        m.merge(cone(DARK, b, add(b, (0, -0.35, 0)), 0.06, 0.13, 10))
    # Güneş paneli kanatları: dört kanat (X düzeni), her biri üç panel, kol (boom) ile gövdeye bağlı
    for k in range(4):
        ang = math.radians(45 + 90 * k)
        u = (math.cos(ang), 0.0, math.sin(ang))
        t = (-math.sin(ang), 0.0, math.cos(ang))
        root = add(mul(u, 2.07), (0, -2.0, 0))
        m.merge(tube(SILVER, root, add(root, mul(u, 0.7)), 0.06, 8))
        rot = rot_y(-math.degrees(ang))
        for i in range(3):
            c = add(add(root, mul(u, 0.7 + 1.1 + 2.25 * i)), (0, 0, 0))
            m.merge(box(SOLAR, (2.2, 0.03, 2.0), c, rot))
            m.merge(box(SILVER, (2.24, 0.045, 0.05), add(c, mul(t, 1.0)), rot))
            m.merge(box(SILVER, (2.24, 0.045, 0.05), add(c, mul(t, -1.0)), rot))
    return m


def landing_pad():
    """İniş pisti: sinterlenmiş regolit sekizgen (r 7,5 m), işaretler ve kenar lambaları. Orijin pist merkezi, yüzey y = 0."""
    m = Model()
    m.merge(prism(CONCRETE, 8, 7.7, 7.5, -0.3, 0.04, phase_deg=22.5))
    # Halka işareti (yeşil ışıklı) ve "artı" işareti
    m.merge(lathe(LAMP_GREEN, [(5.4, 0.046), (6.0, 0.046), (6.0, 0.052), (5.4, 0.052)], 64, closed=True, crease_deg=10))
    m.merge(box(PAINT_WHITE, (4.0, 0.012, 0.5), (0, 0.046, 0)))
    m.merge(box(PAINT_WHITE, (0.5, 0.012, 4.0), (0, 0.046, 0)))
    for k in range(8):
        ang = math.radians(22.5 + 45 * k)
        p = (7.1 * math.cos(ang), 0.0, 7.1 * math.sin(ang))
        m.merge(tube(DARK, add(p, (0, 0.04, 0)), add(p, (0, 0.5, 0)), 0.05, 8))
        m.merge(tube(LAMP_AMBER, add(p, (0, 0.5, 0)), add(p, (0, 0.62, 0)), 0.08, 10))
    return m


def crater():
    """Krater kenarı (birim yarıçap): içte hafif çukur taban, kenarda sırt, dışta yumuşak etek. Görsel; dikey ölçek ayrı."""
    m = Model()
    prof = [(0.55, 0.02), (0.78, 0.06), (0.92, 0.13), (1.0, 0.15), (1.1, 0.11), (1.3, 0.04), (1.55, 0.0)]
    # Açık profil: üst yüzey (normaller yukarı/dışa); alt kapatılmaz (yüzeyin üstünde durur)
    top = lathe(REGOLITH, prof[::-1], 48, closed=False, crease_deg=80)
    m.merge(top)
    m.merge(lathe(REGOLITH_DARK, [(0.55, 0.021), (0.0, 0.016)], 48, closed=False))
    return m


def habitat():
    """Yüzey yaşam modülü: yatay silindir gövde (r 2 m, 7 m), kubbe uçlar, hava kilidi, pencereler, ayaklar."""
    m = Model()
    hull = Model()
    prof = [(0.0, -3.5 - 2.0)]
    for i in range(1, 9):
        a = math.radians(90 - 90 * i / 8)
        prof.append((2.0 * math.cos(a), -3.5 - 2.0 * math.sin(a)))
    for i in range(0, 9):
        a = math.radians(90 * i / 8)
        prof.append((2.0 * math.cos(a), 3.5 + 2.0 * math.sin(a)))
    hull.merge(lathe(WHITE, prof, 40, closed=False, crease_deg=30))
    for y in (-3.5, -1.2, 1.2, 3.5):
        hull.merge(tube(PANEL, (0, y - 0.08, 0), (0, y + 0.08, 0), 2.04, 40))
    m.merge(hull, rot_z(90), (0, 2.8, 0))                  # ekseni X boyunca
    # Hava kilidi (−Z yönünde) ve kapak
    m.merge(tube(WHITE, (0, 2.4, -1.6), (0, 2.4, -3.4), 1.0, 28))
    m.merge(tube(PANEL, (0, 2.4, -3.4), (0, 2.4, -3.5), 1.05, 28))
    m.merge(box(DARK, (1.0, 1.5, 0.06), (0, 2.3, -3.53)))
    # Pencereler (içeriden ışık): gövdenin −Z yüzünde
    for x in (-2.6, -1.8, 1.8, 2.6):
        p = (x, 2.8 + 2.03 * math.sin(math.radians(10)), -2.03 * math.cos(math.radians(10)))
        m.merge(box(WARM_WINDOW, (0.45, 0.35, 0.05), p, rot_x(10)))
    # Ayaklar ve tabanlar
    for x in (-3.0, 3.0):
        for z in (-1.2, 1.2):
            m.merge(tube(SILVER, (x, 0.0, z * 1.4), (x, 1.2, z), 0.09, 10))
            m.merge(lathe(SILVER, [(0.0, 0.0), (0.4, 0.0), (0.4, 0.08), (0.0, 0.08)][::-1], 16, closed=True), IDENTITY, (x, 0, z * 1.4))
    # Isı yayıcı panel ve anten direği
    m.merge(box(WHITE, (3.0, 0.06, 1.6), (0, 5.05, 0)))
    m.merge(tube(SILVER, (-1.5, 4.7, 0), (-1.5, 5.0, 0), 0.08, 8))
    m.merge(tube(SILVER, (1.5, 4.7, 0), (1.5, 5.0, 0), 0.08, 8))
    m.merge(tube(SILVER, (3.2, 4.4, 0.6), (3.2, 6.2, 0.6), 0.04, 6))
    m.merge(tube(LAMP_RED, (3.2, 6.2, 0.6), (3.2, 6.32, 0.6), 0.07, 8))
    return m


def solar_array(tilt_deg):
    """Güneş paneli: dik direk + iki kanat (her biri 3 × 1,5 m), Güneş yüksekliğine göre eğik."""
    m = Model()
    m.merge(tube(SILVER, (0, 0, 0), (0, 2.6, 0), 0.08, 10))
    m.merge(lathe(SILVER, [(0.0, 0.0), (0.5, 0.0), (0.5, 0.1), (0.0, 0.1)][::-1], 16))
    wing = Model()
    for side in (-1, 1):
        cx = side * 1.75
        wing.merge(box(SOLAR, (3.0, 0.04, 1.5), (cx, 0, 0)))
        wing.merge(box(SILVER, (3.06, 0.06, 0.05), (cx, 0, 0.76)))
        wing.merge(box(SILVER, (3.06, 0.06, 0.05), (cx, 0, -0.76)))
        for k in range(5):
            wing.merge(box(SILVER, (0.03, 0.05, 1.5), (cx - 1.5 + 0.75 * k, 0.005, 0)))
    wing.merge(box(SILVER, (0.5, 0.15, 0.15), (0, 0, 0)))
    # Kanat normali +Y; Güneş yönüne (−Z'ye göre yükseklik) eğilir: normal (0, sin e, −cos e)'ye döner
    m.merge(wing, rot_x(-(90 - tilt_deg)), (0, 2.7, 0))
    return m


def antenna(elevation_deg):
    """Haberleşme anteni: üç ayak + direk + 1,2 m çanak; çanak ekseni +Z'den elevation kadar yukarı."""
    m = Model()
    for k in range(3):
        ang = math.radians(90 + 120 * k)
        m.merge(tube(SILVER, (1.2 * math.cos(ang), 0, 1.2 * math.sin(ang)), (0, 2.0, 0), 0.05, 8))
    m.merge(tube(PANEL, (0, 1.8, 0), (0, 3.0, 0), 0.12, 12))
    m.merge(box(DARK, (0.5, 0.4, 0.5), (0, 2.2, 0)))
    head = Model()
    head.merge(dish(WHITE, 1.2, 0.35, 0.04, 40, 10))
    head.merge(tube(SILVER, (0, 0.0, 0), (0, 0.9, 0), 0.03, 6))
    head.merge(cone(DARK, (0, 0.9, 0), (0, 1.05, 0), 0.06, 0.1, 10))
    for k in range(3):
        ang = math.radians(30 + 120 * k)
        head.merge(tube(SILVER, (1.0 * math.cos(ang), 0.24, 1.0 * math.sin(ang)), (0, 0.95, 0), 0.012, 5))
    # Çanak ekseni +Y → +Z'ye (Rx 90°), sonra yükseliş (Rx −e)
    m.merge(head, rot_x(90 - elevation_deg), (0, 3.1, 0))
    return m


def rover():
    """Gezgin: 6 tekerli şasi, güneş güvertesi, kamera direği, yüksek kazançlı anten. Ön −Z."""
    m = Model()
    m.merge(box(PANEL, (1.5, 0.35, 2.3), (0, 0.75, 0)))
    m.merge(box(SOLAR, (1.6, 0.04, 2.0), (0, 0.95, 0.1)))
    m.merge(box(WHITE, (1.2, 0.3, 0.5), (0, 0.6, -1.0)))
    for z in (-0.85, 0.0, 0.85):
        for s in (-1, 1):
            wheel = lathe(RUBBER, [(0.0, -0.13), (0.34, -0.13), (0.36, -0.1), (0.36, 0.1), (0.34, 0.13), (0.0, 0.13)][::-1], 20)
            m.merge(wheel, rot_z(90), (s * 0.95, 0.36, z))
            m.merge(tube(SILVER, (s * 0.75, 0.62, z), (s * 0.95, 0.36, z), 0.04, 6))
    m.merge(tube(SILVER, (0.4, 0.95, -0.9), (0.4, 1.9, -0.9), 0.04, 8))
    m.merge(box(DARK, (0.4, 0.2, 0.25), (0.4, 2.0, -0.9)))
    for s in (-1, 1):
        m.merge(tube(WINDOW, (0.4 + 0.1 * s, 2.0, -1.02), (0.4 + 0.1 * s, 2.0, -1.06), 0.05, 10))
    d = dish(WHITE, 0.3, 0.07, 0.015, 20, 5)
    m.merge(tube(SILVER, (-0.5, 0.95, 0.6), (-0.5, 1.5, 0.6), 0.03, 6))
    m.merge(d, rot_x(-30), (-0.5, 1.5, 0.6))
    return m


def cargo():
    """Kargo konteyneri: beyaz kutu, köşe çerçevesi, turuncu şerit (1,2 m)."""
    m = Model()
    m.merge(box(WHITE, (1.2, 1.1, 1.2), (0, 0.55, 0)))
    m.merge(box(ORANGE, (1.22, 0.18, 1.22), (0, 0.75, 0)))
    for x in (-0.6, 0.6):
        for z in (-0.6, 0.6):
            m.merge(box(DARK, (0.08, 1.12, 0.08), (x, 0.56, z)))
    return m


def beacon():
    """İşaret direği: 1,8 m direk, kırmızı lamba."""
    m = Model()
    m.merge(lathe(DARK, [(0.0, 0.0), (0.3, 0.0), (0.3, 0.08), (0.0, 0.08)][::-1], 12))
    m.merge(tube(SILVER, (0, 0.08, 0), (0, 1.8, 0), 0.04, 8))
    m.merge(tube(LAMP_RED, (0, 1.8, 0), (0, 1.95, 0), 0.08, 10))
    return m

# ---------------------------------------------------------------------------------------------------------------------
# glTF 2.0 ikili (.glb) yazıcı
# ---------------------------------------------------------------------------------------------------------------------


# ---------------------------------------------------------------------------------------------------------------------
# Gök cisimleri: yarıçap 1 küre (sahnede ölçek = gerçek yarıçap; basıklık ölçeğin y bileşeniyle). Model kuralı: +Y kuzey
# kutbu, boylam 0 +X, 90° D −Z. Yüzey bölgeleri üçgen başına malzemeye atanır (doku yok); normaller küre normalidir.
# ---------------------------------------------------------------------------------------------------------------------

def latlon(p):
    """Birim yön -> (enlem, boylam) derece (model kuralı)."""
    return math.degrees(math.asin(max(-1.0, min(1.0, p[1])))), math.degrees(math.atan2(-p[2], p[0]))


def sphere_body(subdiv, classify, radius=1.0):
    """classify(p, lat, lon) -> Material (üçgen ağırlık merkezinde). Pürüzsüz küre normalleri."""
    model = Model()
    verts, faces = icosphere(subdiv)
    for a, b, c in faces:
        pa, pb, pc = verts[a], verts[b], verts[c]
        centroid = norm(mul(add(add(pa, pb), pc), 1.0 / 3.0))
        lat, lon = latlon(centroid)
        mat = classify(centroid, lat, lon)
        if mat is None:
            continue
        model.tri(mat, mul(pa, radius), mul(pb, radius), mul(pc, radius), pa, pb, pc, outward=centroid)
    return model


def inside(poly, lon, lat):
    """Boylam/enlem düzleminde çokgen içi testi (ışın atma; Shimrat 1962)."""
    n, hit = len(poly), False
    for i in range(n):
        x1, y1 = poly[i]
        x2, y2 = poly[(i + 1) % n]
        if (y1 > lat) != (y2 > lat):
            x = x1 + (lat - y1) * (x2 - x1) / (y2 - y1)
            if lon < x:
                hit = not hit
    return hit


# Kıtaların kaba ana hatları (boylam, enlem; derece). Uzaktan (Ay'dan ~2°) tanınacak ölçekte, elle sayısallaştırılmış.
CONTINENTS = {
    "Kuzey Amerika": [(-168, 66), (-162, 70), (-140, 70), (-125, 70), (-110, 73), (-95, 72), (-85, 70), (-80, 63), (-95, 59), (-92, 57),
                      (-80, 52), (-78, 60), (-70, 62), (-62, 58), (-55, 52), (-60, 47), (-66, 44), (-70, 42), (-76, 38), (-76, 35), (-81, 31),
                      (-80, 26), (-82, 27), (-84, 30), (-90, 29), (-97, 27), (-97, 22), (-92, 18), (-88, 21), (-87, 16), (-83, 15), (-83, 10),
                      (-78, 8), (-80, 7), (-85, 10), (-92, 14), (-100, 17), (-106, 23), (-110, 24), (-112, 31), (-115, 30), (-110, 23),
                      (-115, 28), (-117, 32), (-121, 35), (-124, 40), (-124, 48), (-130, 54), (-140, 60), (-150, 61), (-158, 58), (-165, 61)],
    "Grönland": [(-73, 78), (-60, 82), (-30, 83), (-20, 80), (-20, 72), (-30, 68), (-42, 60), (-50, 64), (-55, 70)],
    "Güney Amerika": [(-80, 9), (-75, 11), (-70, 12), (-62, 11), (-52, 5), (-50, 0), (-45, -2), (-35, -5), (-35, -9), (-39, -15), (-41, -22),
                      (-48, -26), (-53, -34), (-58, -38), (-63, -41), (-65, -45), (-68, -50), (-70, -55), (-74, -52), (-74, -45), (-73, -37),
                      (-71, -30), (-70, -18), (-76, -14), (-81, -6), (-80, -2), (-78, 2), (-77, 7)],
    "Afrika": [(-17, 21), (-13, 28), (-10, 32), (-6, 36), (10, 37), (11, 33), (20, 31), (32, 31), (35, 28), (39, 21), (43, 12), (51, 12),
               (51, 2), (41, -2), (40, -10), (35, -20), (33, -26), (27, -34), (20, -35), (18, -30), (15, -27), (12, -17), (13, -10), (9, -1),
               (9, 4), (4, 6), (-5, 5), (-8, 4), (-12, 7), (-15, 11), (-17, 14)],
    "Avrasya": [(-10, 36), (-9, 43), (-2, 44), (-5, 48), (0, 50), (5, 53), (8, 54), (10, 58), (5, 60), (5, 62), (15, 69), (25, 71), (40, 68),
                (45, 68), (60, 69), (70, 73), (80, 73), (100, 78), (115, 74), (130, 71), (140, 72), (160, 70), (170, 70), (180, 68), (180, 65),
                (170, 60), (163, 58), (158, 52), (155, 58), (143, 59), (140, 54), (135, 44), (129, 42), (127, 38), (126, 35), (121, 31),
                (122, 25), (117, 23), (110, 20), (108, 16), (109, 12), (105, 9), (100, 13), (99, 8), (103, 1), (98, 8), (98, 16), (94, 17),
                (92, 22), (88, 22), (80, 15), (77, 8), (73, 17), (72, 21), (67, 25), (62, 25), (57, 25), (56, 27), (52, 27), (48, 30),
                (51, 24), (56, 25), (59, 22), (52, 16), (45, 13), (43, 15), (39, 22), (35, 28), (34, 31), (36, 36), (30, 36), (27, 37),
                (26, 40), (23, 40), (22, 37), (20, 40), (19, 42), (13, 45), (14, 41), (18, 40), (16, 38), (12, 42), (8, 44), (3, 43),
                (-1, 37), (-5, 36)],
    "Avustralya": [(114, -22), (114, -34), (118, -35), (124, -33), (131, -31), (138, -35), (141, -38), (147, -38), (150, -37), (153, -31),
                   (153, -25), (146, -19), (142, -11), (141, -17), (136, -12), (130, -11), (126, -14), (122, -18)],
    "Borneo": [(109, 2), (117, 7), (119, 5), (118, 0), (116, -4), (110, -3)],
    "Sumatra": [(95, 5), (98, 4), (106, -6), (104, -6)],
    "Japonya": [(130, 31), (135, 34), (141, 38), (142, 43), (145, 44), (141, 45), (140, 41), (136, 36), (132, 34)],
    "Britanya": [(-5, 50), (1, 51), (2, 53), (-2, 56), (-3, 58), (-6, 58), (-5, 55), (-3, 54), (-5, 52)],
    "Madagaskar": [(44, -25), (47, -25), (50, -15), (49, -12), (44, -17)],
    "İzlanda": [(-24, 65), (-14, 66), (-14, 64), (-20, 63)],
    "Yeni Gine": [(131, -1), (141, -3), (150, -10), (143, -9), (138, -8), (132, -4)],
    "Yeni Zelanda": [(172, -35), (178, -38), (175, -42), (171, -46), (167, -46), (171, -41)],
}

EARTH_MATS = {
    "okyanus": Material("Okyanus", (0.03, 0.10, 0.28), 0.0, 0.32),
    "orman": Material("Orman", (0.10, 0.24, 0.08), 0.0, 0.9),
    "ilıman": Material("Ilıman kara", (0.28, 0.32, 0.14), 0.0, 0.9),
    "çöl": Material("Çöl", (0.66, 0.55, 0.36), 0.0, 0.95),
    "tundra": Material("Tundra", (0.42, 0.40, 0.34), 0.0, 0.95),
    "buz": Material("Buz", (0.90, 0.93, 0.96), 0.0, 0.7),
    "bulut": Material("Bulut", (0.96, 0.96, 0.96), 0.0, 0.95),
}
DESERTS = [(-17, 15, 35, 32), (35, 15, 60, 32), (60, 25, 75, 40), (75, 36, 115, 47), (118, -32, 140, -20), (-118, 25, -105, 37), (-72, -28, -68, -15), (12, -28, 22, -18)]


def earth():
    def classify(p, lat, lon):
        if lat < -66 or (lat < -62 and -70 < lon < -55):
            return EARTH_MATS["buz"]                     # Antarktika
        land = any(inside(poly, lon, lat) for poly in CONTINENTS.values())
        if not land:
            return EARTH_MATS["buz"] if lat > 78 else EARTH_MATS["okyanus"]   # Arktik deniz buzu
        if inside(CONTINENTS["Grönland"], lon, lat):
            return EARTH_MATS["buz"]                     # Grönland buz örtüsü
        if lat > 66:
            return EARTH_MATS["tundra"]
        if any(x0 <= lon <= x1 and y0 <= lat <= y1 for x0, y0, x1, y1 in DESERTS):
            return EARTH_MATS["çöl"]
        if abs(lat) < 15:
            return EARTH_MATS["orman"]
        return EARTH_MATS["ilıman"] if abs(lat) < 55 else EARTH_MATS["tundra"]
    model = sphere_body(5, classify)
    # Bulutlar: 1,008 yarıçaplı kabukta gürültü eşiği; tropik yakınsama kuşağı ve orta enlem cepheleri daha bulutlu.
    def clouds(p, lat, lon):
        band = 0.18 * math.exp(-((lat - 5) / 8.0) ** 2) + 0.12 * math.exp(-((abs(lat) - 55) / 12.0) ** 2)
        return EARTH_MATS["bulut"] if fbm(mul(p, 3.2), 77, 5) + band > 0.16 else None
    model.merge(sphere_body(5, clouds, 1.008))
    return model


def banded(subdiv, bands, extra=None):
    """Enlem kuşakları: bands = [(üst sınır enlem, Material), ...] artan sırada; extra(p, lat, lon) önceliklidir."""
    def classify(p, lat, lon):
        if extra:
            m = extra(p, lat, lon)
            if m is not None:
                return m
        for top, mat in bands:
            if lat <= top:
                return mat
        return bands[-1][1]
    return sphere_body(subdiv, classify)


def sun_model():
    mat = Material("Fotosfer", (0.0, 0.0, 0.0), 0.0, 1.0, emissive=(1.0, 0.96, 0.88), emissive_strength=40.0)
    return sphere_body(4, lambda p, lat, lon: mat)


def mercury():
    a, b = Material("Merkür açık", (0.52, 0.50, 0.48), 0.0, 0.95), Material("Merkür koyu", (0.36, 0.35, 0.34), 0.0, 0.95)
    return sphere_body(4, lambda p, lat, lon: a if fbm(mul(p, 4.0), 11) > -0.02 else b)


def venus():
    a, b = Material("Venüs bulut", (0.88, 0.80, 0.58), 0.0, 0.8), Material("Venüs bulut koyu", (0.80, 0.70, 0.48), 0.0, 0.8)
    return sphere_body(4, lambda p, lat, lon: a if math.sin(math.radians(lat) * 7.0 + fbm(mul(p, 2.0), 23) * 3.0) > -0.2 else b)


def moon_model():
    # Uzaktan görünen Ay (Dünya merkezli sahneler): yaylalar açık, denizler (maria) koyu; yakın yüz denizleri kabaca
    # enlem/boylam kutularıyla (Imbrium, Serenitatis, Tranquillitatis, Procellarum, Nubium, Crisium). Yakın çekim için
    # gerçek topoğrafya "planet:Ay" yüzeyindedir.
    highland, mare = Material("Ay yayla", (0.62, 0.61, 0.59), 0.0, 0.97), Material("Ay denizi", (0.30, 0.30, 0.31), 0.0, 0.97)
    maria = [(30, 40, -30, 0), (18, 35, 8, 25), (-5, 15, 15, 40), (-20, 45, -75, -35), (-30, -10, -25, -5), (8, 22, 50, 70)]
    def classify(p, lat, lon):
        for la0, la1, lo0, lo1 in maria:
            if la0 < lat < la1 and lo0 < lon < lo1 and fbm(mul(p, 4.0), 17) > -0.25:
                return mare
        return highland
    return sphere_body(4, classify)


def mars():
    rust, dark, cap = Material("Mars", (0.66, 0.34, 0.18), 0.0, 0.95), Material("Mars koyu", (0.40, 0.23, 0.15), 0.0, 0.95), Material("Mars kutup", (0.92, 0.90, 0.88), 0.0, 0.7)
    def classify(p, lat, lon):
        if lat > 80 or lat < -83:
            return cap
        return dark if fbm(mul(p, 3.0), 31) > 0.12 and -45 < lat < 35 else rust
    return sphere_body(4, classify)


def jupiter():
    zone, belt, polar = Material("Jüpiter kuşak açık", (0.88, 0.82, 0.70), 0.0, 0.85), Material("Jüpiter kuşak koyu", (0.62, 0.46, 0.33), 0.0, 0.85), Material("Jüpiter kutup", (0.55, 0.50, 0.46), 0.0, 0.85)
    spot = Material("Büyük Kırmızı Leke", (0.74, 0.40, 0.26), 0.0, 0.85)
    bands = [(-45, polar), (-30, belt), (-24, zone), (-18, belt), (-7, zone), (7, zone), (18, belt), (24, zone), (32, belt), (45, zone), (90, polar)]
    def extra(p, lat, lon):
        return spot if ((lat + 22.0) / 6.0) ** 2 + (lon / 13.0) ** 2 < 1.0 else None
    return banded(5, bands, extra)


def saturn():
    zone, belt, polar = Material("Satürn açık", (0.88, 0.80, 0.60), 0.0, 0.85), Material("Satürn koyu", (0.76, 0.66, 0.46), 0.0, 0.85), Material("Satürn kutup", (0.62, 0.64, 0.58), 0.0, 0.85)
    model = banded(4, [(-60, polar), (-25, belt), (-10, zone), (10, zone), (25, belt), (60, zone), (90, polar)])
    # Halkalar (ekvator düzleminde, Satürn ekvator yarıçapı biriminde; Cuzzi ve ark. 2010): C 1,24–1,53, B 1,53–1,95,
    # Cassini boşluğu 1,95–2,03, A 2,03–2,27. İki yüzlü (iki diziliş).
    rings = [(1.24, 1.53, Material("C halkası", (0.36, 0.33, 0.29), 0.0, 0.9)), (1.53, 1.95, Material("B halkası", (0.84, 0.77, 0.62), 0.0, 0.9)),
             (2.03, 2.27, Material("A halkası", (0.70, 0.64, 0.52), 0.0, 0.9))]
    seg = 128
    for r0, r1, mat in rings:
        for i in range(seg):
            t0, t1 = 2 * math.pi * i / seg, 2 * math.pi * (i + 1) / seg
            a, b = (r0 * math.cos(t0), 0.0, r0 * math.sin(t0)), (r1 * math.cos(t0), 0.0, r1 * math.sin(t0))
            c, d = (r1 * math.cos(t1), 0.0, r1 * math.sin(t1)), (r0 * math.cos(t1), 0.0, r0 * math.sin(t1))
            for up in ((0.0, 1.0, 0.0), (0.0, -1.0, 0.0)):
                model.tri(mat, a, b, c, up, up, up, outward=up)
                model.tri(mat, a, c, d, up, up, up, outward=up)
    return model


def uranus():
    a, b = Material("Uranüs", (0.66, 0.85, 0.88), 0.0, 0.8), Material("Uranüs kutup", (0.72, 0.88, 0.90), 0.0, 0.8)
    return banded(4, [(-40, b), (40, a), (90, b)])


def neptune():
    a, b, spot = Material("Neptün", (0.26, 0.42, 0.82), 0.0, 0.8), Material("Neptün koyu", (0.20, 0.33, 0.70), 0.0, 0.8), Material("Büyük Karanlık Leke", (0.10, 0.16, 0.42), 0.0, 0.8)
    def extra(p, lat, lon):
        return spot if ((lat + 20.0) / 6.0) ** 2 + ((lon - 40.0) / 12.0) ** 2 < 1.0 else None
    return banded(4, [(-50, b), (-20, a), (20, a), (50, b), (90, a)], extra)


def surface_uv(P, N, I, metres):
    """Üçgen başına düzlemsel UV (metre / tekrar). Düz yüzde yüzün kendi teğetleri (v, yüzdeki +Y); eğri yüzeyde baskın eksen
    izdüşümü (komşu üçgenlerde sürekli). Üçgenler köşe paylaşmaz (Model.tri), dizinleme değişmez."""
    uv = [(0.0, 0.0)] * len(P)
    for t in range(0, len(I), 3):
        a, b, c = I[t], I[t + 1], I[t + 2]
        n = norm(cross(sub(P[b], P[a]), sub(P[c], P[a])))
        flat = min(dot(n, N[a]), dot(n, N[b]), dot(n, N[c])) > 0.9999
        if not flat:
            k = max(range(3), key=lambda q: abs(n[q]))
            n = tuple((1.0 if n[q] > 0 else -1.0) if q == k else 0.0 for q in range(3))
        ref = (0.0, 0.0, 1.0) if abs(n[1]) > 0.9 else (0.0, 1.0, 0.0)
        tangent = norm(cross(ref, n))
        up = cross(n, tangent)
        for i in (a, b, c):
            uv[i] = (dot(P[i], tangent) / metres, -dot(P[i], up) / metres)
    return uv


def weld(P, N, uv, I):
    """Konumu, normali ve UV'si aynı köşeleri birleştirir (dosya boyu; görüntü değişmez)."""
    index, P2, N2, uv2, I2 = {}, [], [], [], []
    for i in I:
        key = tuple(round(c, 5) for c in P[i] + N[i] + (tuple(uv[i]) if uv else ()))
        if key not in index:
            index[key] = len(P2)
            P2.append(P[i])
            N2.append(N[i])
            if uv:
                uv2.append(uv[i])
        I2.append(index[key])
    return P2, N2, uv2, I2


def write_glb(model, path, name, welded=False):
    images = []   # doku yolları; images / textures dizinleri aynı
    bin_data = bytearray()
    buffer_views, accessors, primitives, materials = [], [], [], []

    def push(data, target):
        while len(bin_data) % 4:
            bin_data.append(0)
        offset = len(bin_data)
        bin_data.extend(data)
        buffer_views.append({"buffer": 0, "byteOffset": offset, "byteLength": len(data), "target": target})
        return len(buffer_views) - 1

    for mat_name in model.order:
        mat, P, N, I = model.parts[mat_name]
        if not I:
            continue
        uv = None
        if any(p[0].maps for p in model.parts.values()):   # içe aktarıcı UV'yi mesh bütününde bekler
            if mat.screen:
                _, o, u, v = mat.screen
                uv = [(dot(sub(p, o), u) / dot(u, u), dot(sub(p, o), v) / dot(v, v)) for p in P]
            else:
                uv = surface_uv(P, N, I, mat.uv_metres)
        if welded:
            P, N, uv, I = weld(P, N, uv, I)
        pos = struct.pack("<%df" % (len(P) * 3), *[c for p in P for c in p])
        nrm = struct.pack("<%df" % (len(N) * 3), *[c for n in N for c in n])
        idx = struct.pack("<%dI" % len(I), *I)
        lo = [min(p[k] for p in P) for k in range(3)]
        hi = [max(p[k] for p in P) for k in range(3)]
        accessors.append({"bufferView": push(pos, 34962), "componentType": 5126, "count": len(P), "type": "VEC3", "min": lo, "max": hi})
        a_pos = len(accessors) - 1
        accessors.append({"bufferView": push(nrm, 34962), "componentType": 5126, "count": len(N), "type": "VEC3"})
        a_nrm = len(accessors) - 1
        accessors.append({"bufferView": push(idx, 34963), "componentType": 5125, "count": len(I), "type": "SCALAR"})
        a_idx = len(accessors) - 1
        m = {"name": mat.name, "pbrMetallicRoughness": {"baseColorFactor": mat.base, "metallicFactor": mat.metallic,
                                                         "roughnessFactor": mat.roughness}}
        if mat.emissive:
            m["emissiveFactor"] = mat.emissive
            if mat.emissive_strength != 1.0:
                m["extensions"] = {"KHR_materials_emissive_strength": {"emissiveStrength": mat.emissive_strength}}
        if mat.alpha is not None:
            m["alphaMode"] = "BLEND"
            m["pbrMetallicRoughness"]["baseColorFactor"] = mat.base[:3] + [mat.alpha]
        if mat.screen:
            if mat.screen[0] not in images:
                images.append(mat.screen[0])
            m["emissiveTexture"] = {"index": images.index(mat.screen[0])}
        if mat.double_sided:
            m["doubleSided"] = True
        attributes = {"POSITION": a_pos, "NORMAL": a_nrm}
        if mat.maps:
            def texture(uri):
                if uri not in images:
                    images.append(uri)
                return {"index": images.index(uri)}
            m["pbrMetallicRoughness"]["baseColorTexture"] = texture(mat.maps["base"])
            m["pbrMetallicRoughness"]["metallicRoughnessTexture"] = texture(mat.maps["orm"])
            m["occlusionTexture"] = texture(mat.maps["orm"])
            m["normalTexture"] = texture(mat.maps["normal"])
        if uv:
            accessors.append({"bufferView": push(struct.pack("<%df" % (len(uv) * 2), *[c for t in uv for c in t]), 34962),
                              "componentType": 5126, "count": len(uv), "type": "VEC2"})
            attributes["TEXCOORD_0"] = len(accessors) - 1
        materials.append(m)
        primitives.append({"attributes": attributes, "indices": a_idx, "material": len(materials) - 1})

    gltf = {
        "asset": {"version": "2.0", "generator": "NebulaGraphicLib tools/generate_moon_assets.py"},
        "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0, "name": name}],
        "meshes": [{"name": name, "primitives": primitives}],
        "materials": materials, "accessors": accessors, "bufferViews": buffer_views,
        "buffers": [{"byteLength": len(bin_data)}],
    }
    if images:
        gltf["images"] = [{"uri": u} for u in images]
        gltf["samplers"] = [{"wrapS": 10497, "wrapT": 10497}]
        gltf["textures"] = [{"source": i, "sampler": 0} for i in range(len(images))]
    if any("extensions" in m for m in materials):
        gltf["extensionsUsed"] = ["KHR_materials_emissive_strength"]
    js = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
    js += b" " * ((4 - len(js) % 4) % 4)
    while len(bin_data) % 4:
        bin_data.append(0)
    total = 12 + 8 + len(js) + 8 + len(bin_data)
    # Derleme, varlıkları çıktı klasörüne sabit bağla (hard link) koyar: yerinde yazmak oradaki kopyayı da değiştirir.
    # Geçici dosyaya yazılıp yerine konur.
    with open(path + ".yeni", "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, total))
        f.write(struct.pack("<II", len(js), 0x4E4F534A))
        f.write(js)
        f.write(struct.pack("<II", len(bin_data), 0x004E4942))
        f.write(bin_data)
    os.replace(path + ".yeni", path)
    tris = sum(len(model.parts[n][3]) for n in model.order) // 3
    print("  %-28s %7d üçgen, %d malzeme" % (os.path.basename(path), tris, len(materials)))

# ---------------------------------------------------------------------------------------------------------------------
# Yıldız kataloğu
# ---------------------------------------------------------------------------------------------------------------------

def convert_bsc(src, dst):
    opener = gzip.open if src.endswith(".gz") else open
    rows = 0
    with opener(src, "rb") as f, open(dst, "w", encoding="utf-8", newline="\n") as out:
        out.write("# Yale Bright Star Catalogue, 5th Revised Ed. (Hoffleit & Warren 1991), NASA/ADC V/50\n")
        out.write("# ra_deg,dec_deg (J2000), vmag, b_v, pm_ra_cosdec, pm_dec (arcsec/yr, FK5 J2000)\n")
        for raw in f:
            line = raw.decode("latin-1").rstrip("\n")
            if len(line) < 114 or not line[75:77].strip() or not line[102:107].strip():
                continue          # konumsuz kayıtlar (katalogdan çıkarılmış novalar vb.)
            rah, ram, ras = int(line[75:77]), int(line[77:79]), float(line[79:83])
            sign = -1.0 if line[83] == "-" else 1.0
            ded, dem, des = int(line[84:86]), int(line[86:88]), int(line[88:90])
            vmag = float(line[102:107])
            bv = line[109:114].strip()
            bv = float(bv) if bv else 0.6
            ra = 15.0 * (rah + ram / 60.0 + ras / 3600.0)
            dec = sign * (ded + dem / 60.0 + des / 3600.0)
            # Özdevinim (ReadMe bayt 149–160): pmRA = μα·cosδ (büyük daire, Hipparcos kuralı; Arcturus −1,093″/yıl), pmDE.
            pmra = line[148:154].strip()
            pmde = line[154:160].strip()
            pmra = float(pmra) if pmra else 0.0
            pmde = float(pmde) if pmde else 0.0
            out.write("%.5f,%.5f,%.2f,%.2f,%.3f,%.3f\n" % (ra, dec, vmag, bv, pmra, pmde))
            rows += 1
    print("  %s: %d yıldız" % (os.path.basename(dst), rows))

# ---------------------------------------------------------------------------------------------------------------------

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
    ap.add_argument("--bsc", help="Yale BSC5 dosyası (bsc5.dat veya .gz)")
    args = ap.parse_args()
    out_dir = os.path.join(args.root, "Assets", "Models", "AyGorevi")
    os.makedirs(out_dir, exist_ok=True)
    print("Modeller:", os.path.normpath(out_dir))
    write_glb(lander(), os.path.join(out_dir, "ay_modulu.glb"), "Ay modülü")
    write_glb(landing_pad(), os.path.join(out_dir, "inis_pisti.glb"), "İniş pisti")
    write_glb(crater(), os.path.join(out_dir, "krater.glb"), "Krater")
    write_glb(habitat(), os.path.join(out_dir, "yasam_modulu.glb"), "Yaşam modülü")
    write_glb(solar_array(14.0), os.path.join(out_dir, "gunes_paneli.glb"), "Güneş paneli")
    write_glb(antenna(8.0), os.path.join(out_dir, "anten.glb"), "Anten")
    write_glb(rover(), os.path.join(out_dir, "gezgin.glb"), "Gezgin")
    write_glb(cargo(), os.path.join(out_dir, "kargo.glb"), "Kargo")
    write_glb(beacon(), os.path.join(out_dir, "isaret_diregi.glb"), "İşaret direği")
    for i in range(6):
        write_glb(rock(ROCK, 1000 + 37 * i), os.path.join(out_dir, "kaya_%d.glb" % (i + 1)), "Kaya %d" % (i + 1))
    for i in range(6):
        # Kaya alanı (RockFieldRenderer): 1280, 320 ve 80 üçgenli üç ayrıntı düzeyi
        for lod in range(3):
            suffix = "_lod%d" % lod if lod else ""
            write_glb(stone(ROCK, 5000 + 53 * i, 3 - lod), os.path.join(out_dir, "tas_%d%s.glb" % (i + 1, suffix)), "Taş %d" % (i + 1))
    craft_dir = os.path.join(args.root, "Assets", "Models", "Araclar")
    os.makedirs(craft_dir, exist_ok=True)
    print("Araçlar:", os.path.normpath(craft_dir))
    write_glb(orion(), os.path.join(craft_dir, "orion_artemis.glb"), "Orion (Artemis)")
    sky_dir = os.path.join(args.root, "Assets", "Models", "GokCisimleri")
    os.makedirs(sky_dir, exist_ok=True)
    print("Gök cisimleri:", os.path.normpath(sky_dir))
    for maker, file, name in ((sun_model, "gunes.glb", "Güneş"), (mercury, "merkur.glb", "Merkür"), (venus, "venus.glb", "Venüs"),
                              (earth, "dunya.glb", "Dünya"), (moon_model, "ay.glb", "Ay"), (mars, "mars.glb", "Mars"), (jupiter, "jupiter.glb", "Jüpiter"),
                              (saturn, "saturn.glb", "Satürn"), (uranus, "uranus.glb", "Uranüs"), (neptune, "neptun.glb", "Neptün")):
        write_glb(maker(), os.path.join(sky_dir, file), name)
    if args.bsc:
        sky = os.path.join(args.root, "Assets", "Sky")
        os.makedirs(sky, exist_ok=True)
        convert_bsc(args.bsc, os.path.join(sky, "bsc5_stars.csv"))


if __name__ == "__main__":
    main()
