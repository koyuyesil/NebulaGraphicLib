"""Harita başarım testi: her haritayı (Scenes/**/*.nscene) gizli pencerede açar, kareyi neyin harcadığını ölçer, başvuruyla karşılaştırır.

  python extras/tools/harita_basarim.py                    yalnız başvurudan beri değişen (ya da yeni) haritalar
  python extras/tools/harita_basarim.py hepsi              bütün haritalar (motor ya da shader değişince)
  python extras/tools/harita_basarim.py Kalkis IssSavunma  adıyla seçilenler
  --kaydet       ölçülenleri yeni başvuru yapar (gerileme varken de; bilinçli karar)
  --oyun K       oyun klasörü (varsayılan example/AyGorevi)
  --backend B    d3d11 (varsayılan) ya da opengl
  --hedef MS     GPU kare süresi hedefi (varsayılan 16,7 ms = 60 FPS)

Haritaya, araca ya da gezegene özel ayar yoktur: bakışlar sahne dosyasından çıkar (açılış, ileri an, iki yön ve arazisi olan her gök
cismi). Yeni harita, araç, gezegen ve uydu kendiliğinden kapsama girer. Dökümdeki etiketler tür/ad biçimindedir (arazi/Dünya,
model/ISS.glb, gölge/harita, efekt/…, ekran/Atmosphere Sky …; motor: RenderCore/GpuProfiler.h).

Gerileme: aynı aygıtta GPU süresi hem %10 hem 0,7 ms, ya da üçgen/çizim sayısı %25 artmışsa. Çıkış kodu gerileyen bakış ve açılmayan
harita sayısıdır. Hedefin aşılması gerileme sayılmaz, raporda gösterilir. İlk kez ölçülen harita başvuruya kendiliğinden eklenir.
Ölçüm sürerken GPU'yu kullanan başka program çalıştırmayın; haritalar bu yüzden tek tek ölçülür.
Çıktı: extras/analiz/harita-basarimi/{rapor.md, basvuru.json}.
"""
import argparse
import datetime
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BUILD = Path(os.environ.get("NebulaBuildRoot") or REPO / "NebulaGraphicLib")
OUT = REPO / "extras" / "analiz" / "harita-basarimi"
TIME_RATIO, TIME_MS, COUNT_RATIO = 1.10, 0.7, 1.25
KINDS = {"arazi": "Arazi", "kaya": "Kaya", "model": "Model", "gölge": "Gölge", "efekt": "Efekt", "hesap": "Hesap", "çizim": "Çizim", "ekran": "Ekran"}


def fingerprint(scene, game):
    """Haritanın kendisi ve andığı varlıklar (boyut + baş/son 64 KB): biri değişince harita yeniden ölçülür."""
    text = scene.read_text(encoding="utf-8")
    h = hashlib.sha256(text.encode("utf-8"))
    refs = {m for m in re.findall(r'"(?:model:)?(Assets/[^"]+)"', text)} | set(re.findall(r'(?<!["\w:])(Assets/\S+)', text))
    for ref in sorted(refs):
        p = game / ref
        if p.is_file():
            size = p.stat().st_size
            with open(p, "rb") as f:
                h.update(f"{ref}:{size}".encode("utf-8") + f.read(65536))
                f.seek(max(0, size - 65536))
                h.update(f.read())
    return h.hexdigest()[:16]


def views(scene):
    text = scene.read_text(encoding="utf-8")
    shots = [{"name": "açılış", "time": 3, "lead": 1},
             {"name": "T+60 s", "time": 60, "lead": 1},
             {"name": "ufuk", "time": 60, "lead": 0, "camera": {"yaw": 45, "pitch": 5}},
             {"name": "aşağı", "time": 60, "lead": 0, "camera": {"yaw": 225, "pitch": 60}}]
    radius = {}
    for block in re.split(r"^entity ", text, flags=re.M)[1:]:
        name = re.match(r'"([^"]*)"', block)
        ball = re.search(r"^\s*collider Sphere (\S+)", block, flags=re.M)
        if name and ball:
            radius[name.group(1)] = float(ball.group(1))
    for body in dict.fromkeys(re.findall(r'mesh "planet:([^"]+)"', text)):
        if body in radius:
            shots.append({"name": f"yakın {body}", "time": 60, "lead": 0,
                          "camera": {"yaw": 30, "pitch": 20, "distance": radius[body] * 1.5, "fov": 50, "target": body}})
    return shots


