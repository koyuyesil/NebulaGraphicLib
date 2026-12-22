"""NebulaTests'i koşut çalıştırır: her test ayrı süreçtir, sonuçlar tek özet hâlinde yazılır.

  python tools/run_tests.py                 hızlı testler
  python tools/run_tests.py all             yavaşlar dahil hepsi (eski bölümler hariç)
  python tools/run_tests.py artemis export  adıyla seçilen testler
  --jobs N      aynı anda çalışan süreç (varsayılan: mantıksal çekirdek - 2)
  --config C    Release (varsayılan) ya da Debug
  --logs K      günlük klasörü (varsayılan: <geçici>/NebulaTests_logs)

Çıkış kodu: başarısız test sayısı. Her testin tam çıktısı günlük klasöründeki <ad>.txt dosyasındadır.
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = Path(os.environ.get("NebulaBuildRoot") or ROOT)   # derleme çıktısının kökü (NebulaBuild.props ile aynı değişken)
# En uzun sürenler önce başlar: toplam süreyi en uzun test belirler, sona kalırsa çekirdekler boş bekler.
LONG_FIRST = ["dock", "rendezvous", "cw", "artemis", "handoff", "issdefense", "gravity", "coast", "projectbuild", "export", "exportgame"]


def list_tests(exe):
    out = subprocess.run([exe, "list"], capture_output=True, encoding="utf-8", check=True).stdout
    tests = []
    for line in out.splitlines():
        if line.strip():
            tests.append((line.split()[0], "(yavaş)" in line, "(eski, önemsiz)" in line))
    return tests


def run_one(exe, name, logs):
    start = time.monotonic()
    log = logs / f"{name}.txt"
    with open(log, "wb") as out:
        code = subprocess.run([exe, name, "--root", str(ROOT)], stdout=out, stderr=subprocess.STDOUT).returncode
    return name, code, time.monotonic() - start, log


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    p = argparse.ArgumentParser(description="NebulaTests koşut çalıştırıcısı")
    p.add_argument("tests", nargs="*")
    p.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    p.add_argument("--config", default="Release", choices=["Release", "Debug"])
    p.add_argument("--logs", default=str(Path(tempfile.gettempdir()) / "NebulaTests_logs"))
    a = p.parse_args()

    exe = BUILD / "x64" / a.config / "NebulaTests.exe"
    if not exe.exists():
        sys.exit(f"Test programı yok: {exe} (önce derleyin)")
    # Kopyadan çalışır: uzun koşu sürerken NebulaTests yeniden derlenebilir (çalışan exe'nin üzerine yazılamaz).
    # Klasör x64 altında kalır; testler oynatıcıyı ve SDK paketini exe'nin yerine göre bulur.
    copy = BUILD / "x64" / "TestRun" / f"NebulaTests_{os.getpid()}.exe"
    copy.parent.mkdir(exist_ok=True)
    for old in copy.parent.glob("NebulaTests_*.exe"):
        try:
            old.unlink()
        except OSError:
            pass   # başka bir koşu kullanıyor
    shutil.copy2(exe, copy)
    exe = copy
    known = list_tests(exe)
    if a.tests in ([], ["all"]):
        names = [n for n, slow, legacy in known if not legacy and (a.tests or not slow)]
    else:
        names = a.tests
        unknown = set(names) - {n for n, _, _ in known}
        if unknown:
            sys.exit("Bilinmeyen test: " + ", ".join(sorted(unknown)))
    names.sort(key=lambda n: LONG_FIRST.index(n) if n in LONG_FIRST else len(LONG_FIRST))

    logs = Path(a.logs)
    logs.mkdir(parents=True, exist_ok=True)
    start = time.monotonic()
    failed = []
    with ThreadPoolExecutor(max(1, a.jobs)) as pool:
        for job in as_completed([pool.submit(run_one, exe, n, logs) for n in names]):
            name, code, seconds, log = job.result()
            print(f"{'tamam     ' if code == 0 else 'BAŞARISIZ '} {name:<16} {seconds:7.1f} s", flush=True)
            if code != 0:
                failed.append(name)
                lines = log.read_text(encoding="utf-8", errors="replace").splitlines()
                for line in [l for l in lines if "BAŞARISIZ" in l or "HATA" in l][:12]:
                    print("    " + line.strip())
                print(f"    günlük: {log}")
    try:   # çıktı klasöründe test kopyası kalmaz
        copy.unlink()
        copy.parent.rmdir()
    except OSError:
        pass   # başka bir koşu sürüyor
    print(f"Sonuç: {len(failed)} / {len(names)} test başarısız, {time.monotonic() - start:.1f} s ({a.jobs} koşut)")
    return len(failed)


if __name__ == "__main__":
    sys.exit(main())
