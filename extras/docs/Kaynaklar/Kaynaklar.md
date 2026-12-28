# Kaynaklar (rapor için derleme)

Projede kullanılan değerlerin dayandığı belgeler. İndirilen PDF'ler `pdf/` klasöründedir; her satırda belge, adresi ve
hangi değer için kullanıldığı yazılır. Yeni kaynak eklendikçe bu tablo güncellenir. Ders kitabı kaynakları
`../MatematikselModeller.md` tablosundadır.

## Artemis II / SLS

| Dosya | Belge ve adres | Kullanıldığı yer |
|---|---|---|
| (web, PDF yok) | NASA, *Artemis II Launch Day Updates* (canlı blog, 1 Nisan 2026), https://www.nasa.gov/blogs/missions/2026/04/01/live-artemis-ii-launch-day-updates/ | Güneş paneli kanatlarının açılması T+18 dk'da başlar; 18:59 EDT'de (T+24 dk) dört kanat tamamen açık |
| (web, PDF yok) | NASA, *Artemis II Flight Day 5: Correction Burn Complete* (5 Nisan 2026), https://www.nasa.gov/blogs/missions/2026/04/05/artemis-ii-flight-day-5-correction-burn-complete/ | Gidişte tek düzeltme yanması: 17,5 s (23:03 EDT); ilk ikisi, ayrılış yanması isabetli olduğu için iptal edildi. Bölümdeki 0,6 m/s sapma ve ~33 m/s düzeltme bu yüzden kurgudur |
| (web, PDF yok) | ESA Orion blogu, *Artemis II solar wings* (10 Mart 2025), https://blogs.esa.int/orion/2025/03/10/artemis-ii-solar-wings/ | Dört kanatlı ESM güneş paneli düzeni |
| `pdf/NASA_SLS-Reference-Guide-Artemis-II.pdf` | NASA, *Space Launch System Reference Guide for Artemis II* | Kalkış azimutu 62–108°, BSM 15° döndürme (Artemis II), RS-25 gaz profili (%109, max-Q, T+123 s %85, MECO T+483 s), "motorlar iki düzlemde hidrolik eyleyicilerle döndürülür (pitch, yaw, roll)", motor ve SRB lülelerinin aynı düzlemde olması |
| `pdf/NTRS-20230001023_SLS-Core-Stage-TVC-genel.pdf` | NASA NTRS 20230001023, *Overview of the SLS Core Stage Thrust Vector Control System* (AAS 2023) — https://ntrs.nasa.gov/citations/20230001023 | Her RS-25 için iki eyleyici (pitch ve yaw düzlemi), 8 Shuttle mirası Type III hidrolik eyleyici, 3 000 psi, dört bağımsız hidrolik sistem |
| `pdf/NTRS-20230000649_SLS-TVC-ucus-surtunme.pdf` | NASA NTRS 20230000649, Wall vd., SLS TVC uçuş performansı ve yalpa sürtünmesi (AAS 2023) — https://ntrs.nasa.gov/citations/20230000649 | Çekirdek TVC, SRB'lerle denetimi paylaşır; SRB ayrıldıktan sonra tek denetim kaynağı. Komut çözünürlüğü ~0,005° |
| `pdf/AAS-25-122_SLS-SRB-ayrilma-dinamigi.pdf` | AAS 25-122, Addona vd., *Dynamics and Clearance Analysis of SLS Block-1 and Block-1B SRB Separation Event* | SRB ayrılma sırası, ayrılmadan önce SRB lülelerinin "null" konumuna alınması, BSM itki yönü |
| `pdf/NASA_SLS-SRB-fact-sheet-2024.pdf` | NASA, *SLS Solid Rocket Booster* bilgi notu (2024) — https://www.nasa.gov/wp-content/uploads/2024/07/sls-4904-sls-solid-rocket-booster-fact-sheet-jul2024-508.pdf | SRB TVC sistemi arka etekte, lüleyi booster aviyoniğinin komutuyla yönlendirir |
| `pdf/AAS-24-Artemis-I-Orion-yorunge-denetimi.pdf` | Richardson, Martin, Marcy, Gonzalez, *Artemis I Orion Orbit Control System Performance* (AAS ön baskı, 2024) — https://d1io3yog0oux5.cloudfront.net/_30dd6f2a888d346314b11153488ad574/draper/db/2545/24041/document/AAS_Breckenridge_A1_OMT_Controls_01_11_2024.pdf | Süzülüş yönelimi "biased tail-to-Sun" (görevin çoğu), yönelim manevraları 0,5°/s (CM/SM ayrılması 1°/s), tutuş ölü bandı ≈ 6° yuvarlanma / 2° yunuslama / 4° sapma (sıkı 2°, gevşek 17°), SM RCS faz düzlemi denetleyicisi, kanatlar iki eksenli SADM (iç eksen −40…23°, dış eksen 360°) ephemeris Güneş yönüyle. Eğiklik (bias) açısı yayımlanmamış: 0° |
| `../../../example/AyGorevi/Tools/kaynak/Orion_capsule_no_fbc.stl` (model) | Kanada Uzay Ajansı, *3D printing – model of the Orion spacecraft*, Credit: NASA — https://www.asc-csa.gc.ca/eng/multimedia/search/image/19824 | Orion mürettebat modülü baskı modeli (1:30, cm; çap 16,3 cm, yükseklik 10,6 cm; koni 32,4°, iki pencere, yan kapak, RCS yuvaları). Oyundaki CM bu modelden ölçeklenir (5,02 m); ileri bölme örtüsü eklenir |
| `pdf/AIAA-2010-8062_Orion-giris-ekrani-PFD.pdf` | AIAA 2010-8062, *Orion Entry Display Feeder and Interactions with the Entry Monitor System* — https://engineering.purdue.edu/~mjgrant/orion-entry-display-feeder.pdf | Orion PFD (Şekil 2, Tablo 1): ADI küresi, dönme hızı ve hataları kürenin üstünde/sağında/altında dereceli çubuklarda, sağda sayısal yatış/yunuslama/sapma, hız bandı, irtifa ve irtifa hızı, eksenel ivme (10 g sarı, 12 g kırmızı), AUTO/MANUAL, güdüm kipi; macenta hata iğnesi |
| `pdf/NTRS-20110013203_Orion-elle-kullanim-ekranlar.pdf` | NASA NTRS 20110013203, Tigges vd., *Orion Capsule Handling Qualities for Atmospheric Entry* — https://ntrs.nasa.gov/citations/20110013203 | Kokpitte üç ekran birimi; ADI'de yön (fly-to) hata iğnesi ve gövde dönme hızları; Shuttle mirası ekran; hata iğnesi aralığı ±15° |
| (web, PDF yok) | NASA, *Crew Systems* — https://www.nasa.gov/reference/crew-systems/ | Üç ekran birimi (DU1 komutan, DU2 ortak, DU3 pilot), çerçeve tuşları (edge keys) ve döner düğme, iki imleç denetim aygıtı, elektronik yordamlar |
| (web, PDF yok) | NASA, *Artemis I Flight Day 14: Deep Space Testing Continues* (29 Kasım 2022) — https://www.nasa.gov/blogs/missions/2022/11/29/artemis-i-i-flight-day-14-deep-space-testing-continues/ | Orion normalde "tail to sun": arka kısım Güneş'e (ısıl kararlılık ve güç üretimi); yunuslama ve sapmada 20°'ye dek sapabilir |

