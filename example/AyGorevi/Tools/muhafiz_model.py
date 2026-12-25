"""Muhafız: ISS savunması oyununun oyuncu aracı (kurgu; gerçek bir araca dayanmaz). combat_vehicles.py çağırır.

Gövde ekseni aracın kuralıdır: +Y burun, +Z geri (alt yüz). Kabin ayrıca kendi çerçevesinde modellenir: x pilotun sağı, h yukarı, f ileri
(gövdede −X, −Z, +Y). Kabin çerçevesi oyunun CabinComponent ölçüleriyle aynıdır (cabin_fittings.py).

  Gövde     motor bölmesi r 1,05 m (y −3…−1,5), geçiş, kabin sekizgeni r 1,62 m (y −0,9…3,4), camlı burun (y 3,4…5,0).
  Kabin     iç yarıçap 1,50 m; zemin h = −1,00; arka perde f = −0,75. Önde kaptan koltuğu ve gösterge paneli, arkada kapitone deri
            kanepe, puf, sehpa, büyük ekran, bilgisayar. Duvarlar kapitone deri.
  Camlar    glTF BLEND: dış ve iç yüz ayrı katman.
  Ekranlar  yayılım haritası "display:<sayfa>" (motorda UI/CabinDisplays canlı çizer).
  Silahlar  her silahın kendi modeli vardır; ağızları cabin_fittings.py'deki WEAPON_MOUNTS ile aynıdır.
  Radyatör  2 kanat × 3,0 × 1,6 m × 2 yüz ≈ 19 m² (lazerin ısıl modelindeki A).
"""
import math

import generate_moon_assets as g
import vehicle_textures as tex

BODY = ((-1, 0, 0), (0, 0, -1), (0, -1, 0))   # kabin (x, h, −f) → gövde
HALF = math.radians(22.5)
R_CABIN, R_NOSE, R_IN = 1.62, 1.02, 0.12      # dış köşe yarıçapları; iç kabuk bu kadar içeride
F_AFT, F_SHOULDER, F_NOSE = -0.90, 3.40, 5.00
FLOOR, AFT_WALL = -1.0, -0.75


def interior(name, srgb, roughness, kind, metres, **kw):
    m = g.Material(name, srgb, 0.0, roughness, **kw)
    tex.attach(m, kind, metres)
    return m


LEATHER = interior("ic_deri_siyah", (0.10, 0.10, 0.115), 1.0, "deri", 0.30)
LEATHER_COGNAC = interior("ic_deri_konyak", (0.56, 0.27, 0.11), 1.0, "deri", 0.30)
LEATHER_CREAM = interior("ic_deri_krem", (0.80, 0.76, 0.69), 1.0, "deri", 0.30)
CARPET = interior("ic_hali", (0.22, 0.20, 0.30), 1.0, "hali", 0.40)
CARBON = interior("ic_karbon", (0.20, 0.20, 0.22), 1.0, "karbon", 0.064)
SHELL = interior("ic_kaplama", (0.19, 0.195, 0.225), 1.0, "ic_panel", 0.5)
TRIM = interior("ic_koyu", (0.075, 0.08, 0.09), 1.0, "ic_panel", 0.5)
PIPING = interior("ic_dikis", (0.95, 0.42, 0.10), 1.0, "deri", 0.30)
CHROME = g.Material("ic_krom", (0.80, 0.81, 0.84), 1.0, 0.22)
GLASS = g.Material("kokpit_cami", (0.03, 0.07, 0.08), 0.0, 0.03)   # temiz cam: yayınık payı yok denecek kadar az
GLASS.alpha = 0.04
GLASS_IN = interior("kokpit_cami_ic", (0.03, 0.07, 0.08), 0.03, "cam", 1.0)
GLASS_IN.alpha = 0.04
CASE_GLASS = g.Material("kasa_cami", (0.3, 0.32, 0.36), 0.0, 0.05)
CASE_GLASS.alpha = 0.18


def glow(name, rgb, strength):
    return g.Material(name, rgb, 0.0, 0.4, emissive=rgb, emissive_strength=strength)


KEYS = [glow("tus_%d" % i, c, 0.9) for i, c in enumerate(((0.15, 0.85, 1.0), (0.3, 1.0, 0.45), (1.0, 0.65, 0.12), (1.0, 0.18, 0.12), (0.72, 0.3, 1.0), (0.92, 0.95, 1.0)))]
KEY_OFF = interior("tus_kapali", (0.34, 0.35, 0.38), 1.0, "ic_panel", 0.5)
FAN_A, FAN_B = glow("pervane_pembe", (1.0, 0.12, 0.62), 0.8), glow("pervane_camgobegi", (0.05, 0.75, 1.0), 0.8)
COIL = glow("silah_sarim", (0.20, 0.65, 1.0), 2.5)
CORE = glow("nova_cekirdek", (1.0, 0.62, 0.20), 3.5)
LENS = g.Material("lazer_mercegi", (0.35, 0.03, 0.05), 0.0, 0.04, emissive=(1.0, 0.12, 0.08), emissive_strength=0.8)


def P(x, h, f):
    return (x, h, -f)


def corner(k, r):
    """Sekizgenin k. köşesi (x, h): k. yüz k−½ ve k+½ köşeleri arasındadır (0 sağ, 2 tavan, 4 sol, 6 taban)."""
    a = (k - 0.5) * 2 * HALF
    return r * math.cos(a), r * math.sin(a)


def radius(f, inset=0.0):
    r = R_CABIN if f <= F_SHOULDER else R_CABIN + (R_NOSE - R_CABIN) * (f - F_SHOULDER) / (F_NOSE - F_SHOULDER)
    return r - inset


def face_point(k, s, f, inset=0.0):
    """k. yüzde s ∈ [−1, 1], f konumu."""
    a, b = corner(k, radius(f, inset)), corner(k + 1, radius(f, inset))
    t = 0.5 * (s + 1)
    return P(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, f)


def face_quad(m, mat, k, s0, s1, f0, f1, inset=0.0, inward=False):
    a = k * 2 * HALF
    n = P(math.cos(a), math.sin(a), 0)
    m.poly(mat, [face_point(k, s0, f0, inset), face_point(k, s1, f0, inset), face_point(k, s1, f1, inset), face_point(k, s0, f1, inset)],
           g.mul(n, -1) if inward else n)


