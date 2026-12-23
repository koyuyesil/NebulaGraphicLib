"""extras/docs/publish/article altındaki Markdown makaleyi siteye gönderir.

  python extras/tools/article_yayinla.py extras/docs/publish/article/yazi.md              taslak olarak kaydeder
  python extras/tools/article_yayinla.py extras/docs/publish/article/yazi.md --yayinla    yayımlar
  python extras/tools/article_yayinla.py --yayinla                                               sonekli olmayanların hepsini yayımlar

Yayımlanan dosyanın adına .published soneki eklenir (yazi.md -> yazi.published.md).
Dosya verilmezse extras/docs/publish/article altındaki soneksiz .md dosyalarının hepsi gönderilir.
Sonekli bir dosya adıyla verilirse sitede güncellenir, adı değişmez.

Herd sitesi (aerospace.test) HTTPS ile sunulmuyor: SITE http:// olmalı. https:// verilirse bağlantı kurulamaz.

Sitenin .env dosyasına:
PUBLISH_TOKEN_HASH=ea0b3c9ec80ce5aa2f1665455f8409a4118e75810b1a05a87767a6772f6258cf
"""

# ---------------- AYARLAR ----------------
SITE = "http://aerospace.test"
ANAHTAR = ""    # boşsa BLOG_TOKEN ortam değişkeninden alınır. Buraya yazarsanız bu dosyayı commit etmeyin.
# -----------------------------------------

import argparse
import json
import os
import re
import sys
import urllib.error
import urllib.request
from pathlib import Path
from urllib.parse import urlparse

ALANLAR = ("title", "slug", "category", "excerpt")
MAKALELER = Path(__file__).resolve().parent.parent / "docs" / "publish" / "article"
SONEK = ".published"


def yayimlandi_mi(dosya: Path) -> bool:
    return dosya.stem.endswith(SONEK)


def sonek_ekle(dosya: Path) -> Path:
    """yazi.md -> yazi.published.md; hedef varsa üzerine yazmaz."""
    hedef = dosya.with_name(dosya.stem + SONEK + dosya.suffix)
    if hedef.exists():
        raise SystemExit(f"{hedef} zaten var: {dosya.name} yayımlandı ama yeniden adlandırılamadı")
    return dosya.rename(hedef)
GORSEL = re.compile(r"^!\[[^\]\n]*\]\((?:https?://|/)[^\s)]+\)$")


def yazi_oku(dosya: Path) -> dict[str, str]:
    """Dosyanın başındaki bilgi bölümünü ve gövdeyi okur, sitenin gösteremeyeceği biçimleri reddeder."""
    if not dosya.is_file():
        raise SystemExit(f"Dosya yok: {dosya}")
    parcalar = dosya.read_text(encoding="utf-8-sig").replace("\r\n", "\n").split("---\n", 2)
    if len(parcalar) != 3 or parcalar[0].strip():
        raise SystemExit(f"{dosya}: dosya --- ile ayrılmış bilgi bölümüyle başlamalı")
    bilgi = dict(satir.split(": ", 1) for satir in parcalar[1].splitlines() if ": " in satir)
    eksik = [a for a in ALANLAR if not bilgi.get(a, "").strip()]
    if eksik:
        raise SystemExit(f"{dosya}: eksik alan: {', '.join(eksik)}")
    govde = parcalar[2].strip()
    for blok in re.split(r"\n{2,}", govde):
        if GORSEL.match(blok) or blok.startswith("## "):
            continue
        if re.search(r"\*\*|`|\]\(|^#|^\|", blok, re.M):
            raise SystemExit(f"{dosya}: sitenin göstermediği biçim (kalın, kod, bağlantı, tablo): {blok[:80]}")
    return {**{a: bilgi[a].strip() for a in ALANLAR}, "body": govde}


class YonlendirmeYok(urllib.request.HTTPRedirectHandler):
    """Yönlendirme izlenmez: anahtar başka bir adrese gitmesin."""

    def redirect_request(self, *args, **kwargs):
        return None


def gonder(yazi: dict[str, str], site: str, anahtar: str) -> bool:
    slug = yazi.pop("slug")
    istek = urllib.request.Request(
        f"{site}/api/v1/makaleler/{slug}",
        data=json.dumps(yazi).encode(),
        method="PUT",
        headers={"Authorization": f"Bearer {anahtar}", "Content-Type": "application/json", "Accept": "application/json"},
    )
    try:
        with urllib.request.build_opener(YonlendirmeYok).open(istek, timeout=30) as yanit:
            sonuc = json.load(yanit)
    except urllib.error.HTTPError as hata:
        print(f"{slug}: HTTP {hata.code} {hata.read().decode(errors='replace')[:500]}", file=sys.stderr)
        return False
    except urllib.error.URLError as hata:
        print(f"{slug}: siteye ulaşılamadı ({hata.reason})", file=sys.stderr)
        return False
    print(f"{sonuc['status']}: {sonuc['url']}")
    return True


def main() -> int:
    secenekler = argparse.ArgumentParser(description="Markdown yazısını siteye gönderir.")
    secenekler.add_argument("dosyalar", nargs="*", type=Path,
                            help=f"boşsa {MAKALELER} altındaki {SONEK} soneki olmayan .md dosyalarının hepsi")
    secenekler.add_argument("--yayinla", action="store_true", help="taslak yerine yayımla")
    secim = secenekler.parse_args()

    site = SITE.strip().rstrip("/")
    anahtar = ANAHTAR.strip() or os.environ.get("BLOG_TOKEN", "").strip()
    if not anahtar:
        raise SystemExit("Anahtar yok: bu dosyadaki ANAHTAR satırını doldurun ya da BLOG_TOKEN ortam değişkenini tanımlayın")
    if not (anahtar.isascii() and anahtar.isalnum()):
        raise SystemExit("Anahtar yalnız harf ve rakamdan oluşur; eksik ya da fazla kopyalanmış olabilir")
    adres = urlparse(site)
    sunucu = adres.hostname or ""
    yerel = sunucu in ("localhost", "127.0.0.1") or sunucu.endswith(".test")
    if not sunucu or not (adres.scheme == "https" or (adres.scheme == "http" and yerel)):
        raise SystemExit(f"SITE https:// ile başlamalı (yerel denemede http://aerospace.test olabilir): {SITE!r}")

    dosyalar = secim.dosyalar or sorted(d for d in MAKALELER.glob("*.md") if not yayimlandi_mi(d))
    if not dosyalar:
        print(f"Gönderilecek makale yok: {MAKALELER} altında {SONEK} soneki olmayan .md dosyası bulunmadı")
        return 0
    # Hepsi önce okunup denetlenir: biçim hatalı bir dosya varsa hiçbiri gönderilmez.
    yazilar = [(d, yazi_oku(d)) for d in dosyalar]
    for dosya, yazi in yazilar:
        if secim.yayinla:
            yazi["publication"] = "published"
        if not gonder(yazi, site, anahtar):
            return 1
        if secim.yayinla and not yayimlandi_mi(dosya):
            print(f"  {dosya.name} -> {sonek_ekle(dosya).name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
