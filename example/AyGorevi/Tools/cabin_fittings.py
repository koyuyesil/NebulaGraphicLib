"""Muhafız'ın kabinini ve silah yuvalarını sahnelere işler (Scenes/IssSavunma/*.nscene): göz, koltuklar, yürünebilir alanlar, silah
ağızları, isabet kutuları, RCS kümeleri, RGB kabin ışıkları ve pilotun giysisi (astronaut_suit.py parçaları). Ölçüler modelle aynıdır (muhafiz_model.py).

Yalnız Muhafız'ın adı geçen satırlarını ile "Muhafız kabin ışığı N" ve "Muhafız pilotu <parça>" varlıklarını değiştirir; yinelenerek çalıştırılabilir. Sahnelerde
düzenleyiciyle bu satırlara yapılan değişiklik üzerine yazılır (başka satırlara dokunmaz).
Kullanım: python -I Tools/cabin_fittings.py
"""
import glob
import math
import os

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
SHIP = "Muhafız"
LIGHT = SHIP + " kabin ışığı "
CREW = SHIP + " pilotu "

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
         "cabinarea -0.72 2.05 0.72 2.38",     # kaptan koltuğunun arkası
         "cabinconsole 1 30",                  # kanepeden büyük ekrandaki oyun oynanır; oynarken görüş açısı (°)
         "cabinroom -1.05 -0.7 -0.6 1.15 1.15 3.6 1.68"]   # arkadan bakan kameranın kutusu ve eğik köşeleri
RCS = ((2.0, 1.62), (-2.2, 1.10))

