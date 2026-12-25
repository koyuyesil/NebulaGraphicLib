"""Muhafız'ın kabinini ve silah yuvalarını sahnelere işler (Scenes/IssSavunma/*.nscene): göz, koltuklar, yürünebilir alanlar, silah
ağızları, isabet kutuları, RCS kümeleri ve RGB kabin ışıkları. Ölçüler modelle aynıdır (muhafiz_model.py).

Yalnız Muhafız'ın adı geçen satırlarını ve "Muhafız kabin ışığı N" varlıklarını değiştirir; yinelenerek çalıştırılabilir. Sahnelerde
düzenleyiciyle bu satırlara yapılan değişiklik üzerine yazılır (başka satırlara dokunmaz).
Kullanım: python -I Tools/cabin_fittings.py
"""
import glob
import math
import os

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
SHIP = "Muhafız"
LIGHT = SHIP + " kabin ışığı "

# Silah türü → ağız (gövde ekseni, m)
WEAPON_MOUNTS = {"kinetic": (1.95, 4.95, 0.55), "laser": (0, 4.75, 1.40), "interceptor": (1.95, 1.95, -0.55), "net": (-0.75, 2.95, 1.72),
                 "plasma": (-1.95, 4.78, 0.55), "railgun": (0, 4.75, -1.80), "swarm": (-1.95, 1.95, -0.55), "emp": (0, -2.2, 0), "nova": (0, 3.65, 1.85)}
HITBOXES = ((0, 1.25, 0, 1.6, 3.75, 1.6), (0, -2.35, 0, 1.6, 0.85, 1.1), (3.05, 0.1, 0, 1.5, 0.8, 0.05), (-3.05, 0.1, 0, 1.5, 0.8, 0.05),
            (1.95, 2.4, 0, 0.35, 2.4, 0.95), (-1.95, 2.4, 0, 0.35, 2.4, 0.95))
EYE, FOV = (0, 3.20, -0.25), 64
CABIN = ["cabin -1 1.62 0",
         # ad, göz (sağ, yukarı, ileri), bakış (° sola), kalkınca basılan yer (sağ, ileri)
         'cabinseat "Kaptan koltuğu" 0 0.25 3.2 0 0 2.36',
         'cabinseat "Deri kanepe" -0.74 0.17 0.3 -90 -0.2 0.3',
         'cabinseat "Puf" 0.6 0.08 1.78 60 0.05 1.7',
         "cabinarea -0.42 -0.5 0.55 1.4",      # kanepe ile dolap arası
         "cabinarea -0.72 1.3 0.12 2.38",      # pufun yanı
         "cabinarea -0.72 2.05 0.72 2.38"]     # kaptan koltuğunun arkası
RCS = ((2.0, 1.62), (-2.2, 1.10))

# Kabin ışıkları: yer (sağ, yukarı, ileri), LED şeridin ölçüsü (aynı eksenler; None: yalnız ışık kaynağı), yatış (°, ileri eksen çevresinde), ışık şiddeti, menzil, faz.
STRIPS = [
    ((0.0, 0.95, 0.10), None, 0, 1.8, 3.4, 0.00),        # tavan arkası
    ((-0.35, -0.55, 0.35), None, 0, 0.5, 2.2, 0.30),     # kanepe önü
    ((0.95, 0.05, 0.22), None, 0, 0.9, 2.6, 0.55),       # büyük ekranın önü
    ((0.0, 1.00, 2.00), None, 0, 1.5, 3.2, 0.75),        # orta kuşak
    ((0.0, -0.50, 3.75), None, 0, 0.7, 2.4, 0.15),       # gösterge paneli altı
    # LED şeritler (aydınlatması yukarıdaki kaynaklarda)
    ((0.0, 1.325, 0.10), (0.05, 0.012, 0.9), 0, 0, 0, 0.00),            # tavan arkası
    ((-0.60, -0.965, 0.375), (0.012, 0.012, 1.85), 0, 0, 0, 0.30),      # kanepe altı
    ((1.345, -0.29, 0.22), (0.014, 0.014, 1.16), 0, 0, 0, 0.55),        # ekran altı
    ((1.345, 0.49, 0.22), (0.014, 0.014, 1.16), 0, 0, 0, 0.60),         # ekran üstü
    ((-0.955, -0.985, 2.35), (0.014, 0.014, 2.0), 0, 0, 0, 0.40),       # zemin kenarı
    ((0.955, -0.985, 2.55), (0.014, 0.014, 1.6), 0, 0, 0, 0.90),
    ((-0.575, 1.355, 1.75), (0.014, 0.014, 3.2), 0, 0, 0, 0.10),        # tavan kenarı
    ((0.575, 1.355, 1.75), (0.014, 0.014, 3.2), 0, 0, 0, 0.60),
    ((-0.36, -0.08, -0.690), (0.014, 1.75, 0.014), 0, 0, 0, 0.20),      # kapı çevresi
    ((0.46, -0.08, -0.690), (0.014, 1.75, 0.014), 0, 0, 0, 0.70),
    ((0.66, -0.965, 0.22), (0.012, 0.012, 1.45), 0, 0, 0, 0.80),        # dolap altı
]
PERIOD = 9.0                     # s: renk turu
CUBE = 2 / math.sqrt(3)          # hazır "Cube" ağının kenarı