def window(m, k, s0, s1, f0, f1, frame):
    """Çift katmanlı cam ve iki kabuğu birleştiren söve."""
    face_quad(m, GLASS, k, s0, s1, f0, f1)
    face_quad(m, GLASS_IN, k, s0, s1, f0, f1, R_IN, True)
    mid = face_point(k, 0.5 * (s0 + s1), 0.5 * (f0 + f1), 0.5 * R_IN)
    for (sa, fa), (sb, fb) in (((s0, f0), (s1, f0)), ((s1, f0), (s1, f1)), ((s1, f1), (s0, f1)), ((s0, f1), (s0, f0))):
        q = [face_point(k, sa, fa), face_point(k, sb, fb), face_point(k, sb, fb, R_IN), face_point(k, sa, fa, R_IN)]
        c = g.mul(g.add(g.add(q[0], q[1]), g.add(q[2], q[3])), 0.25)
        m.poly(frame, q, g.sub(mid, c))


def panel_with_window(m, k, f0, f1, win, outer, inner):
    """Yüz levhası; win = (s0, s1, fa, fb) verilirse dört kenar şeridi ve pencere."""
    if win is None:
        face_quad(m, outer, k, -1, 1, f0, f1)
        if inner:
            face_quad(m, inner, k, -1, 1, f0, f1, R_IN, True)
        return
    s0, s1, fa, fb = win
    for a, b, c, d in ((-1, 1, f0, fa), (-1, 1, fb, f1), (-1, s0, fa, fb), (s1, 1, fa, fb)):
        if b - a > 1e-6 and d - c > 1e-6:
            face_quad(m, outer, k, a, b, c, d)
            face_quad(m, inner, k, a, b, c, d, R_IN, True)
    window(m, k, s0, s1, fa, fb, TRIM)


def kapitone(m, mat, origin, u, v, w, h, cell=0.19, depth=0.035, step=0.024, button=None):
    """Baklava dikişli dolgu (kapitone). Yükseklik alanı: h(x, y) = d √|sin πa · sin πb|, a = (x + y)/c, b = (x − y)/c; dikişlerde sıfır,
    baklavanın ortasında en çok. Kenarlarda ∜ ile iner. Normaller sonlu farktan."""
    n = g.norm(g.cross(u, v))
    nx, ny = max(2, round(w / step)), max(2, round(h / step))

    def height(x, y):
        a, b = (x + y) / cell, (x - y) / cell
        q = abs(math.sin(math.pi * a) * math.sin(math.pi * b)) ** 0.5
        e = min(1.0, 16 * max(x / w * (1 - x / w), 0)) * min(1.0, 16 * max(y / h * (1 - y / h), 0))
        return depth * (0.25 + 0.75 * q) * max(e, 0) ** 0.25

    def at(x, y):
        return g.add(g.add(origin, g.mul(u, x)), g.add(g.mul(v, y), g.mul(n, height(x, y))))

    def normal(x, y):
        e = 0.35 * step
        dx = (height(min(x + e, w), y) - height(max(x - e, 0), y)) / (min(x + e, w) - max(x - e, 0))
        dy = (height(x, min(y + e, h)) - height(x, max(y - e, 0))) / (min(y + e, h) - max(y - e, 0))
        return g.norm(g.sub(n, g.add(g.mul(u, dx), g.mul(v, dy))))
    pts = [[(at(w * i / nx, h * j / ny), normal(w * i / nx, h * j / ny)) for i in range(nx + 1)] for j in range(ny + 1)]
    for j in range(ny):
        for i in range(nx):
            a, b, c, d = pts[j][i], pts[j][i + 1], pts[j + 1][i + 1], pts[j + 1][i]
            m.tri(mat, a[0], b[0], c[0], a[1], b[1], c[1], outward=n)
            m.tri(mat, a[0], c[0], d[0], a[1], c[1], d[1], outward=n)
    if button:
        half = cell / 2
        for i in range(1, int(w / half)):
            for j in range(1, int(h / half)):
                x, y = i * half, j * half
                if (i + j) % 2 == 0 and x < w - 0.03 and y < h - 0.03:
                    c = at(x, y)
                    m.merge(g.tube(button, g.sub(c, g.mul(n, 0.004)), g.add(c, g.mul(n, 0.006)), 0.011, 8))


def yastik(mat, size, center=(0, 0, 0), m=g.IDENTITY, r=0.05, puff=0.0, n=6):
    """Köşeleri r yarıçapla yuvarlatılmış kutu; puff: yüz ortalarının şişkinliği (m). Yüzey = iç kutu + r · normal."""
    out = g.Model()
    h = [s / 2 for s in size]
    r = min(r, 0.98 * min(h))

    def samples(half):
        inner = half - r
        edge = [math.tan(math.radians(45 * i / 4)) * r for i in range(4, 0, -1)]
        mid = [-inner + 2 * inner * i / n for i in range(n + 1)]
        return [-inner - e for e in edge] + mid + [inner + e for e in reversed(edge)]

    def surface(p):
        q = [max(-(h[i] - r), min(h[i] - r, p[i])) for i in range(3)]
        d = g.norm(g.sub(p, q))
        bulge = 1.0
        k = max(range(3), key=lambda i: abs(d[i]))
        for i in range(3):
            if i != k:
                bulge *= max(0.0, 1 - (p[i] / h[i]) ** 2)
        return g.add(g.add(q, g.mul(d, r)), g.mul(d, puff * bulge)), d
    for k in range(3):
        i, j = (k + 1) % 3, (k + 2) % 3
        a, b = samples(h[i]), samples(h[j])
        for s in (1, -1):
            grid = []
            for y in b:
                row = []
                for x in a:
                    p = [0, 0, 0]
                    p[k], p[i], p[j] = s * h[k], x, y
                    row.append(surface(p))
                grid.append(row)
            axis = tuple(s if q == k else 0 for q in range(3))
            for y in range(len(b) - 1):
                for x in range(len(a) - 1):
                    A, B, C, D = grid[y][x], grid[y][x + 1], grid[y + 1][x + 1], grid[y + 1][x]
                    out.tri(mat, A[0], B[0], C[0], A[1], B[1], C[1], outward=g.add(axis, A[1]))
                    out.tri(mat, A[0], C[0], D[0], A[1], C[1], D[1], outward=g.add(axis, A[1]))
    res = g.Model()
    res.merge(out, m, center)
    return res


