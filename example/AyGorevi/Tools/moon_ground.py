"""Ay yüzeyi sahnelerine zemin ayrıntısı ("surfacedetail") ve kaya alanı ("rockfield") satırlarını işler.

Yeniden çalıştırılabilir: önceki satırları silip yenilerini yazar, sahnenin kalanına dokunmaz. Kayasız bölgeler, yerdeki yapıların
(pist, yaşam modülü, panel, anten, gezgin, kargo, işaret direği) konumundan hesaplanır.
"""
import math
import os

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
SCENES = ["Scenes/Test/OrionBulusma.nscene", "Scenes/Test/KenetlenmeTesti.nscene"]
DETAIL = '  surfacedetail "builtin:regolith" 3 1'
ROCK_DETAIL = '  surfacedetail "builtin:regolith" 0.6 1'
# tohum, kaplanan alan oranı k, en küçük ve en büyük çap (m). 0,5 m'den büyük kayalar çarpıştırıcılı "Kaya" varlıklarıdır.
FIELD = "  rockfield 17 0.02 0.05 0.5"
MESHES = ["model:Assets/Models/AyGorevi/tas_%d.glb" % (i + 1) for i in range(6)]
CLEAR = {"İniş pisti": 14.0, "Yaşam modülü": 8.0, "Güneş paneli": 3.0, "Haberleşme anteni": 3.0, "Gezgin": 2.5, "Kargo": 1.4, "İşaret direği": 0.6}
# Gölge haritası: 4096² ve 40 m → teksel 2 cm (kaya gölgeleri seçilsin).
SHADOWS = "  shadows 1 4096 40"
KEYS = ("  surfacedetail ", "  rockfield ", "  rockmesh ", "  rockclear ")


def process(path):
    with open(path, encoding="utf-8", newline="") as f:
        text = f.read()
    eol = "\r\n" if "\r\n" in text else "\n"
    lines = [l for l in text.replace("\r\n", "\n").split("\n") if not l.startswith(KEYS)]
    names, positions, name = [], {}, None
    for l in lines:
        if l.startswith("entity "):
            name = l.split('"')[1]
        elif l.startswith("  transform ") and name:
            p = tuple(float(v) for v in l.split()[1:4])
            positions.setdefault(name, p)
            if name in CLEAR:
                names.append((name, p))
    center = positions["Ay"]
    field = [FIELD] + ['  rockmesh "%s"' % m for m in MESHES]
    for n, p in names:
        d = [p[k] - center[k] for k in range(3)]
        r = math.sqrt(sum(v * v for v in d))
        field.append("  rockclear %.17g %.17g %.17g %g" % (d[0] / r, d[1] / r, d[2] / r, CLEAR[n]))
    out, name = [], None
    for l in lines:
        if l.startswith("entity "):
            name = l.split('"')[1]
        out.append(SHADOWS if name is None and l.startswith("  shadows ") else l)
        if l.startswith("  maps ") and name == "Ay yüzeyi":
            out += [DETAIL] + field
        elif l.startswith("  maps ") and name == "Kaya":
            out.append(ROCK_DETAIL)
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(eol.join(out))
    print("%s: %d kayasız bölge" % (path, len(names)))


if __name__ == "__main__":
    for s in SCENES:
        process(os.path.join(ROOT, s))
