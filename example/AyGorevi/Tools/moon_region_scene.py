"""Ay sahnelerine bölgesel yükseklik haritasını ekler ve üssü yeni zemine oturtur.

  - "relief" satırının altına "reliefpatch" yazar (Tools/prepare_moon_region.py çıktısı).
  - Çapı haritanın iki pikselinden (237 m) büyük elle konmuş kraterleri çıkarır: o boydaki kraterler artık ölçülmüş veridedir.
  - Yüzeydeki her nesnenin zemine göre yüksekliğini ve tesviye bölgesinin zemine göre farkını korur (yalnız düşey taşır).
  - Üssün ortasındaki zemini sahnenin sıfır yüksekliğinde tutar.
Yeniden çalıştırılabilir: eski zemin sahnenin o anki satırlarından hesaplanır. Yükseklik, motorun CraterTerrain::Height hesabının
aynısıdır; "moonbase" testi sonucu motorla denetler.
"""
import math
import os

import numpy as np
from PIL import Image

Image.MAX_IMAGE_PIXELS = None
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
SCENES = ["Scenes/Test/OrionBulusma.nscene", "Scenes/Test/KenetlenmeTesti.nscene"]
PATCH = "  reliefpatch Assets/Moon/ay_yukseklik_us_256ppd.png -50.75 -69.5 -38.25 -64.5 0.4"
RESOLVED_RADIUS = 118.45   # m: çap = iki piksel
_maps = {}


def load(path):
    if path not in _maps:
        _maps[path] = np.asarray(Image.open(os.path.join(ROOT, path))).astype(np.float64)
    return _maps[path]


def catmull(t):
    return 0.5 * np.array([-t**3 + 2 * t * t - t, 3 * t**3 - 5 * t * t + 2, -3 * t**3 + 4 * t * t + t, t**3 - t * t])


def sample(grid, x, y):
    i, j = math.floor(x), math.floor(y)
    return float(catmull(y - j) @ grid[j - 1:j + 3, i - 1:i + 3] @ catmull(x - i))   # üs, haritaların kenarından uzaktadır


def profile(x):
    """CraterTerrain::Profile"""
    hr, h0, k = 0.072, 0.072 - 0.392, 0.04
    if x >= 3.0:
        return 0.0
    inner = h0 + (hr - h0) * x * x
    if x < 0.5:
        return inner
    outer = hr * 27 / 24 * (1 / x**3 - 1 / 27 + (x - 3) / 27)
    w = max(k - abs(inner - outer), 0.0) / k
    return min(inner, outer) - k * w**3 / 6


class Terrain:
    def __init__(self, lines):
        self.craters, self.pads, self.patch = [], [], None
        for l in lines:
            f = l.split()
            if f[0] == "collider":
                self.radius = float(f[2])
            elif f[0] == "crater":
                self.craters.append(([float(v) for v in f[1:4]], float(f[4])))
            elif f[0] == "pad":
                self.pads.append(([float(v) for v in f[1:4]], float(f[4]), float(f[5]), float(f[6])))
            elif f[0] == "relief":
                self.map, self.base, self.scale = load(f[1]), float(f[2]), float(f[3])
                self.frame = np.array([float(v) for v in f[4:13]]).reshape(3, 3)
            elif f[0] == "reliefpatch":
                self.patch = (load(f[1]), [float(v) for v in f[2:7]])

    def height(self, u, pads=True):
        u = np.asarray(u) / np.linalg.norm(u)
        b = self.frame @ u
        lat, lon = math.degrees(math.asin(b[2])), math.degrees(math.atan2(b[1], b[0]))
        rows, cols = self.map.shape
        r = sample(self.map, (lon + 180) * cols / 360 - 0.5, (90 - lat) * rows / 180 - 0.5)
        if self.patch:
            grid, (west, south, east, north, blend) = self.patch
            if not (west + 3 * blend < lon < east - 3 * blend and south + blend < lat < north - blend):
                raise SystemExit("Nesne bölgenin iç kısmında değil")
            r = sample(grid, (lon - west) * grid.shape[1] / (east - west) - 0.5, (north - lat) * grid.shape[0] / (north - south) - 0.5)
        h = self.base + self.scale * r - self.radius
        for c, rc in self.craters:
            c = np.asarray(c) / np.linalg.norm(c)
            angle = math.atan2(np.linalg.norm(np.cross(u, c)), float(u @ c))
            h += rc * profile(self.radius * angle / rc)
        for c, flat, blend, level in self.pads if pads else []:
            c = np.asarray(c) / np.linalg.norm(c)
            t = max(self.radius * math.atan2(np.linalg.norm(np.cross(u, c)), float(u @ c)) - flat, 0.0) / blend
            if t < 1.0:
                h += (1 - t * t * (3 - 2 * t)) * (level - h)
        return h