def ekran(m, name, page, center, right, up, w, h, strength=1.0):
    """Çerçeveli canlı ekran. right, up birim; görünen yüz right × up yönündedir."""
    n = g.norm(g.cross(right, up))
    rot = tuple(tuple((right[i], up[i], n[i])[j] for j in range(3)) for i in range(3))
    m.merge(g.chamfer_box(TRIM, (w + 0.035, h + 0.035, 0.022), g.sub(center, g.mul(n, 0.012)), rot, 0.006))
    mat = g.Material("ekran_" + name, (0.01, 0.012, 0.016), 0.0, 0.60, emissive=(1.0, 1.0, 1.0), emissive_strength=strength)
    c = g.add(center, g.mul(n, 0.002))
    tl = g.add(g.sub(c, g.mul(right, w / 2)), g.mul(up, h / 2))
    e1, e2 = g.mul(right, w), g.mul(up, -h)
    # Doku koordinatı gövde ekseninde hesaplanır (model birleştirildikten sonra).
    mat.screen = ("display:" + page, g.apply(BODY, tl), g.apply(BODY, e1), g.apply(BODY, e2))
    m.poly(mat, [tl, g.add(tl, e1), g.add(g.add(tl, e1), e2), g.add(tl, e2)], n)


def tus_takimi(m, origin, u, v, cols, rows, pitch, size, seed):
    """Işıklı düğme alanı: çoğu mat, bir bölümü yanar."""
    n = g.norm(g.cross(u, v))
    rot = tuple(tuple((u[i], v[i], n[i])[j] for j in range(3)) for i in range(3))
    for r in range(rows):
        for c in range(cols):
            q = (c * 7 + r * 13 + seed * 5 + c * r * 3) % 11
            mat = KEYS[(c + r * 2 + seed) % len(KEYS)] if q < 5 else KEY_OFF
            p = g.add(origin, g.add(g.mul(u, (c + 0.5) * pitch), g.mul(v, (r + 0.5) * pitch)))
            m.merge(g.chamfer_box(mat, (size, size * 0.72, 0.012), g.add(p, g.mul(n, 0.005)), rot, 0.003))


def salter(m, origin, u, v, count, pitch, seed):
    """Metal devirmeli anahtarlar, altlarında durum lambası."""
    n = g.norm(g.cross(u, v))
    for i in range(count):
        p = g.add(origin, g.mul(u, (i + 0.5) * pitch))
        m.merge(g.tube(CHROME, p, g.add(p, g.mul(n, 0.006)), 0.008, 10))
        tilt = 0.55 if (i * 5 + seed) % 3 else -0.55
        m.merge(g.cone(CHROME, p, g.add(p, g.add(g.mul(n, 0.026), g.mul(v, 0.026 * tilt))), 0.0028, 0.0045, 8))
        lamp = g.add(p, g.mul(v, -0.024))
        m.merge(g.tube(KEYS[(i + seed) % 4] if tilt > 0 else KEY_OFF, lamp, g.add(lamp, g.mul(n, 0.004)), 0.0045, 8))


def dugme(m, p, n, r, mat):
    m.merge(g.tube(TRIM, p, g.add(p, g.mul(n, 0.006)), r * 1.25, 18))
    m.merge(g.cone(mat, g.add(p, g.mul(n, 0.006)), g.add(p, g.mul(n, 0.024)), r, r * 0.86, 18))


def kabuk(m, kutu, hull, armor, stripe, dark):
    """Kabin ve burun: dış levhalar, iç kaplama, camlar, kaburgalar."""
    roof = (-0.80, 0.80, 0.35, 3.25)
    shoulder = (-0.82, 0.82, 1.55, 3.25)
    side = (-0.86, 0.86, 2.05, 3.25)
    for k, win in ((0, side), (1, shoulder), (2, roof), (3, shoulder), (4, side), (5, None), (6, None), (7, None)):
        panel_with_window(m, k, F_AFT, F_SHOULDER, win, hull if k in (0, 4) else armor, SHELL)
    for k in (0, 1, 2, 3, 4):
        window(m, k, -0.93, 0.93, F_SHOULDER + 0.06, F_NOSE - 0.05, TRIM)
        for a, b in ((-1, -0.93), (0.93, 1)):
            face_quad(m, hull, k, a, b, F_SHOULDER, F_NOSE)
            face_quad(m, TRIM, k, a, b, F_SHOULDER, F_NOSE, R_IN, True)
        for a, b in ((F_SHOULDER, F_SHOULDER + 0.06), (F_NOSE - 0.05, F_NOSE)):
            face_quad(m, hull, k, -0.93, 0.93, a, b)
            face_quad(m, TRIM, k, -0.93, 0.93, a, b, R_IN, True)
    for k in (5, 6, 7):
        face_quad(m, armor, k, -1, 1, F_SHOULDER, F_NOSE)
        face_quad(m, TRIM, k, -1, 1, F_SHOULDER, F_NOSE, R_IN, True)
    # Burun ucu: çerçeve halkası ve ön cam
    ring_out, ring_in = R_NOSE, R_NOSE - R_IN
    for k in range(8):
        a, b = corner(k, ring_out), corner(k + 1, ring_out)
        c, d = corner(k, ring_in), corner(k + 1, ring_in)
        m.poly(hull, [P(*a, F_NOSE), P(*b, F_NOSE), P(*d, F_NOSE), P(*c, F_NOSE)], P(0, 0, 1))
        m.poly(TRIM, [P(*c, F_NOSE), P(*d, F_NOSE), P(*d, F_NOSE - 0.06), P(*c, F_NOSE - 0.06)], P(-c[0] - d[0], -c[1] - d[1], 0))
    m.poly(GLASS, [P(*corner(k, ring_in), F_NOSE - 0.01) for k in range(8)], P(0, 0, 1))
    m.poly(GLASS_IN, [P(*corner(k, ring_in), F_NOSE - 0.05) for k in range(8)], P(0, 0, -1))
    # Boyuna kaburgalar (dışta metal, içte karbon) ve enine kuşaklar
    for k in range(8):
        for r0, r1, mat, rad in ((radius(F_AFT), radius(F_SHOULDER), dark, 0.035), (radius(F_AFT, R_IN), radius(F_SHOULDER, R_IN), CARBON, 0.028)):
            a, b = corner(k, r0), corner(k, r1)
            m.merge(g.tube(mat, P(*a, AFT_WALL if mat is CARBON else F_AFT), P(*b, F_SHOULDER), rad, 10))
        for inset, mat, rad in ((0.0, dark, 0.035), (R_IN, CARBON, 0.024)):
            a, b = corner(k, radius(F_SHOULDER, inset)), corner(k, radius(F_NOSE, inset))
            m.merge(g.tube(mat, P(*a, F_SHOULDER), P(*b, F_NOSE), rad, 10))
        for f, mat, inset, rad in ((F_AFT, dark, 0, 0.04), (1.42, stripe, 0, 0.03), (F_SHOULDER, dark, 0, 0.045), (F_NOSE, dark, 0, 0.035), (1.42, CARBON, R_IN, 0.028), (F_SHOULDER, CARBON, R_IN, 0.028)):
            a, b = corner(k, radius(f, inset)), corner(k + 1, radius(f, inset))
            m.merge(g.tube(mat, P(*a, f), P(*b, f), rad, 8))
    # Zemin (halı) ve arka perde
    m.poly(CARPET, [P(-0.98, FLOOR, AFT_WALL), P(0.98, FLOOR, AFT_WALL), P(0.98, FLOOR, F_SHOULDER), P(0.50, FLOOR, 4.35), P(-0.50, FLOOR, 4.35), P(-0.98, FLOOR, F_SHOULDER)], (0, 1, 0))
    m.poly(SHELL, [P(*corner(k, R_CABIN - R_IN), AFT_WALL) for k in range(8)], P(0, 0, 1))


