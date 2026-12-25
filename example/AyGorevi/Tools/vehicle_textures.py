"""Kurgu araç ve istasyonların döşenebilir PBR dokuları (Assets/Models/Araclar/Dokular/).

Her küme üç dosyadır (glTF 2.0 metal-pürüzlülük düzeni):
  <ad>_renk.png    taban renk çarpanı (sRGB)
  <ad>_orm.png     R = örtme (AO), G = pürüzlülük çarpanı, B = metallik çarpanı
  <ad>_normal.png  teğet uzayı normali (+Y yukarı), yükseklik alanının merkezi farkla türevinden

  panel   gövde kaplaması: özyinelemeli bölünmüş levhalar, derz, perçin, kapak, çizik ve derz kiri
  folyo   çok katmanlı yalıtım (MLI): Voronoi hücrelerinde rastgele eğimli düzlemler (Worley 1996), buruşuk folyo
  hucre   güneş paneli: hücreler, gümüş iletken çizgiler
  metal   işlenmiş metal: ince yönlü çizikler
Hepsi yordamsal ve tohumludur; dış kaynak kullanılmaz.
Kullanım: attach(malzeme, küme, metre) malzemeye dokuyu bağlar; dokuları write_all() yazar.
"""
import os

import numpy as np
from PIL import Image

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
OUT = os.path.join(ROOT, "Assets", "Models", "Araclar", "Dokular")
URI = "../Dokular/"   # GLB'ler Araclar/<klasör>/ altındadır


def attach(material, name, metres):
    """Dokuyu bağlar; metres: dokunun bir tekrarının yüzeydeki boyu."""
    material.maps = {"base": URI + name + "_renk.png", "orm": URI + name + "_orm.png", "normal": URI + name + "_normal.png"}
    material.uv_metres = metres


def apply_common(g):
    """generate_moon_assets'in ortak malzemelerini bu süreçte dokulu ve fiziksel hâle getirir (metal ya da yalıtkan; arası yok)."""
    def physical(mat, srgb, metallic, roughness, name, metres):
        mat.base = [g.srgb_to_linear(c) for c in srgb] + [1.0]
        mat.metallic, mat.roughness = metallic, roughness
        attach(mat, name, metres)
    physical(g.GOLD, (0.96, 0.76, 0.36), 1.0, 0.46, "folyo", 1.0)
    physical(g.SILVER, (0.86, 0.87, 0.88), 1.0, 0.38, "metal", 0.5)
    physical(g.DARK, (0.44, 0.45, 0.47), 1.0, 0.48, "metal", 0.5)
    physical(g.PANEL, (0.56, 0.57, 0.60), 0.0, 0.62, "panel", 1.6)
    physical(g.WHITE, (0.90, 0.90, 0.88), 0.0, 0.65, "panel", 2.4)
    physical(g.SOLAR, (1.0, 1.0, 1.0), 1.0, 0.45, "hucre", 0.6)   # renk ve metallik (iletken çizgi) dokudan


def noise(n, cells, rng):
    """Döşenebilir değer gürültüsü (kübik yumuşatmalı), [0, 1]."""
    g = rng.random((cells, cells))
    t = np.arange(n) * cells / n
    i = t.astype(int)
    f = t - i
    f = f * f * (3 - 2 * f)
    j = (i + 1) % cells
    fx, fy = f[None, :], f[:, None]
    return (g[i][:, i] * (1 - fx) + g[i][:, j] * fx) * (1 - fy) + (g[j][:, i] * (1 - fx) + g[j][:, j] * fx) * fy


def fbm(n, cells, octaves, rng):
    out, amp, total = np.zeros((n, n)), 1.0, 0.0
    for _ in range(octaves):
        out += amp * noise(n, cells, rng)
        total += amp
        amp *= 0.5
        cells *= 2
    return out / total


def blur(a, passes):
    for _ in range(passes):
        a = (a + np.roll(a, 1, 0) + np.roll(a, -1, 0)) / 3
        a = (a + np.roll(a, 1, 1) + np.roll(a, -1, 1)) / 3
    return a