def process(path):
    with open(os.path.join(ROOT, path), encoding="utf-8", newline="") as f:
        text = f.read()
    eol = "\r\n" if "\r\n" in text else "\n"
    lines = text.replace("\r\n", "\n").split("\n")
    start = lines.index('entity "Ay" 1')
    end = lines.index("end", start)
    body = lines[start + 1:end]
    center = np.array([float(v) for v in next(l for l in body if l.startswith("  transform ")).split()[1:4]])
    new_body = []
    for l in body:
        if l.startswith("  reliefpatch ") or (l.startswith("  crater ") and float(l.split()[4]) >= RESOLVED_RADIUS):
            continue
        new_body.append(l)
        if l.startswith("  relief "):
            new_body.append(PATCH)
    old, new = Terrain(body), Terrain(new_body)
    for i, l in enumerate(new_body):
        if l.startswith("  pad "):
            f = l.split()
            u = [float(v) for v in f[1:4]]
            f[6] = "%.17g" % (float(f[6]) + new.height(u, False) - old.height(u, False))
            new_body[i] = "  " + " ".join(f)
    new = Terrain(new_body)   # yeni pist yüksekliğiyle
    # Üssün ortasındaki zemin sahnenin sıfır yüksekliğinde kalır (kameralar ona göre durur): Ay'ın merkezi, gök cisimleri ve araçlar
    # birlikte iner; birbirlerine göre konumları, dolayısıyla yörüngeler değişmez.
    drop = new.height([0, 1, 0], False) - old.height([0, 1, 0], False)
    lower = lambda l, k: "  " + " ".join(["%.17g" % (float(v) - drop) if i == k else v for i, v in enumerate(l.split())])
    new_body = [lower(l, 2) if l.startswith("  transform ") else lower(l, 6) if l.startswith("  rigidbody ") else l for l in new_body]
    out, moved, shift, name, far = [], 0, [], "", False
    for i, l in enumerate(lines):
        if start < i < end:
            if i == start + 1:
                out += new_body
            continue
        if l.startswith("entity "):
            name, far = l.split('"')[1], False
        if l.startswith("  transform ") and name != "Ay yüzeyi" and "/" not in name:
            f = l.split()
            p = np.array([float(v) for v in f[1:4]])
            u = (p - center) / np.linalg.norm(p - center)
            if np.linalg.norm(p) < 1000.0:
                d = new.height(u) - old.height(u)
                f[1:4] = ["%.17g" % v for v in p + d * u - [0, drop, 0]]
                l = "  " + " ".join(f)
                moved += 1
                shift.append(d - drop)
            else:
                far = True
                l = lower(l, 2)
        elif far and l.startswith("  rigidbody "):
            l = lower(l, 6)
        out.append(l)
    with open(os.path.join(ROOT, path), "w", encoding="utf-8", newline="") as f:
        f.write(eol.join(out))
    count = lambda b: sum(l.startswith("  crater ") for l in b)
    print("%s: %d nesne taşındı; cisimler %.3f m indi, üs düşeyde (%.2f … %.2f m), krater %d → %d" % (path, moved, drop, min(shift), max(shift), count(body), count(new_body)))


if __name__ == "__main__":
    for s in SCENES:
        process(s)