## Shuttle mirası itki yönlendirme (SLS aynı yalpa bloğu ve eyleyicileri kullanır)

| Dosya | Belge ve adres | Kullanıldığı yer |
|---|---|---|
| `pdf/NTRS-19810002597_Shuttle-SRB-TVC-NASA-TM.pdf` | NASA TM (NTRS 19810002597), Shuttle SRB TVC alt sistemi — https://ntrs.nasa.gov/citations/19810002597 | Gereksinim tablosu: Orbiter (SSME) yalpa açısı ±10,5° / ±8,5°, SRB ±5,0°; SRB yalpa hızı 5,0°/s/eksen (tek HPU ile 3,0°/s). Mikrofişten taranmış, tablo kısmen okunaksız |
| `pdf/NAS-04-015_Shuttle-SSME-SRB-yalpa-acilari.pdf` | NASA NAS Technical Report NAS-04-015 (2004) — https://www.nas.nasa.gov/publications/software/docs/cart3d/pages/publications/nas-04-015.pdf | "SRB nozzles deflect ±5 in both pitch and yaw, and each SSME nozzle pitches ±10.5 and yaws ±8.5" (üstteki tabloyu doğrular) |
| `pdf/NTRS-20230001017_SLS-CS-TVC-miras-donanim.pdf` | NASA NTRS 20230001017, *Core Stage TVC Systems Engineering Challenges in Reusing Heritage Hardware* (AAS 2023, Artemis I) — https://ntrs.nasa.gov/citations/20230001017 | **SLS ↔ Shuttle bağı:** SLS çekirdek katı Orbiter TVC hidrolik servo eyleyicilerini (iki küçük değişiklikle) ve Orbiter yalpa bloğu/yatağını doğrudan kullanır; miras donanım miras tasarım yeteneği içinde kullanılır. Bu nedenle Orbiter (SSME) yalpa sınırları ±10,5° / ±8,5° RS-25'lerin SLS'teki sınırı olarak alınır. Yalnız özet sayfası |
| `pdf/NTRS-20230001550_SLS-CS-TVC-miras-donanim-sunum.pdf` | NASA NTRS 20230001550, aynı çalışmanın sunumu — https://ntrs.nasa.gov/citations/20230001550 | Görüntü olarak kaydedilmiş; metin çıkarılamadı, sayısal değer okunamadı |
| `pdf/NTRS-20230000642_SLS-Green-Run-yapisal.pdf` | NASA NTRS 20230000642, Moore, *Structural Dynamics Observations in SLS Green Run Hot Fire Testing* (AAS 23-157) | Her RS-25E küresel yalpa yatağına bağlı, pitch ve yaw ayrı mekanik geri beslemeli hidrolik eyleyicilerle; açı–piston modeli (Simplex/MASV) |
| `pdf/NTRS-20230000549_SLS-yalpa-yatagi-surtunmesi-Russell.pdf` | NASA NTRS 20230000549, Russell, *Gimbal Bearing Friction in the SLS Core Stage TVC System* | Görüntü olarak kaydedilmiş; metin çıkarılamadı |
| `pdf/NASA_Shuttle-SRB-Overview.pdf` | NASA, Shuttle SRB Overview — https://ibiblio.org/apollo/Shuttle/Reference/SRB%20Overview.pdf | Esnek yataklı, her yöne dönebilen lüle; iki eyleyici (rock, tilt); iki HPU ile 5°/s, tek HPU %110 ile 3°/s |
| `pdf/NTRS-20230000439_SLS-yalpa-yatagi-surtunmesi.pdf` | NASA NTRS 20230000439, *Gimbal Bearing Friction in the SLS Core Stage TVC System* — https://ntrs.nasa.gov/citations/20230000439 | Her motorda birbirine dik iki düzlemde iki eyleyici; açı sınırı vermez |
| `pdf/NASA_SLS-RS-25-fact-sheet.pdf` | NASA, SLS RS-25 bilgi notu — https://www.nasa.gov/sites/default/files/atoms/files/sls_rs25_engine_fs_508.pdf | RS-25 genel değerleri; açı sınırı vermez |
| `pdf/NTRS-19860012108_SSME-genis-bogaz.pdf` | NASA NTRS 19860012108, SSME "Large Throat" lüle akış çözümlemesi — https://ntrs.nasa.gov/citations/19860012108 | Geniş boğazlı SSME (SLS'teki RS-25): genişleme oranı 77,5'ten 69,5:1'e, %109 güçte yanma odası basıncı 3285'ten 3010 psia'ya; egzoz jeti modeli (RocketPlume) |

