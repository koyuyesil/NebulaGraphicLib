# Eski bölümler (plansız, önemsiz)

Aşağıdaki sahneler plan dışı yapılmış ilk bölümlerdir. Silinmedi, çalışır durumda tutulur ama öncelik değildir.
Öncelik: üç görev dizisi (Artemis II, Crew-1, Apollo 17) ve test senaryoları (`Scenes/Test`, `tests/scenarios`).

| Sahne | Not |
| --- | --- |
| `AyGorevi.nscene`, `AydanOrion.nscene`, `OrionBulusma.nscene`, `OriondanAy.nscene` | Menüde "Eski bölümler" başlığında |
| `IssdenAya.nscene`, `AydanIss.nscene` | ISS ↔ Ay; menüde yok |

Testleri: `NebulaTests legacy` (celestialsync, iss, moon, scenarios). Varsayılan ve `all` kümelerinde çalışmaz.

Bilinen durum (2026-12-19): Dünya dönüş düzeltmesinden (IAU Q düğümü) sonra `IssdenAya.nscene` içindeki araç durumları eski,
hatalı dönüşe göre kaydedildiği için `celestialsync` başarısızdır; sahne yeniden üretilince düzelir.