def num(v):
    return repr(round(float(v), 6)).rstrip("0").rstrip(".") if float(v) else "0"


def row(*values):
    return " ".join(num(v) for v in values)


def light_entity(index, ident):
    (x, h, f), size, roll, intensity, reach, phase = STRIPS[index]
    sx, sh, sf = size or (CUBE, CUBE, CUBE)
    pos = (-x, f, -h)
    scale = [v / CUBE for v in (sx, sf, sh)]
    mesh = [] if STRIPS[index][1] is None else ['  mesh "Cube" 1', "  material 0.02 0.02 0.02 1 0 0.5 1 1 1 1.1 1 1 1 0 0", "  shadows 0 0"]
    out = ['entity "%s%d" %d' % (LIGHT, index + 1, ident), "  active 1", "  transform " + row(*pos, 0, 0, 0, *scale), *mesh,
           "  light 1 1 1 %s %s 1" % (num(intensity), num(reach or 1)), "  lightcycle %s %s" % (num(PERIOD), num(phase)),
           '  appendage "%s" %s 0 %s 0 0 0 1 0 0 -1 0' % (SHIP, row(*pos), num(roll)), "end"]
    return out


def rewrite_ship(lines):
    out, hit, cabin = [], False, False
    for line in lines:
        w = line.split()
        key = w[0] if w else ""
        if key == "hitbox":
            if not hit:
                out += ["  hitbox " + row(*b) for b in HITBOXES]
                hit = True
            continue
        if key in ("cabin", "cabinseat", "cabinarea"):
            continue
        if key == "weapon":
            q = line.index('"', line.index('"') + 1) + 1
            rest = line[q:].split()
            line = line[:q] + " " + row(*WEAPON_MOUNTS[w[1]]) + " " + " ".join(rest[3:])
        if key == "cockpit":
            out.append("  cockpit " + row(*EYE, 0, 1, 0, 0, 0, -1, FOV))
            out += ["  " + c for c in CABIN]
            cabin = True
            continue
        out.append(line)
    if not (hit and cabin):
        raise SystemExit("Muhafız varlığında hitbox ya da cockpit satırı yok")
    return out


def rcs_mounts():
    for y, r in RCS:
        for k in range(4):
            a = math.radians(45 + 90 * k)
            ux, uz = math.cos(a), math.sin(a)
            for d in ((0, 1, 0), (0, -1, 0), (-uz, 0, ux), (uz, 0, -ux), (ux, 0, uz)):
                yield tuple(c + 0.21 * e for c, e in zip((r * ux, y, r * uz), d))


def process(path):
    with open(path, encoding="utf-8", newline="") as f:
        text = f.read()
    nl = "\r\n" if "\r\n" in text else "\n"
    lines = text.replace("\r\n", "\n").split("\n")
    out, i, top, mounts = [], 0, 0, list(rcs_mounts())
    seen = 0
    while i < len(lines):
        if not lines[i].startswith("entity "):
            out.append(lines[i])
            i += 1
            continue
        j = lines.index("end", i)
        block = lines[i:j + 1]
        i = j + 1
        name, ident = block[0][len('entity "'):block[0].rindex('"')], int(block[0].split()[-1])
        if name.startswith(LIGHT):
            continue
        top = max(top, ident)
        if name == SHIP:
            block = rewrite_ship(block)
        elif name.startswith(SHIP + " RCS "):
            k = int(name.split()[-1]) - 1
            seen += 1
            for n, line in enumerate(block):
                if line.startswith("  thruster "):
                    w = line.split()
                    w[2:5] = row(*mounts[k]).split()
                    block[n] = "  " + " ".join(w)
        out += block
    if seen != len(mounts):
        raise SystemExit("%s: %d RCS varlığı var, %d bekleniyordu" % (path, seen, len(mounts)))
    while out and out[-1] == "":
        out.pop()
    for k in range(len(STRIPS)):
        out += light_entity(k, top + 1 + k)
    with open(path + ".yeni", "w", encoding="utf-8", newline="") as f:
        f.write(nl.join(out) + nl)
    os.replace(path + ".yeni", path)
    print("işlendi:", os.path.relpath(path, ROOT))


if __name__ == "__main__":
    for scene in sorted(glob.glob(os.path.join(ROOT, "Scenes", "IssSavunma", "*.nscene"))):
        process(scene)