def kaptan_koltugu(m):
    """Yarış koltuğu biçiminde deri kaptan koltuğu; oturan göz (0; 0,25; 3,20)."""
    f0 = 3.02
    tilt = g.rot_x(14)   # sırt geriye yatık (h yukarı, +z geri)
    m.merge(g.tube(CHROME, P(0, FLOOR, f0 + 0.05), P(0, -0.62, f0 + 0.05), 0.05, 20))
    m.merge(g.tube(TRIM, P(0, FLOOR, f0 + 0.05), P(0, FLOOR + 0.03, f0 + 0.05), 0.26, 28))
    m.merge(g.chamfer_box(TRIM, (0.44, 0.06, 0.46), P(0, -0.60, f0 + 0.05)))
    m.merge(yastik(LEATHER, (0.40, 0.14, 0.50), P(0, -0.51, f0 + 0.06), r=0.055, puff=0.025))
    back = P(0, -0.11, f0 - 0.25)

    def on_back(x, y, z):   # sırtlık düzleminde yer (z öne)
        return g.add(back, g.apply(tilt, (x, y, -z)))
    m.merge(yastik(LEATHER, (0.42, 0.74, 0.13), back, tilt, 0.055, 0.02))
    # Sırtın ortası kapitone, konyak
    kapitone(m, LEATHER_COGNAC, on_back(-0.115, -0.30, 0.074), (1, 0, 0), g.apply(tilt, (0, 1, 0)), 0.23, 0.50, 0.115, 0.026, 0.0125, PIPING)
    for sx in (1, -1):
        m.merge(yastik(LEATHER, (0.10, 0.60, 0.20), on_back(sx * 0.20, -0.04, 0.05), g.mat_mul(tilt, g.rot_y(-sx * 20)), 0.045, 0.012))
        m.merge(yastik(LEATHER, (0.10, 0.17, 0.48), P(sx * 0.215, -0.47, f0 + 0.07), g.rot_z(-sx * 10), 0.045, 0.01))
        m.merge(g.tube(PIPING, on_back(sx * 0.135, -0.33, 0.085), on_back(sx * 0.135, 0.33, 0.085), 0.006, 8))
        # Kolçak
        m.merge(g.tube(CHROME, P(sx * 0.31, -0.58, f0 - 0.02), P(sx * 0.31, -0.33, f0 - 0.02), 0.018, 12))
        m.merge(yastik(LEATHER, (0.085, 0.055, 0.34), P(sx * 0.31, -0.31, f0 + 0.08), r=0.025))
    m.merge(yastik(LEATHER, (0.27, 0.17, 0.10), on_back(0, 0.44, 0.03), tilt, 0.045, 0.015))
    m.merge(yastik(LEATHER_COGNAC, (0.20, 0.10, 0.05), on_back(0, 0.43, 0.085), tilt, 0.024, 0.01))
    # Arka yüz: karbon kabuk
    m.merge(g.chamfer_box(CARBON, (0.40, 0.70, 0.025), on_back(0, 0, -0.075), tilt, 0.01))