## Orion

| Dosya | Belge ve adres | Kullanıldığı yer |
|---|---|---|
| `pdf/NASA_Orion-by-the-Numbers-2026.pdf` | NASA, *Orion by the Numbers* (2026) — https://www.nasa.gov/wp-content/uploads/2026/01/orion-by-the-numbers-2026b.pdf | LAS 7 711 kg; CM RCS 12 × 160 lbf; SM RCS 24; 8 yardımcı itici; OMS-E 6 000 lbf |
| `pdf/NTRS-20170009574_Orion-ESM-gelistirme.pdf` | NASA NTRS 20170009574, Orion European Service Module geliştirme — https://ntrs.nasa.gov/citations/20170009574 | 24 RCS 6 kümede; 2 yuvarlanma kümesi CMA altında, 4 küme altta; güneş paneli SADM açıları |
| `pdf/NTRS-20180008543_Orion-ESM-AIAA.pdf` | NASA NTRS 20180008543 (AIAA) — https://ntrs.nasa.gov/citations/20180008543 | ESM itki alt sistemi, RCS kümeleri |
| `pdf/NTRS-20180004488_Orion-ESM-IAC17-itki.pdf` | NASA NTRS 20180004488 (IAC-17.C4.4.3) — https://ntrs.nasa.gov/citations/20180004488 | Şekil 6 RCS kümesi (4 nozul, 2 yön), yardımcı itici 465 N |