def measure(exe, game, scene, backend, work):
    shots = views(scene)
    labels = [s["name"] for s in shots]
    for i, s in enumerate(shots):
        s["name"] = f"b{i}"   # dosya adı
    out = work / scene.stem
    scenario = {"name": scene.stem, "scene": scene.relative_to(game).as_posix(), "output": out.as_posix(), "width": 1280, "height": 720,
                "step": 1 / 60, "settleFrames": 300, "hud": True, "profile": True, "shots": shots}
    file = work / f"{scene.stem}.json"
    file.write_text(json.dumps(scenario, ensure_ascii=False), encoding="utf-8")
    try:
        r = subprocess.run([exe, "--content", game, "--hidden", "--capture", file, "--backend", backend], capture_output=True, timeout=300)
        code, log = r.returncode, r.stderr.decode("utf-8", "replace")
    except subprocess.TimeoutExpired:
        code, log = -1, "300 saniyede bitmedi"
    result, device = {}, None
    for i, label in enumerate(labels):
        f = out / f"b{i}.json"
        if f.is_file():
            shot = json.loads(f.read_text(encoding="utf-8"))
            device = shot["device"]
            result[label] = shot["profile"]
    error = None if len(result) == len(labels) else f"kod {code}, {len(result)}/{len(labels)} bakış: {log.strip()[-300:]}"
    return result, device, error


def totals(p):
    return sum(v["triangles"] for v in p["gpu"].values()), sum(v["draws"] for v in p["gpu"].values())


def compare(new, old):
    """Gerileme cümleleri; en çok büyüyen kalem adıyla."""
    notes = []
    if new["gpuMs"] > old["gpuMs"] * TIME_RATIO and new["gpuMs"] > old["gpuMs"] + TIME_MS:
        grew = sorted(((v["ms"] - old["gpu"].get(k, {}).get("ms", 0.0), k) for k, v in new["gpu"].items()), reverse=True)[:2]
        notes.append(f"GPU {old['gpuMs']:.1f} → {new['gpuMs']:.1f} ms (" + ", ".join(f"{k} +{d:.1f}" for d, k in grew if d > 0.05) + ")")
    if new["settled"] and old["settled"]:   # arazi yüklenirken sayılar kareye göre değişir
        for name, a, b in zip(("üçgen", "çizim"), totals(new), totals(old)):
            if a > b * COUNT_RATIO and a > b + 50:
                notes.append(f"{name} {b:.0f} → {a:.0f}")
    return notes


def slim(p):
    """Başvuruya yazılan özet: 0,05 ms altı kalemler yazılmaz (toplamlar korunur)."""
    gpu = {k: {n: round(x, 3) for n, x in v.items()} for k, v in p["gpu"].items() if v["ms"] >= 0.05 or v["triangles"] >= 1000}
    return {**{k: (round(v, 3) if isinstance(v, float) else v) for k, v in p.items() if k not in ("gpu", "cpu")}, "gpu": gpu,
            "cpu": {k: round(v, 3) for k, v in p["cpu"].items()}}