def gosterge_paneli(m):
    right, tiltdeg = (1, 0, 0), 24
    up = g.norm(P(0, math.cos(math.radians(tiltdeg)), math.sin(math.radians(tiltdeg))))
    # Dört ana ekran: göze dönük yay
    for i, page in enumerate(("radar", "gemi", "silah", "seyir")):
        yaw = (i - 1.5) * -18.0   # sağdaki ekran sola bakar
        r = g.apply(g.rot_y(yaw), right)
        u = g.apply(g.rot_y(yaw), up)
        a = math.radians((i - 1.5) * 23.0)
        c = P(1.00 * math.sin(a), -0.115, 3.20 + 1.00 * math.cos(a) - 0.03)
        ekran(m, page, page, c, r, u, 0.375, 0.375 * 320 / 512)
        n = g.norm(g.cross(r, u))
        # Ekran altı: tuş sırası, anahtarlar
        base = g.add(c, g.add(g.mul(u, -0.205), g.mul(n, 0.012)))
        rot = tuple(tuple((r[q], u[q], n[q])[j] for j in range(3)) for q in range(3))
        m.merge(g.chamfer_box(CARBON, (0.40, 0.13, 0.02), g.sub(base, g.mul(n, 0.012)), rot, 0.006))
        tus_takimi(m, g.add(base, g.add(g.mul(r, -0.18), g.mul(u, 0.005))), r, u, 9, 1, 0.040, 0.030, i)
        salter(m, g.add(base, g.add(g.mul(r, -0.18), g.mul(u, -0.018))), r, u, 7, 0.036, i)
        dugme(m, g.add(base, g.add(g.mul(r, 0.115), g.mul(u, -0.028))), n, 0.014, CHROME)
        dugme(m, g.add(base, g.add(g.mul(r, 0.160), g.mul(u, -0.028))), n, 0.014, PIPING)
    # Güneşlik (ekranların üstünde), alt gövde
    for i in range(4):
        a = math.radians((i - 1.5) * 23.0)
        yaw = (i - 1.5) * -23.0
        m.merge(g.chamfer_box(LEATHER, (0.47, 0.035, 0.24), P(1.09 * math.sin(a), 0.040, 3.20 + 1.09 * math.cos(a)), g.rot_y(yaw), 0.012))
        m.merge(g.chamfer_box(TRIM, (0.47, 0.60, 0.05), P(1.08 * math.sin(a), -0.62, 3.20 + 1.08 * math.cos(a)), g.rot_y(yaw), 0.01))
    # Pedallar
    for sx in (1, -1):
        m.merge(g.chamfer_box(CHROME, (0.11, 0.20, 0.02), P(sx * 0.14, -0.86, 4.02), g.rot_x(-35), 0.006))
    # Yan konsollar: gaz kolu (sol), kumanda kolu (sağ), tuşlar
    for sx in (1, -1):
        cx = sx * 0.66
        m.merge(g.chamfer_box(TRIM, (0.30, 0.52, 1.00), P(cx, -0.72, 3.32)))
        m.merge(g.chamfer_box(CARBON, (0.30, 0.02, 1.00), P(cx, -0.45, 3.32), bevel=0.006))
        m.merge(yastik(LEATHER, (0.05, 0.06, 1.0), P(cx - sx * 0.155, -0.455, 3.32), r=0.022))
        z = -0.438
        tus_takimi(m, P(cx - 0.12, z, 2.90), (1, 0, 0), (0, 0, -1), 5, 5, 0.048, 0.036, 3 + sx)
        salter(m, P(cx - 0.12, z, 3.21), (1, 0, 0), (0, 0, -1), 6, 0.040, 2 + sx)
        for q in range(3):
            dugme(m, P(cx - 0.08 + 0.08 * q, z, 3.29), (0, 1, 0), 0.018, (CHROME, PIPING, CHROME)[q])
        base = P(cx, z, 3.50)
        m.merge(g.cone(LEATHER, base, g.add(base, (0, 0.05, 0)), 0.065, 0.03, 20))
        if sx > 0:      # kumanda kolu
            top = g.add(base, (0, 0.20, 0.02))
            m.merge(g.tube(CHROME, base, top, 0.012, 12))
            m.merge(yastik(LEATHER, (0.045, 0.15, 0.055), top, g.rot_x(12), 0.02))
            m.merge(g.tube(KEYS[3], g.add(top, (0, 0.072, 0)), g.add(top, (0, 0.086, 0)), 0.011, 12))
        else:           # çift gaz kolu
            for q in (-0.028, 0.028):
                top = g.add(base, (q, 0.15, -0.05))
                m.merge(g.tube(CHROME, g.add(base, (q, 0, 0)), top, 0.008, 10))
                m.merge(yastik(PIPING if q > 0 else LEATHER, (0.045, 0.05, 0.07), top, r=0.018))
    # Tavan paneli: omuz kuşağında anahtar sıraları (iki cam arasında)
    for sx in (1, -1):
        m.merge(g.chamfer_box(TRIM, (0.13, 0.05, 1.15), P(sx * 0.60, 1.28, 2.60), g.rot_z(sx * 22), 0.01))
        ux = g.apply(g.rot_z(sx * 22), (1, 0, 0))
        n = g.apply(g.rot_z(sx * 22), (0, -1, 0))
        o = g.add(P(sx * 0.60, 1.28, 2.10), g.mul(n, 0.027))
        tus_takimi(m, g.add(o, g.mul(ux, -0.05)), (0, 0, -1), g.cross(n, (0, 0, -1)), 14, 1, 0.055, 0.036, 6 + sx)
        salter(m, g.add(o, g.mul(ux, 0.03)), (0, 0, -1), g.cross(n, (0, 0, -1)), 16, 0.045, 4 + sx)