## Gökyüzü

| Dosya | Belge ve adres | Kullanıldığı yer |
|---|---|---|
| `pdf/Krisciunas-Schaefer-1991_Ay-isigi-parlakligi.pdf` | Krisciunas & Schaefer, *A Model of the Brightness of Moonlight*, PASP 103:1033 (1991) — https://articles.adsabs.harvard.edu/pdf/1991PASP..103.1033K | Ay ışığı: kadir–evre bağıntısı (denk. 9), Güneş kadiri −26,74, karşıt konum etkisi (uygulanmadı) |
| `pdf/Nawar_Integrated-Starlight-Poles.pdf` | Nawar, Tadross, Mikhail, Morcos, *Brightness and Color of the Integrated Starlight at Celestial, Ecliptic and Galactic Poles* | Gece gökyüzü yıldız ışığı parlaklığı |

## Kullanıcı doğrulamaları (görsel/video)

| Tarih | Konu | Dayanak |
|---|---|---|
| 2026-12-20 | Orion ESM RCS küme yerleri ve 45° nozul yönleri | Kullanıcının ekran görüntüleri ve doğrulaması; https://www.youtube.com/watch?v=0AqxJn_iLxs (9:58–11:14: 33 motor) |
| 2026-12-18 | SRB ve LAS ayrılması görünümü | https://www.youtube.com/shorts/H6RCCPLVWOw, https://www.youtube.com/watch?v=uPueVefF5hQ |

## Bulunamayanlar (açık sorular)

- RS-25'lerin SLS üzerindeki yalpa açı sınırı: SLS belgelerinde sayı olarak yazılmış değer bulunamadı. NASA'nın Artemis/SLS
  raporu (NTRS-20230001017) Orbiter eyleyicilerinin ve yalpa yatağının SLS'te aynen kullanıldığını söyler; sınır bu nedenle Orbiter
  değeri ±10,5° / ±8,5° (NASA TM ve NAS-04-015) alınır. Görüntü olarak kaydedilmiş iki NASA belgesi (20230001550, 20230000549)
  okunamadı; sayı bunlarda olabilir. NASASpaceFlight (2018) SLS gereksinimini 8° olarak aktarır; sayfa erişime kapalı (403), doğrulanamadı.
- Beş segmentli SRB lülesinin açısı: SLS'e özgü değer yok; Shuttle SRB ±5° (iki birincil kaynak). İkincil bir kaynakta geçen "8°
  her eksende" değeri birincil kaynaklarla çelişir, kullanılmaz.
- RS-25 yalpa hızı: NASA TM tablosu okunaksız (20–25°/s olabilir); doğrulanamadı.
- ESM RCS kümelerinin kesin açısal yerleri: yayımlanmış çizim yok; kullanıcı doğrulaması.

## ISS savunması (kurgu bölüm): parçalanma, balistik, güdüm, lazer