def write_png(name, pixels):
    """Geçici dosyaya yazıp yerine koyar: çıktı klasöründeki sabit bağlı kopya değişmesin."""
    path = os.path.join(OUT, name)
    Image.fromarray(pixels).save(path + ".yeni", format="PNG", optimize=True)
    os.replace(path + ".yeni", path)


def save(name, base, ao, rough, metal, height, texel_height):
    """height: metre; texel_height: metre/teksel (eğim gerçek ölçekte)."""
    os.makedirs(OUT, exist_ok=True)
    to8 = lambda a: np.clip(np.rint(a * 255), 0, 255).astype(np.uint8)
    write_png(name + "_renk.png", to8(base))
    write_png(name + "_orm.png", to8(np.dstack([ao, rough, metal])))
    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) / (2 * texel_height)
    dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) / (2 * texel_height)
    n = np.dstack([-dx, dy, np.ones_like(dx)])   # görüntü satırı aşağı artar: +Y yukarı için işaret döner
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    write_png(name + "_normal.png", to8(n * 0.5 + 0.5))
    print("yazıldı: Dokular/%s (%d²)" % (name, base.shape[0]))


def split(x, y, w, h, rng, out):
    if max(w, h) < 200 or (max(w, h) < 420 and rng.random() < 0.35):
        out.append((x, y, w, h))
        return
    k = rng.choice([0.33, 0.5, 0.5, 0.67])
    if w > h or (w == h and rng.random() < 0.5):
        a = int(w * k)
        split(x, y, a, h, rng, out)
        split(x + a, y, w - a, h, rng, out)
    else:
        a = int(h * k)
        split(x, y, w, a, rng, out)
        split(x, y + a, w, h - a, rng, out)


def panel():
    n, rng = 1024, np.random.default_rng(7)
    texel = 2.0 / n   # bir tekrar 2 m
    rects = []
    split(0, 0, n, n, rng, rects)
    yy, xx = np.mgrid[0:n, 0:n]
    height, tone, rough = np.zeros((n, n)), np.ones((n, n)), np.full((n, n), 0.72)
    seam = np.zeros((n, n))
    for x, y, w, h in rects:
        s = np.s_[y:y + h, x:x + w]
        lx, ly = xx[s] - x, yy[s] - y
        d = np.minimum(np.minimum(lx, w - 1 - lx), np.minimum(ly, h - 1 - ly)).astype(float)   # kenara uzaklık (teksel)
        height[s] = 0.004 * np.clip((d - 1.5) / 3.0, 0, 1) + rng.uniform(0, 0.0008)
        seam[s] = np.clip(1 - (d - 1.0) / 2.0, 0, 1)
        tone[s] = rng.choice([1.0, 0.96, 0.92, 0.87, 0.70], p=[0.34, 0.26, 0.2, 0.13, 0.07])
        rough[s] = rng.uniform(0.58, 0.86)
        # Perçinler: kenardan 12 teksel içeride, 32 teksel aralıkla
        for cx in range(16, w - 8, 32):
            for cy in (12, h - 13):
                r2 = (lx - cx) ** 2 + (ly - cy) ** 2
                height[s] += 0.0016 * np.clip(1 - r2 / 9.0, 0, 1)
        # İç kapak: büyük levhaların bir bölümünde gömme çerçeve
        if min(w, h) > 150 and rng.random() < 0.55:
            iw, ih = w * rng.uniform(0.35, 0.55), h * rng.uniform(0.3, 0.5)
            e = np.maximum(np.abs(lx - w / 2) - iw / 2, np.abs(ly - h / 2) - ih / 2)
            ring = np.clip(1 - np.abs(e) / 2.5, 0, 1)
            height[s] -= 0.0035 * ring
            seam[s] = np.maximum(seam[s], ring * 0.8)
            tone[s] = np.where(e < 0, tone[s] * rng.choice([0.88, 1.05, 0.62]), tone[s])
    grime = np.clip(blur(seam, 14) * 1.6, 0, 1) * (0.35 + 0.65 * fbm(n, 8, 5, rng))
    streak = np.repeat(noise(n, 128, rng)[:1], n, 0) * fbm(n, 4, 4, rng)
    wear = fbm(n, 16, 5, rng)
    value = tone * (1 - 0.35 * grime) * (0.94 + 0.10 * wear) * (1 - 0.10 * streak) * (1 - 0.72 * seam)
    base = np.dstack([value, value * (1 - 0.012 * grime), value * (1 - 0.05 * grime)])
    ao = 1 - 0.65 * np.clip(seam + 0.35 * blur(seam, 5), 0, 1)
    save("panel", np.clip(base, 0, 1), ao, np.clip(rough + 0.22 * grime + 0.16 * (wear - 0.5), 0.3, 1), np.ones((n, n)), height, texel)