def dinlenme_alani(m):
    # Deri kanepe (solda, sağa bakar): f −0,55…1,30
    f0, f1 = -0.55, 1.30
    mid, span = 0.5 * (f0 + f1), f1 - f0
    m.merge(g.chamfer_box(TRIM, (0.62, 0.22, span), P(-0.92, -0.87, mid)))
    n = 3
    for i in range(n):
        c = f0 + span * (i + 0.5) / n
        m.merge(yastik(LEATHER_COGNAC, (0.60, 0.20, span / n - 0.012), P(-0.86, -0.66, c), r=0.07, puff=0.035))
    # Sırt: eğik kapitone panel
    lean = g.norm((-0.30, 1.0, 0.0))
    kapitone(m, LEATHER_COGNAC, P(-1.06, -0.58, f1), (0, 0, 1), lean, span, 0.60, 0.20, 0.060, 0.022, PIPING)
    m.merge(yastik(LEATHER_COGNAC, (0.16, 0.11, span), P(-1.27, 0.02, mid), r=0.05))
    for f in (f0 - 0.01, f1 + 0.01):   # sırtın yan kapakları
        m.merge(yastik(LEATHER_COGNAC, (0.17, 0.66, 0.08), P(-1.17, -0.27, f), g.rot_z(16.7), 0.035))
    for f in (f0 - 0.02, f1 + 0.02):
        m.merge(yastik(LEATHER_COGNAC, (0.62, 0.40, 0.15), P(-0.88, -0.66, f), r=0.07, puff=0.015))
    # Kırlentler
    m.merge(yastik(LEATHER_CREAM, (0.36, 0.36, 0.13), P(-0.93, -0.37, 1.10), g.mat_mul(g.rot_y(60), g.rot_x(16)), 0.055, 0.05))
    m.merge(yastik(CARPET, (0.34, 0.34, 0.12), P(-0.93, -0.38, -0.36), g.mat_mul(g.rot_y(112), g.rot_x(14)), 0.05, 0.05))
    # Puf (sağda)
    puf = g.lathe(LEATHER_CREAM, [(0.0, -0.98), (0.24, -0.98), (0.33, -0.90), (0.36, -0.78), (0.33, -0.66), (0.25, -0.58), (0.10, -0.555), (0.0, -0.55)], 36, closed=True, crease_deg=60)
    m.merge(puf, g.IDENTITY, P(0.60, 0, 1.78))
    m.merge(g.tube(PIPING, P(0.60, -0.553, 1.78), P(0.60, -0.535, 1.78), 0.025, 16))
    # Sehpa yerine duvar dolabı ve büyük ekran (sağda)
    m.merge(g.chamfer_box(TRIM, (0.42, 0.40, 1.45), P(0.90, -0.80, 0.22)))
    m.merge(g.chamfer_box(CARBON, (0.45, 0.025, 1.50), P(0.90, -0.59, 0.22), bevel=0.008))
    for f in (-0.13, 0.35):
        m.merge(g.tube(CHROME, P(0.685, -0.76, f), P(0.685, -0.76, f + 0.18), 0.006, 8))
    ekran(m, "salon", "oyun", P(1.325, 0.10, 0.22), (0, 0, 1), (0, 1, 0), 1.12, 0.70)
    # Bilgisayar kasası: cam yüzünden iki ışıklı pervane görünür
    cf = 0.76
    m.merge(g.chamfer_box(TRIM, (0.02, 0.36, 0.34), P(1.02, -0.395, cf), bevel=0.005))
    for h in (-0.57, -0.22):
        m.merge(g.chamfer_box(TRIM, (0.22, 0.02, 0.34), P(0.92, h, cf), bevel=0.005))
    for f in (cf - 0.165, cf + 0.165):
        m.merge(g.chamfer_box(TRIM, (0.22, 0.34, 0.012), P(0.92, -0.395, f), bevel=0.004))
    m.poly(CASE_GLASS, [P(0.815, -0.56, cf - 0.16), P(0.815, -0.56, cf + 0.16), P(0.815, -0.23, cf + 0.16), P(0.815, -0.23, cf - 0.16)], (-1, 0, 0))
    for h, mat in ((-0.475, FAN_A), (-0.315, FAN_B)):
        for q in range(20):
            a0, a1 = 2 * math.pi * q / 20, 2 * math.pi * (q + 1) / 20
            m.merge(g.tube(mat, P(0.93, h + 0.066 * math.sin(a0), cf + 0.066 * math.cos(a0)), P(0.93, h + 0.066 * math.sin(a1), cf + 0.066 * math.cos(a1)), 0.005, 6))
        for q in range(7):
            a = 2 * math.pi * q / 7
            m.merge(g.box(KEY_OFF, (0.004, 0.022, 0.050), (0, 0, 0), g.IDENTITY), g.rot_x(math.degrees(a)), P(0.94, h + 0.033 * math.sin(a), cf + 0.033 * math.cos(a)))
    # Oyun kolu, kupa, kulaklık
    pad = P(0.80, -0.560, 0.30)
    m.merge(yastik(LEATHER_CREAM, (0.075, 0.032, 0.13), pad, r=0.015))
    for s in (1, -1):
        m.merge(yastik(LEATHER_CREAM, (0.09, 0.030, 0.04), g.add(pad, (-0.035, -0.004, s * 0.055)), g.rot_y(s * 14), 0.0145))
        m.merge(g.tube(TRIM, g.add(pad, (-0.012, 0.012, s * 0.028)), g.add(pad, (-0.012, 0.026, s * 0.028)), 0.010, 12))
    m.merge(g.tube(PIPING, P(0.84, -0.577, 0.02), P(0.84, -0.485, 0.02), 0.040, 24))
    m.merge(g.tube(TRIM, P(0.84, -0.486, 0.02), P(0.84, -0.483, 0.02), 0.034, 24))
    # Arka duvar: kapı, kapitone kanatlar, raf
    fw = AFT_WALL
    m.merge(g.chamfer_box(CARBON, (0.80, 1.82, 0.05), P(0.05, -0.08, fw + 0.02)))
    m.merge(g.chamfer_box(TRIM, (0.68, 1.70, 0.04), P(0.05, -0.08, fw + 0.05)))
    kapitone(m, LEATHER, P(0.33, -0.75, fw + 0.072), (-1, 0, 0), (0, 1, 0), 0.56, 1.36, 0.19, 0.030, 0.024, KEY_OFF)
    m.merge(g.tube(CHROME, P(0.36, -0.18, fw + 0.12), P(0.36, 0.10, fw + 0.12), 0.012, 12))
    for x0, w in ((-0.42, 0.52), (1.02, 0.46)):
        kapitone(m, LEATHER_CREAM, P(x0, -0.42, fw + 0.004), (-1, 0, 0), (0, 1, 0), w, 0.86, 0.24, 0.045, 0.030, PIPING)
    # Altıgen ışık panelleri (kapının üstünde)
    for q, (x, h) in enumerate(((-0.30, 1.02), (-0.13, 1.12), (0.05, 1.02), (0.23, 1.12), (0.40, 1.02))):
        m.merge(g.prism((FAN_A, KEYS[4], FAN_B, KEYS[4], FAN_A)[q], 6, 0.088, 0.088, 0.0, 0.015), g.rot_x(90), P(x, h, fw + 0.005))
    # Kapitone duvarlar: yan ve omuz yüzlerinin arka bölümü, tavanın arkası
    for k, h0, w in ((3, F_AFT + 0.18, 2.10), (1, F_AFT + 0.18, 2.10), (2, F_AFT + 0.18, 0.96)):
        a, b = face_point(k, -0.9, h0, R_IN + 0.002), face_point(k, 0.9, h0, R_IN + 0.002)
        kapitone(m, LEATHER_CREAM if k != 2 else LEATHER, a, g.norm(g.sub(b, a)), (0, 0, -1), g.length(g.sub(b, a)), w, 0.24, 0.045, 0.030, PIPING if k != 2 else None)
    for k, f, w in ((4, 1.46, 0.52), (0, 1.12, 0.86)):
        a, b = face_point(k, -0.9, f, R_IN + 0.002), face_point(k, 0.9, f, R_IN + 0.002)
        kapitone(m, LEATHER, a, g.norm(g.sub(b, a)), (0, 0, -1), g.length(g.sub(b, a)), w, 0.24, 0.045, 0.030, PIPING)