| Dosya | Belge ve adres | Kullanıldığı yer |
|---|---|---|
| `pdf/NASA-ODQN-15-4_Krisko-2011_Standart-parcalanma-modeli.pdf` | P. H. Krisko, "Proper Implementation of the 1998 NASA Breakup Model", *Orbital Debris Quarterly News* 15(4), Ekim 2011 — https://orbitaldebris.jsc.nasa.gov/quarterly-news/pdfs/odqn15-4.pdf | NASA standart parçalanma modeli (SBM): parça sayısı N = 0,1 M^0,75 Lc^−1,71, felaket eşiği 40 J/g, felaket dışı çarpışmada M = m_p v² (km/s), alan–boyut ilişkisi, A/m dağılımı ve Δv dağılımı (`Engine/Combat/Fragmentation`) |
| (web, PDF yok) | N. L. Johnson, J.-C. Liou, P. H. Krisko, P. D. Anz-Meador, "NASA's New Breakup Model of EVOLVE 4.0", *Advances in Space Research* 28(9), 2001, s. 1377–1384 — doi:10.1016/S0273-1177(01)00423-9 | SBM'nin özgün yayını; uzay aracı A/m katsayı tabloları (α, μ₁, σ₁, μ₂, σ₂ ve küçük parça normali) |
| (kod, PDF yok) | ESA, *NASA Breakup Model C++ uygulaması* — https://github.com/esa/NASA-breakup-model-cpp (`UtilityAreaMassRatio.h`, `Breakup.cpp`, `Collision.h`) | Katsayıların ve geçiş aralıklarının (0,08–0,11 m) bağımsız denetimi |
| `pdf/arXiv-2111.12196_Thiele-Boley_ASAT-enkaz-SBM.pdf` | S. Thiele, A. C. Boley, "Investigating the risks of debris-generating ASAT tests in the presence of megaconstellations", arXiv:2111.12196 (2022) | SBM'nin yörüngede parçalanma benzetiminde kullanımı; Δv dağılımının uygulanışı |
| (kitap) | P. Zarchan, *Tactical and Strategic Missile Guidance*, 6. bs., AIAA, 2012, böl. 2 ve 8 | Gerçek orantılı seyrüsefer (True PN) a = N V_c (Ω × r̂); güdümlü önleyici ve dron (`Engine/Combat/Ballistics`, `CombatAutonomy`) |
| (kitap) | A. E. Siegman, *Lasers*, University Science Books, 1986, §17 | Gauss ışını yarıçapı w(z) = w₀√(1 + (z/z_R)²), açıklıktan geçen güç oranı 1 − e^(−2a²/w²) (lazer) |
| (kitap) | D. G. Gilmore (ed.), *Spacecraft Thermal Control Handbook*, 2. bs., Aerospace Press, 2002 | Lazer ısıl modeli C dT/dt = P(1/η − 1) − εσA(T⁴ − T_bat⁴); LEO ışınım batağı ≈ 233 K |
| (kitap) | C. Ericson, *Real-Time Collision Detection*, 2005, §5.3.3 | Mermi yolu–yönlü kutu kesişimi (dilim yöntemi) |
| (web, PDF yok) | Aglietti vd., "The active space debris removal mission RemoveDEBRIS. Part 2: In orbit operations", *Acta Astronautica* 168, 2020 — doi:10.1016/j.actaastro.2019.09.001 | Ağla yakalama gösteriminin gerçek örneği (ağ yarıçapı birkaç m, düşük açılma hızı); oyundaki ağın ölçeği |

## Ay yüzeyi

| Dosya | Belge ve adres | Kullanıldığı yer |
|---|---|---|
| (veri, PDF yok) | NASA GSFC / USGS Astrogeology, *Moon LRO LOLA DEM 118m v1* (Mart 2014) — https://astrogeology.usgs.gov/search/map/moon_lro_lola_dem_118m | Ay üssünün çevresindeki yükseklik haritası (`Assets/Moon/ay_yukseklik_us_256ppd.png`) |
| (web, PDF yok) | D. E. Smith vd., "Initial observations from the Lunar Orbiter Laser Altimeter (LOLA)", *Geophysical Research Letters* 37, L18204, 2010 — doi:10.1029/2010GL043751 | LOLA verisinin tanıtım yayını |
| (web, PDF yok) | A. Schneider, N. Vos, "The Real-time Volumetric Cloudscapes of Horizon Zero Dawn", SIGGRAPH 2015, *Advances in Real-Time Rendering* | Hacimsel bulut: yoğunluk alanı ve ışın yürütme (`Pbr/CloudShaders.h`) |
| (web, PDF yok) | S. Hillaire, "Physically Based Sky, Atmosphere and Cloud Rendering in Frostbite", SIGGRAPH 2016, *Physically Based Shading* | Çoklu saçılma oktavları, enerji korunumlu tümlev, bulut gölgesi |
| (web, PDF yok) | S. Hillaire, "A Scalable and Production Ready Sky and Atmosphere Rendering Technique", *Computer Graphics Forum* 39(4), 2020 — doi:10.1111/cgf.14050 | Havadan perspektif hacmi ve gökyüzü tablosu (`Pbr/AerialShaders.h`) |
| (veri, PDF yok) | NASA Earth Observatory, *Blue Marble: Next Generation* w/ Topography, Nisan 2004, 500 m (8 parça) — https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/base-topography/ | Gündüz paftaları z4–z6 |
| (veri, PDF yok) | NASA Earth Observatory, *Black Marble 2016*, 500 m (8 parça) — https://science.nasa.gov/earth/earth-observatory/earth-at-night/maps/ | Gece paftaları z4–z6 |
| (web, PDF yok) | Microsoft, "BC7 Format" ve "BC7 Format Mode Reference" (Direct3D 11) | Öbek renk dokusu sıkıştırması (`RenderCore/BlockCompression`) |
| (web, PDF yok) | Institution of Lighting Professionals, PLG05 *The Brightness of Illuminated Advertisements* | Araç lambalarının gece ışıklılığı (`IncidentMeter.h`, `LampDimming`) |