def report(data, target, notes, errors):
    lines = ["# Harita başarım raporu", "",
             f"Üreten: `extras/tools/harita_basarim.py`. 1280×720, GPU hedefi {target:.1f} ms. Son ölçüm: {datetime.date.today().isoformat()}.", ""]
    for device, scenes in sorted(data.items()):
        lines += [f"## {device}", "", "| Harita | Bakış | GPU ms | CPU ms | Çizim | Bin üçgen | Kesit | Elenen/öğe | En pahalı üç kalem | Durum |",
                  "|---|---|---|---|---|---|---|---|---|---|"]
        for scene, entry in sorted(scenes.items()):
            for view, p in entry["views"].items():
                tri, draws = totals(p)
                top = sorted(p["gpu"].items(), key=lambda x: -x[1]["ms"])[:3]
                state = "**gerileme:** " + "; ".join(notes[(device, scene, view)]) if notes.get((device, scene, view)) else (
                    "hedefin üstünde" if p["gpuMs"] > target else "iyi")
                if not p["settled"]:
                    state += "; arazi yüklemesi sürüyordu"
                cpu = sum(v for k, v in p["cpu"].items())
                lines.append(f"| {scene} | {view} | {p['gpuMs']:.1f} | {cpu:.1f} | {draws:.0f} | {tri / 1000:.0f} | {p['slices']:.0f} | "
                             f"{p['culled']:.0f}/{p['items']:.0f} | " + ", ".join(f"{k} {v['ms']:.1f}" for k, v in top) + f" | {state} |")
        lines.append("")
    if errors:
        lines += ["## Açılmayan haritalar", ""] + [f"- {s}: {e}" for s, e in errors.items()] + [""]
    (OUT / "rapor.md").write_text("\n".join(lines), encoding="utf-8", newline="\n")


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser(description="Harita başarım testi")
    ap.add_argument("haritalar", nargs="*")
    ap.add_argument("--kaydet", action="store_true")
    ap.add_argument("--oyun", default=str(REPO / "example" / "AyGorevi"))
    ap.add_argument("--backend", default="d3d11", choices=["d3d11", "opengl"])
    ap.add_argument("--hedef", type=float, default=1000 / 60)
    a = ap.parse_args()
    exe, game = BUILD / "x64" / "Release" / "NebulaPlayer.exe", Path(a.oyun).resolve()
    if not exe.is_file():
        sys.exit(f"Oynatıcı yok: {exe} (motoru Release derleyin)")
    OUT.mkdir(parents=True, exist_ok=True)
    base_file = OUT / "basvuru.json"
    base = json.loads(base_file.read_text(encoding="utf-8")) if base_file.is_file() else {}
    scenes = {p.relative_to(game / "Scenes").with_suffix("").as_posix(): p for p in sorted((game / "Scenes").rglob("*.nscene"))}
    prints = {n: fingerprint(p, game) for n, p in scenes.items()}
    api = "D3D11" if a.backend == "d3d11" else "OpenGL"
    known = {n: e["fingerprint"] for d, s in base.items() if api in d for n, e in s.items()}
    if a.haritalar == ["hepsi"]:
        chosen = list(scenes)
    elif a.haritalar:
        chosen = [n for n in scenes if n in a.haritalar or n.split("/")[-1] in a.haritalar]
        missing = [h for h in a.haritalar if not any(h in (n, n.split("/")[-1]) for n in scenes)]
        if missing:
            sys.exit("Bilinmeyen harita: " + ", ".join(missing))
    else:
        chosen = [n for n in scenes if known.get(n) != prints[n]]
    if not chosen:
        print("Değişen harita yok.")
        return 0

    notes, errors, latest = {}, {}, json.loads(json.dumps(base))
    with tempfile.TemporaryDirectory(prefix="harita_basarim_") as tmp:
        for n in chosen:
            result, device, error = measure(exe, game, scenes[n], a.backend, Path(tmp))
            if error and error.startswith("kod 5"):   # donma bekçisi: bilgisayar o an başka işle yüklüyse açılış 15 s'yi aşabilir
                print(f"{n}: oyun donma bekçisiyle kapandı, bir kez daha deneniyor", flush=True)
                result, device, error = measure(exe, game, scenes[n], a.backend, Path(tmp))
            if error:
                errors[n] = error
                print(f"{n}: AÇILMADI/EKSİK {error}", flush=True)
                continue
            old = base.get(device, {}).get(n, {}).get("views", {})
            result = {v: slim(p) for v, p in result.items()}
            entry = {"fingerprint": prints[n], "views": result}
            bad = False
            for v, p in result.items():
                found = compare(p, old[v]) if v in old else []
                bad |= bool(found)
                if found:
                    notes[(device, n, v)] = found
                top = max(p["gpu"].items(), key=lambda x: x[1]["ms"])
                kinds = {}
                for k, x in p["gpu"].items():
                    kinds[k.split("/")[0]] = kinds.get(k.split("/")[0], 0.0) + x["ms"]
                print(f"{n} · {v}: GPU {p['gpuMs']:.1f} ms  " + "  ".join(f"{KINDS.get(k, k)} {x:.1f}" for k, x in sorted(kinds.items(), key=lambda x: -x[1])[:4])
                      + f"  (en pahalı {top[0]})" + ("  GERİLEME: " + "; ".join(found) if found else ""), flush=True)
            latest.setdefault(device, {})[n] = entry
            if a.kaydet or not bad:   # gerileyen harita, --kaydet denene dek eski başvurusuyla ölçülür
                base.setdefault(device, {})[n] = entry
    for d in base:   # silinen haritalar
        base[d] = {n: e for n, e in base[d].items() if n in scenes}
        latest[d] = {n: e for n, e in latest.get(d, {}).items() if n in scenes}
    base_file.write_text(json.dumps(base, ensure_ascii=False, indent=1, sort_keys=True), encoding="utf-8", newline="\n")
    report(latest, a.hedef, notes, errors)
    print(f"{len(chosen)} harita ölçüldü, {len(notes)} bakışta gerileme, {len(errors)} harita açılmadı. Rapor: {OUT / 'rapor.md'}")
    return min(len(notes) + len(errors), 255)


if __name__ == "__main__":
    sys.exit(main())