def silahlar(m, kutu, hull, armor, stripe):
    dark, silver = g.DARK, g.SILVER
    ring = lambda mat, x, z, y0, y1, r: m.merge(g.tube(mat, (x, y0, z), (x, y1, z), r, 24))
    # Yan taşıyıcılar: dört kovan için gövdeden dışa kiriş
    for sx in (1, -1):
        for y, z in ((3.0, 0.50), (3.7, 0.50), (0.9, -0.50), (1.6, -0.50)):
            m.merge(kutu(armor, (0.40, 0.16, 0.12), (sx * 1.69, y, z)))
    # Kinetik: altı namlulu döner top (ağız 1,95; 4,95; 0,55)
    x, z = 1.95, 0.55
    m.merge(kutu(hull, (0.44, 1.25, 0.46), (x, 3.25, z)))
    m.merge(kutu(armor, (0.48, 0.45, 0.50), (x, 2.85, z)))
    m.merge(kutu(stripe, (0.45, 0.07, 0.47), (x, 3.62, z)))
    ring(dark, x, z, 3.85, 4.02, 0.17)
    for q in range(6):
        a = math.radians(60 * q)
        ring(dark, x + 0.085 * math.cos(a), z + 0.085 * math.sin(a), 3.95, 4.95, 0.030)
    ring(silver, x, z, 3.95, 4.75, 0.035)
    for y in (4.30, 4.72):
        ring(dark, x, z, y, y + 0.06, 0.135)
    m.merge(g.tube(silver, (x - 0.30, 2.7, z + 0.05), (x - 0.30, 3.5, z + 0.05), 0.11, 18))   # mühimmat tamburu
    # Plazma topu (−1,95; 4,75; 0,55): halkalı namlu, soğutma kanatları
    x = -1.95
    m.merge(kutu(hull, (0.46, 1.25, 0.46), (x, 3.25, z)))
    m.merge(kutu(stripe, (0.47, 0.07, 0.47), (x, 3.62, z)))
    for q in range(5):
        m.merge(kutu(dark, (0.58, 0.05, 0.52), (x, 2.80 + 0.13 * q, z)))
    m.merge(g.lathe(dark, [(0.10, 3.85), (0.20, 3.90), (0.20, 4.05), (0.13, 4.12), (0.13, 4.55), (0.19, 4.75), (0.15, 4.75), (0.09, 4.55), (0.09, 3.85)], 28, closed=True, crease_deg=30), g.IDENTITY, (x, 0, z))
    pink = m_plasma()
    for y in (4.17, 4.29, 4.41):
        ring(pink, x, z, y, y + 0.045, 0.155)
    ring(pink, x, z, 4.50, 4.54, 0.088)
    # Railgun: sırtta çift ray (ağız 0; 4,7; −1,8), arası bobinli
    m.merge(kutu(armor, (0.60, 2.0, 0.26), (0, 0.10, -1.66)))
    m.merge(kutu(hull, (0.46, 1.1, 0.34), (0, -0.35, -1.80)))
    for sx in (1, -1):
        m.merge(kutu(dark, (0.09, 4.30, 0.20), (sx * 0.12, 2.55, -1.80)))
        m.merge(kutu(silver, (0.02, 4.20, 0.06), (sx * 0.066, 2.55, -1.80)))
    for q in range(9):
        y = 0.75 + 0.45 * q
        m.merge(kutu(armor, (0.38, 0.10, 0.05), (0, y, -1.925)))
        m.merge(kutu(armor, (0.38, 0.10, 0.05), (0, y, -1.675)))
        m.merge(kutu(COIL, (0.30, 0.035, 0.012), (0, y + 0.07, -1.905)))
    for y in (1.0, 2.4, 3.6):
        m.merge(kutu(armor, (0.10, 0.12, 0.20), (0, y, -1.60)))
    # Lazer: çenede küresel taret (ayna 0; 4,75; 1,40)
    m.merge(kutu(armor, (0.55, 0.9, 0.30), (0, 3.95, 1.36)))
    m.merge(g.lathe(hull, [(0.0, -0.27), (0.13, -0.235), (0.235, -0.13), (0.27, 0.0), (0.235, 0.13), (0.17, 0.21), (0.17, 0.30), (0.145, 0.30), (0.145, 0.20), (0.0, 0.20)], 32, closed=True, crease_deg=30), g.IDENTITY, (0, 4.45, 1.40))
    ring(LENS, 0, 1.40, 4.655, 4.668, 0.140)
    m.merge(g.lathe(silver, [(0.142, 4.65), (0.176, 4.65), (0.176, 4.76), (0.142, 4.76)], 28, closed=True, crease_deg=30), g.IDENTITY, (0, 0, 1.40))   # halka: mercek açık
    for sx in (1, -1):
        m.merge(kutu(dark, (0.07, 0.42, 0.20), (sx * 0.30, 4.36, 1.36)))
    # Nova: altta küre çekirdekli atıcı (ağız 0; 3,6; 1,85)
    m.merge(kutu(armor, (0.50, 1.5, 0.28), (0, 2.05, 1.62)))
    ring(hull, 0, 1.85, 1.4, 2.5, 0.23)
    for q in range(6):
        a = math.radians(60 * q)
        px, pz = 0.20 * math.cos(a), 1.85 + 0.20 * math.sin(a)
        m.merge(g.tube(silver, (px, 2.45, pz), (px, 3.25, pz), 0.022, 10))
    m.merge(g.lathe(CORE, [(0.0, -0.13), (0.065, -0.1126), (0.1126, -0.065), (0.13, 0.0), (0.1126, 0.065), (0.065, 0.1126), (0.0, 0.13)], 24, closed=True, crease_deg=60), g.IDENTITY, (0, 2.85, 1.85))
    m.merge(g.lathe(dark, [(0.16, 3.20), (0.26, 3.24), (0.26, 3.45), (0.20, 3.60), (0.15, 3.60), (0.15, 3.20)], 28, closed=True, crease_deg=30), g.IDENTITY, (0, 0, 1.85))
    # Ağ atıcı (−0,75; 2,9; 1,72)
    x, z = -0.75, 1.72
    m.merge(kutu(armor, (0.26, 0.9, 0.34), (x, 1.9, 1.50)))
    ring(g.PANEL, x, z, 1.5, 2.8, 0.20)
    ring(stripe, x, z, 2.62, 2.72, 0.21)
    m.merge(g.lathe(dark, [(0.20, 2.72), (0.25, 2.90), (0.22, 2.90), (0.17, 2.72)], 24, closed=True, crease_deg=30), g.IDENTITY, (x, 0, z))
    # Önleyici: 2 × 2 füze kovanı (1,95; 1,9; −0,55), ağızlarda füze burunları
    x, z = 1.95, -0.55
    m.merge(kutu(hull, (0.60, 1.65, 0.60), (x, 1.05, z)))
    m.merge(kutu(stripe, (0.61, 0.08, 0.61), (x, 1.62, z)))
    warhead = g.Material("fuze_basligi", (0.85, 0.12, 0.08), 0.0, 0.35)
    for dx in (0.14, -0.14):
        for dz in (0.14, -0.14):
            m.merge(g.lathe(dark, [(0.118, 1.86), (0.118, 1.92), (0.098, 1.92), (0.098, 1.70), (0.118, 1.70)], 20, closed=True, crease_deg=30), g.IDENTITY, (x + dx, 0, z + dz))
            m.merge(g.cone(warhead, (x + dx, 1.86, z + dz), (x + dx, 1.99, z + dz), 0.075, 0.015, 18))
    # Enerji roketleri: altıgen petek, 7 tüp (−1,95; 1,9; −0,55)
    x = -1.95
    m.merge(g.prism(hull, 6, 0.36, 0.36, 0.25, 1.86), g.IDENTITY, (x, 0, z))
    m.merge(g.prism(stripe, 6, 0.37, 0.37, 1.58, 1.66), g.IDENTITY, (x, 0, z))
    m.merge(g.prism(armor, 6, 0.24, 0.36, 0.0, 0.25), g.IDENTITY, (x, 0, z))
    for q in range(7):
        a = math.radians(60 * q)
        dx, dz = (0.0, 0.0) if q == 6 else (0.205 * math.cos(a), 0.205 * math.sin(a))
        ring(dark, x + dx, z + dz, 1.84, 1.90, 0.090)
        ring(COIL, x + dx, z + dz, 1.895, 1.905, 0.060)
    # EMP: motor bölmesini saran bobin halkaları
    for y in (-2.45, -2.20, -1.95):
        for q in range(24):
            a0, a1 = 2 * math.pi * q / 24, 2 * math.pi * (q + 1) / 24
            m.merge(g.tube(COIL if y == -2.20 else dark, (1.16 * math.cos(a0), y, 1.16 * math.sin(a0)), (1.16 * math.cos(a1), y, 1.16 * math.sin(a1)), 0.035 if y == -2.20 else 0.050, 8))