def folyo():
    n, rng = 512, np.random.default_rng(11)
    texel = 0.8 / n   # bir tekrar 0,8 m
    count = 90
    pts, slope = rng.random((count, 2)) * n, rng.normal(0, 0.13, (count, 2))
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32)
    best, second = np.full((n, n), 1e9, np.float32), np.full((n, n), 1e9, np.float32)
    height = np.zeros((n, n))
    warp_x, warp_y = 26 * (fbm(n, 6, 3, rng) - 0.5), 26 * (fbm(n, 6, 3, rng) - 0.5)
    for (px, py), (sx, sy) in zip(pts, slope):
        dx = (xx + warp_x - px + n / 2) % n - n / 2
        dy = (yy + warp_y - py + n / 2) % n - n / 2
        d = np.hypot(dx, dy)
        near = d < best
        second = np.where(near, best, np.minimum(second, d))
        height = np.where(near, (dx * sx + dy * sy) * texel, height)
        best = np.where(near, d, best)
    crease = np.clip(1 - (second - best) / 5.0, 0, 1)
    height = blur(height, 2) + 0.0010 * fbm(n, 24, 3, rng)
    value = 0.92 + 0.08 * fbm(n, 8, 4, rng) - 0.18 * crease
    # Dikiş şeridi (tekrar başına bir yatay bant)
    tape = np.clip(1 - np.abs(yy - n * 0.5) / 9.0, 0, 1) > 0
    value = np.where(tape, 0.80, value)
    base = np.dstack([value, value, value])
    save("folyo", np.clip(base, 0, 1), 1 - 0.45 * crease, np.clip(0.75 + 0.25 * crease, 0, 1), np.ones((n, n)), height, texel)


