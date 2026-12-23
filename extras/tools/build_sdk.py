"""NebulaSDK paketini üretir: başlıklar, x64 Debug/Release kütüphaneleri, MSBuild ayarları, şablonlar, düzenleyici.

  python extras/tools/build_sdk.py               derle, x64/NebulaSDK/<ana.alt> altına topla
  python extras/tools/build_sdk.py --install     derle, %LOCALAPPDATA%/NebulaSDK/<ana.alt> altına kur 
  python extras/tools/build_sdk.py --install --after-release
                                                 Release hazır, yalnız Debug kütüphanelerini derle ve kur
                                                 (NebulaEditor projesinin Release derleme sonrası olayı)
  python extras/tools/build_sdk.py --no-build    derlemeden, var olan çıktılardan topla

Paket:
  NebulaSDK.props, sdk.json      bağlantı ayarları, sürüm ve derleyici bilgisi
  include/                       NebulaPlayer.h, NebulaScript.h, NebulaVersion.h, betik ayarları
  include/Nebula/                Engine ve Runtime başlıkları (sahne üreten araçlar için)
  include/third_party/           bu başlıkların kullandığı dış başlıklar (imgui, cgltf, stb, glad)
  lib/x64/<Yapılandırma>/        NebulaEngine.lib, NebulaPlayerLib.lib ve .pdb dosyaları
  bin/                           NebulaEditor.exe, NebulaPlayer.exe
  templates/                     yeni proje şablonu
  Assets/Objects/                editörün temel şekilleri
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2] / "NebulaGraphicLib"   # motor klasörü
BUILD = Path(os.environ.get("NebulaBuildRoot") or ROOT)   # derleme çıktısının kökü (NebulaBuild.props ile aynı değişken)
MARKER = "sdk.json"   # yalnız bu dosyayı taşıyan klasörün üzerine yazılır


def engine_version():
    text = (ROOT / "include/NebulaVersion.h").read_text(encoding="utf-8")
    return re.search(r'NEBULA_ENGINE_VERSION "([0-9.]+)"', text).group(1)


def toolset():
    text = (ROOT / "NebulaEngine.vcxproj").read_text(encoding="utf-8")
    return re.search(r"<PlatformToolset>v(\d+)</PlatformToolset>", text).group(1)


def find_msbuild():
    vswhere = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / "Microsoft Visual Studio/Installer/vswhere.exe"
    out = subprocess.run([vswhere, "-latest", "-products", "*", "-requires", "Microsoft.Component.MSBuild", "-property", "installationPath", "-utf8"],
                         capture_output=True, encoding="utf-8", check=True).stdout.strip().splitlines()
    exe = Path(out[0]) / "MSBuild/Current/Bin/amd64/MSBuild.exe" if out else None
    if not exe or not exe.exists():
        sys.exit("MSBuild bulunamadı: Visual Studio 'C++ ile masaüstü geliştirme' iş yükü gerekli.")
    return exe


def build(msbuild, project, configuration):
    print(f"derleniyor: {project} ({configuration})", flush=True)
    r = subprocess.run([msbuild, ROOT / f"{project}.vcxproj", "-nologo", "-v:q", "-nr:false", f"-p:Configuration={configuration}", "-p:Platform=x64",
                        "-p:NebulaInstallSdk=false"])   # NebulaEditor'ün derleme sonrası olayı bu aracı yeniden çağırmasın
    if r.returncode:
        sys.exit(f"derleme başarısız: {project} ({configuration})")


def copy_headers(source, target, patterns=("*.h",)):
    for pattern in patterns:
        for f in source.rglob(pattern):
            to = target / f.relative_to(source)
            to.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(f, to)


def check_owned(target):
    if any(target.iterdir()) and not (target / MARKER).exists():
        sys.exit(f"{target} bu aracın ürettiği bir klasör değil, dokunulmadı.")


def remove(target):
    if target.exists():
        check_owned(target)
        shutil.rmtree(target)


def reset(target):
    remove(target)
    target.mkdir(parents=True)


def pack(target, version):
    reset(target)
    ts = toolset()
    (target / MARKER).write_text(json.dumps({"name": "NebulaSDK", "version": version, "platform": "x64", "toolset": ts}, indent=2) + "\n", encoding="utf-8")
    props = (ROOT / "sdk/NebulaSDK.props").read_text(encoding="utf-8")
    for name, value in (("NebulaSdkVersion", version), ("NebulaSdkToolset", ts)):
        empty = f"<{name}></{name}>"
        if props.count(empty) != 1:
            sys.exit(f"sdk/NebulaSDK.props içinde {empty} bulunamadı")
        props = props.replace(empty, f"<{name}>{value}</{name}>")
    (target / "NebulaSDK.props").write_text(props, encoding="utf-8")

    shutil.copy2(ROOT / "sdk/NebulaContent.targets", target / "NebulaContent.targets")

    inc = target / "include"
    inc.mkdir()
    for f in ("NebulaPlayer.h", "NebulaScript.h", "NebulaVersion.h", "NebulaScripts.props", "NebulaScriptModule.cpp"):
        shutil.copy2(ROOT / "include" / f, inc / f)
    copy_headers(ROOT / "src/Engine", inc / "Nebula/Engine")
    copy_headers(ROOT / "src/Runtime", inc / "Nebula/Runtime")
    for name in ("imgui", "cgltf", "stb"):
        copy_headers(ROOT / "vendor" / name, inc / "third_party" / name)
        for lic in (ROOT / "vendor" / name).glob("LICENSE*"):
            shutil.copy2(lic, inc / "third_party" / name / lic.name)
    copy_headers(ROOT / "include/glad", inc / "third_party/glad/glad")
    copy_headers(ROOT / "include/KHR", inc / "third_party/glad/KHR")

    for cfg in ("Debug", "Release"):
        lib = target / "lib/x64" / cfg
        lib.mkdir(parents=True)
        for name in ("NebulaEngine", "NebulaPlayerLib"):
            for ext in (".lib", ".pdb"):
                shutil.copy2(BUILD / "x64" / cfg / (name + ext), lib / (name + ext))
    (target / "bin").mkdir()
    for exe in ("NebulaEditor.exe", "NebulaPlayer.exe"):
        shutil.copy2(BUILD / "x64/Release" / exe, target / "bin" / exe)
    shutil.copytree(ROOT / "sdk/templates", target / "templates")
    shutil.copytree(ROOT / "Assets", target / "Assets")
    size = sum(f.stat().st_size for f in target.rglob("*") if f.is_file()) / 2**20
    print(f"NebulaSDK {version}: {size:.0f} MB")


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    p = argparse.ArgumentParser(description="NebulaSDK paketleyici")
    p.add_argument("--no-build", action="store_true")
    p.add_argument("--install", action="store_true")
    p.add_argument("--after-release", action="store_true")
    a = p.parse_args()
    version = engine_version()
    line = version.rsplit(".", 1)[0]
    if not a.no_build:
        msbuild = find_msbuild()
        build(msbuild, "NebulaPlayerLib", "Debug")
        for project in () if a.after_release else ("NebulaPlayer", "NebulaEditor"):
            build(msbuild, project, "Release")
    target = Path(os.environ["LOCALAPPDATA"]) / "NebulaSDK" / line if a.install else BUILD / "x64/NebulaSDK" / line
    # Önce yanına toplanır, tamamlanınca yerine konur: yarıda kalırsa kurulu SDK bozulmaz.
    fresh, old = target.with_name(line + ".yeni"), target.with_name(line + ".eski")
    pack(fresh, version)
    if target.exists():
        check_owned(target)
        remove(old)
        try:
            target.rename(old)
        except OSError:
            remove(fresh)
            # MSBuild uyarı biçimi: Hata Listesi'nde görünür, Release derlemesi başarısız sayılmaz.
            print(f"build_sdk.py : warning NEBULA009: SDK yenilenmedi, {target} kullanımda. SDK içindeki editörü ya da klasörü kullanan programı kapatıp yeniden derleyin.")
            return
    fresh.rename(target)
    remove(old)
    print(f"{'kuruldu' if a.install else 'paket'}: {target}")


if __name__ == "__main__":
    main()