def m_plasma():
    return g.Material("plazma_agiz", (0.9, 0.2, 0.7), 0.0, 0.4, emissive=(1.0, 0.25, 0.8), emissive_strength=4.0)


def build(cv):
    kutu, hull, armor, stripe = cv.kutu, cv.HULL, cv.ARMOR, cv.STRIPE
    cabin = g.Model()
    kabuk(cabin, kutu, hull, armor, stripe, g.DARK)
    kaptan_koltugu(cabin)
    gosterge_paneli(cabin)
    dinlenme_alani(cabin)
    m = g.Model()
    m.merge(cabin, BODY)

    # Motor bölmesi ve kabine geçiş
    m.merge(g.prism(armor, 8, 1.05, 1.05, -2.6, -1.5, phase_deg=22.5))
    m.merge(g.prism(armor, 8, 1.05, R_CABIN, -1.5, F_AFT, phase_deg=22.5))
    m.merge(g.prism(g.DARK, 8, 0.85, 1.05, -3.0, -2.6, phase_deg=22.5))
    cv.zirh(m, hull, 8, 1.05, R_CABIN, -1.48, F_AFT - 0.02, 1, 22.5)
    cv.zirh(m, hull, 8, R_CABIN, R_CABIN, F_AFT + 0.02, 1.36, 2, 22.5, skip=((0, 0), (0, 1), (1, 0), (1, 1), (2, 0), (2, 1), (5, 0), (5, 1)))
    m.merge(g.lathe(g.DARK, [(0.18, -3.0), (0.22, -3.05), (0.55, -3.95), (0.51, -3.95)], 32, closed=True, crease_deg=20))
    # Yan motorlar (kurgu sürücü): ana motorla birlikte yanar
    for sx in (1, -1):
        m.merge(g.prism(hull, 12, 0.26, 0.30, -3.0, -1.3), g.IDENTITY, (sx * 1.32, 0, 0))
        m.merge(g.prism(stripe, 12, 0.31, 0.31, -1.6, -1.48), g.IDENTITY, (sx * 1.32, 0, 0))
        m.merge(g.lathe(g.DARK, [(0.14, -3.0), (0.16, -3.03), (0.28, -3.5), (0.25, -3.5)], 24, closed=True, crease_deg=20), g.IDENTITY, (sx * 1.32, 0, 0))
    # Radyatör kanatları
    for sx in (1, -1):
        m.merge(g.tube(g.SILVER, (sx * 1.45, 0.1, 0), (sx * 1.60, 0.1, 0), 0.06, 10))
        m.merge(kutu(cv.RADIATOR, (3.0, 1.6, 0.04), (sx * 3.05, 0.1, 0)))
        for y in (0.9, -0.7):
            m.merge(kutu(g.SILVER, (3.04, 0.04, 0.06), (sx * 3.05, y, 0)))
    m.merge(kutu(g.LAMP_RED, (0.06, 0.06, 0.06), (-4.57, 0.1, 0)))
    m.merge(kutu(g.LAMP_GREEN, (0.06, 0.06, 0.06), (4.57, 0.1, 0)))
    # RCS kümeleri (cabin_fittings.RCS ile aynı): arkada r 1,10, önde r 1,62
    for y, r in ((2.0, 1.62), (-2.2, 1.10)):
        for ang in (45, 135, 225, 315):
            a = math.radians(ang)
            cv.rcs_quad(m, (r * math.cos(a), y, r * math.sin(a)), (math.cos(a), 0.0, math.sin(a)))
    # Gövde ışık şeritleri
    for a in (45, 135, 225, 315):
        t = math.radians(a)
        m.merge(kutu(cv.BLUE_LAMP, (0.05, 0.9, 0.05), (1.04 * math.cos(t), -2.05, 1.04 * math.sin(t))))
    silahlar(m, kutu, hull, armor, stripe)
    return m