# Kabin ışıkları: yer (sağ, yukarı, ileri), LED şeridin ölçüsü (aynı eksenler; None: yalnız ışık kaynağı), yatış (°, ileri eksen çevresinde), ışık şiddeti, menzil, faz.
STRIPS = [
    ((0.0, 0.95, 0.10), None, 0, 1.8, 3.4, 0.00),        # tavan arkası
    ((-0.35, -0.55, 0.35), None, 0, 0.5, 2.2, 0.30),     # kanepe önü
    ((0.80, 0.98, 0.22), None, 0, 0.9, 2.6, 0.55),       # büyük ekranın üst önü (ekranda parlama yapmaz)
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
# Pilotun kaptan koltuğundaki duruşu (karakter ekseni: sağ, yukarı, arka; köken gözün altında zeminde): yer, dönüş (satır düzeni).
# Yalnız düzenleyicideki ilk görünüm içindir; oyunda her karede Vehicle/CabinCrew yazar. Değerler Humanoid::Solve çıktısıdır.
POSE = {
    "hips": ((0.0, 0.5905, 0.0937), (1.0, 0.0, 0.0, 0.0, 0.9962, 0.0872, 0.0, -0.0872, 0.9962)),
    "chest": ((0.0, 0.6905, 0.0937), (1.0, 0.0, 0.0, 0.0, 0.9903, 0.1392, 0.0, -0.1392, 0.9903)),
    "head": ((0.0, 1.1064, 0.0352), (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)),
    "upperarm_l": ((-0.215, 1.0272, 0.0463), (0.8452, 0.5083, -0.1651, -0.4923, 0.8607, 0.1298, 0.2081, -0.0284, 0.9777)),
    "upperarm_r": ((0.215, 1.0272, 0.0463), (0.8452, -0.5083, 0.1651, 0.4923, 0.8607, 0.1298, -0.2081, -0.0284, 0.9777)),
    "forearm_l": ((-0.3573, 0.7862, 0.0543), (0.8452, -0.182, -0.5025, -0.4923, 0.1009, -0.8646, 0.2081, 0.9781, -0.0043)),
    "forearm_r": ((0.3573, 0.7862, 0.0543), (0.8452, 0.182, 0.5025, 0.4923, 0.1009, -0.8646, -0.2081, 0.9781, -0.0043)),
    "hand_l": ((-0.31, 0.76, -0.2), (0.8452, -0.182, -0.5025, -0.4923, 0.1009, -0.8646, 0.2081, 0.9781, -0.0043)),
    "hand_r": ((0.31, 0.76, -0.2), (0.8452, 0.182, 0.5025, 0.4923, 0.1009, -0.8646, -0.2081, 0.9781, -0.0043)),
    "thigh_l": ((-0.095, 0.5905, 0.0937), (0.9858, 0.1619, 0.0447, 0.0098, 0.21, -0.9776, -0.1676, 0.9642, 0.2055)),
    "thigh_r": ((0.095, 0.5905, 0.0937), (0.9858, -0.1619, -0.0447, -0.0098, 0.21, -0.9776, 0.1676, 0.9642, 0.2055)),
    "shin_l": ((-0.1662, 0.4981, -0.3306), (0.9992, -0.0396, 0.0035, 0.0397, 0.9954, -0.0871, 0.0, 0.0872, 0.9962)),
    "shin_r": ((0.1662, 0.4981, -0.3306), (0.9992, 0.0396, -0.0035, -0.0397, 0.9954, -0.0871, 0.0, 0.0872, 0.9962)),
    "foot_l": ((-0.15, 0.09, -0.3663), (0.9925, 0.0, 0.1219, 0.0, 1.0, 0.0, -0.1219, 0.0, 0.9925)),
    "foot_r": ((0.15, 0.09, -0.3663), (0.9925, 0.0, -0.1219, 0.0, 1.0, 0.0, 0.1219, 0.0, 0.9925)),
    "handheld": ((0.0, 0.7514, -0.2831), (1.0, 0.0, 0.0, 0.0, 0.8192, -0.5736, 0.0, 0.5736, 0.8192)),
}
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


def euler(m):
    """Motorun dönüş sırası (Scene.cpp RotationMatrix) için açılar (°)."""
    return (math.degrees(math.atan2(m[2][1], m[2][2])), math.degrees(math.asin(max(-1, min(1, -m[2][0])))), math.degrees(math.atan2(m[1][0], m[0][0])))


def matrix(deg):
    (ca, sa), (cb, sb), (cg, sg) = ((math.cos(math.radians(d)), math.sin(math.radians(d))) for d in deg)
    return ((cg * cb, cg * sb * sa - sg * ca, cg * sb * ca + sg * sa), (sg * cb, sg * sb * sa + cg * ca, sg * sb * ca - cg * sa), (-sb, cb * sa, cb * ca))


def crew_entity(part, ident, ship):
    """ship: Muhafız'ın transform satırının sayıları."""
    x, r = POSE[part]
    body = ((-1, 0, 0), (0, 0, -1), (0, -1, 0))      # karakter (sağ, yukarı, arka) → gövde
    mul = lambda a, b: tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)) for i in range(3))
    eye = CABIN[1].split('"')[2].split()
    local = (x[0] + float(eye[0]), x[1] + float(CABIN[0].split()[1]), x[2] + 0.10 - float(eye[2]))
    world = mul(matrix(ship[3:6]), body)
    pos = [ship[i] + sum(world[i][k] * local[k] for k in range(3)) for i in range(3)]
    rot = euler(mul(world, (r[0:3], r[3:6], r[6:9])))
    visible = 0 if part == "handheld" else 1
    return ['entity "%s%s" %d' % (CREW, part, ident), "  active 1", "  transform " + " ".join(repr(p) for p in pos) + " " + row(*rot, 1, 1, 1),
            '  mesh "model:Assets/Models/Araclar/Astronot/%s.glb" %d' % (part, visible), "  material 0.8 0.8 0.8 1 0 0.5 0 0 0 0 1 1 1 0 0", "  shadows 1 1",
            '  crewpart "%s" %s' % (SHIP, part), "end"]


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
        if key in ("cabin", "cabinseat", "cabinarea", "cabinconsole", "cabinroom"):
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
        if name.startswith((LIGHT, CREW)):
            continue
        top = max(top, ident)
        if name == SHIP:
            block = rewrite_ship(block)
            ship = [float(v) for v in next(q for q in block if q.startswith("  transform ")).split()[1:]]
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
    for k, part in enumerate(POSE):
        out += crew_entity(part, top + 1 + len(STRIPS) + k, ship)
    with open(path + ".yeni", "w", encoding="utf-8", newline="") as f:
        f.write(nl.join(out) + nl)
    os.replace(path + ".yeni", path)
    print("işlendi:", os.path.relpath(path, ROOT))


if __name__ == "__main__":
    for scene in sorted(glob.glob(os.path.join(ROOT, "Scenes", "IssSavunma", "*.nscene"))):
        process(scene)