def hucre():
    n, rng = 1024, np.random.default_rng(3)
    texel = 0.6 / n   # bir tekrar 0,6 m: 4 × 8 hücre
    cw, ch = n // 4, n // 8
    yy, xx = np.mgrid[0:n, 0:n]
    lx, ly = xx % cw, yy % ch
    d = np.minimum(np.minimum(lx, cw - 1 - lx), np.minimum(ly, ch - 1 - ly))
    corner = np.minimum(lx, cw - 1 - lx) + np.minimum(ly, ch - 1 - ly)
    cell = (d >= 4) & (corner >= 24)   # köşesi kesik hücre
    bus = cell & ((np.abs(lx - cw // 3) < 2) | (np.abs(lx - 2 * cw // 3) < 2))
    finger = cell & (ly % 8 == 0)
    shade = rng.uniform(0.80, 1.12, (8, 4))[yy // ch, xx // cw]
    blue = np.dstack([0.13 * shade, 0.19 * shade, 0.44 * shade])
    base = np.where(cell[..., None], blue, np.array([0.60, 0.58, 0.54]))
    base = np.where(finger[..., None], base * 1.25, base)
    base = np.where(bus[..., None], np.array([0.78, 0.79, 0.80]), base)
    metal = np.where(bus, 1.0, 0.0)
    rough = np.where(cell, 0.40, 1.0)
    save("hucre", np.clip(base, 0, 1), np.where(cell, 1.0, 0.8), rough, metal, np.where(cell, 0.0006, 0.0), texel)


def metal():
    n, rng = 512, np.random.default_rng(5)
    texel = 0.5 / n
    line = blur(np.repeat(rng.random((n, 1)), n, 1), 1)
    smudge = fbm(n, 5, 5, rng)
    value = 0.80 + 0.16 * smudge + 0.06 * (line - 0.5)
    save("metal", np.clip(np.dstack([value, value, value]), 0, 1), np.ones((n, n)), np.clip(0.70 + 0.35 * smudge + 0.10 * line, 0, 1),
         np.ones((n, n)), 0.00012 * line, texel)


def deri():
    """Deri: ince gözenekli damar dokusu (iki ölçekli gürültünün sırtları); renk çarpanı malzemeden gelir. AO düşük: kapalı kabinde
    gök ışığının küçük bir payı ulaşır (kabin dokularının hepsinde)."""
    n, rng = 512, np.random.default_rng(11)
    texel = 0.30 / n
    grain = np.minimum(np.abs(noise(n, 64, rng) - 0.5), np.abs(noise(n, 48, rng) - 0.5)) * 4
    grain = blur(np.clip(grain, 0, 1), 1)
    wear = fbm(n, 4, 4, rng)
    v = 0.80 + 0.12 * grain + 0.10 * (wear - 0.5)
    save("deri", np.clip(np.dstack([v, v, v]), 0, 1), np.full((n, n), 0.22), np.clip(0.52 - 0.12 * grain + 0.16 * (wear - 0.5), 0, 1),
         np.zeros((n, n)), 0.00035 * grain, texel)


def hali():
    """Halı: kısa havlı, benekli."""
    n, rng = 512, np.random.default_rng(12)
    texel = 0.40 / n
    pile = blur(rng.random((n, n)), 1)
    pile = np.clip((pile - pile.min()) / (pile.max() - pile.min()), 0, 1)
    v = 0.55 + 0.45 * pile + 0.10 * (fbm(n, 6, 3, rng) - 0.5)
    save("hali", np.clip(np.dstack([v, v, v]), 0, 1), np.full((n, n), 0.18), np.full((n, n), 0.96), np.zeros((n, n)), 0.0011 * pile, texel)


def karbon():
    """Karbon elyaf: 2 × 2 dimi örgü (iplik 2 mm); her iplik bombeli, sıra her satırda bir kayar."""
    n = 512
    tow = 16
    y, x = np.mgrid[0:n, 0:n]
    warp = ((x // tow + y // tow) % 4) < 2
    u, w = (x % tow + 0.5) / tow, (y % tow + 0.5) / tow
    dome = np.where(warp, np.sin(np.pi * u), np.sin(np.pi * w))
    v = 0.62 + 0.28 * dome * np.where(warp, 1.0, 0.75)
    save("karbon", np.clip(np.dstack([v, v, v * 1.03]), 0, 1), np.full((n, n), 0.24), np.where(warp, 0.34, 0.42), np.zeros((n, n)), 0.00010 * dome, 0.064 / n)


def ic_panel():
    """Kabin plastiği: yumuşak dokunuşlu, ince pütürlü."""
    n, rng = 512, np.random.default_rng(13)
    fine = blur(rng.random((n, n)), 1)
    smudge = fbm(n, 5, 4, rng)
    v = 0.90 + 0.08 * (smudge - 0.5) + 0.05 * (fine - 0.5)
    save("ic_panel", np.clip(np.dstack([v, v, v]), 0, 1), np.full((n, n), 0.24), np.clip(0.58 + 0.2 * (smudge - 0.5), 0, 1), np.zeros((n, n)), 0.00025 * fine, 0.5 / n)


def cam():
    """Kabin camının iç yüzü: yalnız örtme taşır. Camın içinden bakan yansıma kabini görmelidir, dışarıdaki gökyüzünü değil."""
    n = 16
    one = np.ones((n, n))
    save("cam", np.dstack([one, one, one]), 0.04 * one, one, 0 * one, 0 * one, 1.0)


def write_all():
    panel()
    folyo()
    hucre()
    metal()
    deri()
    hali()
    karbon()
    ic_panel()
    cam()


if __name__ == "__main__":
    write_all()
