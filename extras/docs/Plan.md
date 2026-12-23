# Motor ve Artemis simülasyonu planı

22 Aralık 2026. Çevrimiçi asıl belge: <https://claude.ai/artifact/TYpsrgzXtF4TSwY1dhp4jd>. Bu dosya o tarihteki kopyasıdır.

Öneri: her oyun, motorun sürümlenmiş SDK'sına bağlanan kendi Visual Studio çözümü olsun; editör bu projeyi yalnızca açsın ve düzenlesin. Artemis II, Crew-1 ve Apollo 17 görevleri motor deposundan çıkıp bu formattaki ilk gerçek proje olur.

## Kapsam ve varsayımlar

Motor ürünün kendisidir; Artemis onu kanıtlayan içeriktir. Bir özellik Artemis için yazılsa bile, başka bir oyunun da kullanabileceği biçimde motora girer.

- **Fizik:** kurallara azami uyum. Tam çözüm mümkün değilse yaklaşım kullanılır, hatası ölçülür ve yazılır.
- **Geliştirme deneyimi:** editör, yaygın oyun motorlarını kullanmış birinin yabancılık çekmeyeceği düzende olur.
- **Oyun:** simülasyon seyredilmez, oynanır; başarı, başarısızlık ve zorluk seviyesi vardır.
- **Bağımsız derleme:** oyun projesi, editör kurulu olmadan Visual Studio'da açılır ve derlenir.

**Görevler:** Artemis II ile iki ana görev, Crew-1 ve Apollo 17. Üçü de depoda `Missions/` altında tanımlı; sıra `Roadmap.md` Aşama 10'daki gibi kalır.

## Bugünkü durum

Katmanlı motor, editör, oynatıcı ve test projesi hazır. Eksik olan, oyunun motor deposundan bağımsız yaşayabilmesi. Durum, 22 Aralık 2026 tarihli `NebulaGraphicLib` kaynak kodu ve belgeleri okunarak çıkarıldı; kod çalıştırılmadı.

| Konu | Var olan | Eksik |
| --- | --- | --- |
| Katmanlar | NebulaEngine (statik lib), NebulaEditor, NebulaPlayer, NebulaTests | Sürümlü SDK paketi; oynatıcı lib değil, 1.357 satırlık tek `PlayerMain.cpp` |
| Oyun projesi | `game.json`, bölümler, menü, tek tıkla exe | Oyunun kendi `.sln` dosyası; editör yalnız çalışma klasöründeki projeyi açıyor |
| İçerik ayrımı | Sahne, betik ve görev dosyaları ayrı klasörlerde | Artemis sahnelerini kuran kod editörün içinde (`MissionPresets.cpp`, 89 KB; 23 Aralık 2026'da çıkarıldı) |
| Fizik | N-cisim, çok katlı araç, kenetlenme, standart atmosfer, zaman hızlandırma | Yüksek duyarlıklı efemeris, J2, kapsül aerodinamiği, paraşüt |
| Artemis II | 5 bölüm oynanabilir: kalkış, yörünge, TLI, Ay geçişi, dönüş | Bölüm 6: atmosfere giriş ve okyanusa iniş |
| Crew-1, Apollo 17 | Olay çizelgeleri ve kaynakları | 12 bölümün sahneleri, araç modelleri, yörünge verisi |

Kod okunurken çıkan üç bulgu 22 Aralık 2026'da düzeltildi. Visual Studio derlemesi ve `NebulaTests export` henüz çalıştırılmadı.

1. **Dışa aktarma `game.json` ile duruyordu.** `GameExporter` sahnesi boş ("hazırlanıyor") 13 bölümü atlamıyor, klasörü sahne diye okumaya çalışıyordu.
2. **Dışa aktarılan oyunda görev verisi eksikti.** `Missions/` altındaki `mission.json` ve `dalgalar.json` kopyalanmıyordu; görev zaman çizelgesi çıkmıyordu.
3. **Artemis II verisinde bir olay yanlış etiketliydi.** 6 Nisan 17:56 UTC ve 248.655 mil, en uzak nokta değil Apollo 13 rekorunun geçildiği an. En uzak nokta 23:02 UTC'de 252.756 mil ([Wikipedia, Artemis II](https://en.wikipedia.org/wiki/Artemis_II)).

## Katmanlı mimari

Mevcut katmanlar korunur; araya oynatıcıyı kütüphaneye çeviren tek bir katman girer. Oyun yalnız SDK'ya bağlanır, editöre bağlanmaz.

```text
Oyun projesi (kendi .sln dosyası)  <-- açar --  NebulaEditor
  Oyun.exe, scripts.dll, içerik                   |
        | bağlanır                                | kullanır
        v                                         |
+-- NebulaSDK (lib, başlıklar, props) ------------|--------+
|  NebulaPlayerLib (yeni)                         |        |
|    pencere, menü, bölüm geçişi, ayarlar, kayıt  |        |
|        v                                        v        |
|  Runtime                                                 |
|    sahne döngüsü, kamera, HUD, girdi, proje ve görev     |
|        v                                                 |
|  Engine (core)                                           |
|    matematik, sahne, fizik, yörünge, araç, denetim,      |
|    betik, grafik, varlık                                 |
+----------------------------------------------------------+
```

- Ok yönü bağımlılıktır; alt katman üsttekini bilmez. Editör silinse de oyun derlenir.
- Core, Runtime ve Player içinde hiçbir görev ya da oyun adı geçmez. Bu kural testle denetlenir.
- Yeni özellik önce Engine ya da Runtime'a girer, sonra editöre bağlanır, en son oyunda kullanılır.

## Proje formatı

"Proje içinde proje" önerilir, bir şartla: oyun, motor klasörünün içine değil yanına konur. İç içelik yalnız Visual Studio çözümünde olur. Böylece oyun klasörü tek başına taşınır, derlenir ve sürümlenir.

```text
TarihiGorevler/
  TarihiGorevler.sln        Visual Studio ile açılır, F5 ile çalışır
  game.json                 editörün açtığı proje dosyası + gereken SDK sürümü
  Nebula.local.props        makineye özel yollar (git dışında)
  Source/
    Game.vcxproj            main.cpp: tek çağrı, Nebula::RunGame
  Scripts/
    Scripts.vcxproj         scripts.dll (görev kuralları)
  Tools/
    SceneBuilder.vcxproj    sahneleri fizikle hesaplayıp yazan araç
  Scenes/  Missions/  Objects/  Assets/
  NebulaSDK/                include, lib, props (isteğe bağlı gömülü kopya)
```

Aynı proje üç biçimde kullanılır:

| Kullanım | Motor nereden gelir | Kimin için |
| --- | --- | --- |
| SDK kipi (varsayılan) | Kurulu `NebulaSDK`, hazır `.lib` | Oyun geliştirici |
| Kaynak kipi (`NebulaUseSource=true`) | Çözüme eklenen `NebulaEngine.vcxproj` | Motoru ve oyunu birlikte geliştiren |
| Gömülü kip ("VS projesi olarak ver") | Proje içindeki `NebulaSDK/` | Editörü olmayan biri; player + lib + oyun dosyaları paketi |

Bunun için motorda değişecekler:

- **Oynatıcı lib olur.** `PlayerMain.cpp` içeriği `NebulaPlayerLib`'e taşınır. Oyunun `main.cpp` dosyası yalnız `RunGame`'i çağırır; NebulaPlayer.exe de aynı çağrıyı kullanır.
- **Tek derleme yolu kalır.** Editör bugün betikleri kendi `cl` komutuyla derliyor. Bunun yerine `Scripts.vcxproj` MSBuild ile derlenir; editör ve Visual Studio aynı ayarları kullanır, sıcak yükleme korunur.
- **Dağıtılan lib `/GL` olmadan derlenir.** Release şu an `WholeProgramOptimization` ile derleniyor; böyle bir `.lib` derleyici sürümüne bağlıdır ve başka makinede bağlanmayabilir.
- **SDK sürümü yazılır.** `game.json` içine `engineVersion` girer; uyuşmazsa editör ve derleme açık hata verir.
- **Kişisel yol projeden çıkar.** `export.outputDir` şu an `game.json` içinde mutlak yol; `Nebula.local.props` ya da kullanıcı ayarına taşınır.

## Fizik: nerede tam, nerede yaklaşık

Kural zaten doğru: her yöntemin kaynağı `MatematikselModeller.md` içinde, yaklaşıklar işaretli. Eklenecek tek şart, her yaklaşığın yanında ölçülmüş hatasının da yazması.

Üç görev için öncelik sırasıyla:

| Konu | Bugün | Hedef | Kabul ölçütü (öneri) |
| --- | --- | --- | --- |
| Ay ve gezegen konumu | Düşük duyarlıklı formül; 27,32 günde %2,3 sapma, ölçüt %0,5 | Görev tarihleri için JPL DE440 kesiti | Ay konumu JPL Horizons'tan en çok 1 km farklı |
| Dünya kütleçekimi | Nokta kütle | J2, isteğe bağlı J3–J4 | ISS düğüm kayması ≈ −5°/gün, analitik değerle %1 içinde |
| Uzun süzülüşte zaman hızlandırma | Yamalı Kepler rayı, üçüncü cisim ihmal | Uyarlamalı adımlı N-cisim kademesi | 1× benzetimle aynı yol, 24 saatte en çok 100 m fark |
| Kapsül aerodinamiği | Sabit C_D, kaldırma yok | Mach ve hücum açısına bağlı C_L, C_D, C_m tablosu | Yayımlanmış Orion L/D eğrisiyle uyum |
| Paraşüt | Yok | Kademeli açılma, sarkaç hareketi | Son iniş hızı ve açılma sırası NASA zamanlarıyla uyumlu |
| Ay kütleçekimi | Nokta kütle | GRAIL modelinin düşük dereceli terimleri | Apollo 17 yörünge değişimi; ölçüt P6'da belirlenir |

- **J2, Crew-1'den önce gelmeli.** 27 saatlik yaklaşmada ISS'nin yörünge düzlemi yaklaşık 5,6° döner. J2 olmadan tarihî buluşma tutmaz.
- **Uçuş verisi yalnız sınavdır.** Rota fizikle yürür. NASA'nın Artemis II yörünge verisi yalnız başlangıç durumu ve karşılaştırma için kullanılır.
- **Eksik test:** Okunan Artemis testlerinde uçuş CSV'siyle karşılaştırma görülmedi. İlk iş, itkisiz yaylarda sapmayı ölçmek; sınır ölçümden sonra sabitlenir.
- **İki kip kalır:** "Fizik" kipi kesin, "Oyun" kipi yaklaşık. Görev bölümleri her zaman fizik kipinde çalışır.

## Varlıklar ve editör

Editörün hedefi: kod yazmadan yeni bir araç kurup sahneye koymak ve oynatmak. Bunun önündeki asıl engel nesne modeli; `.nobject` bugün tek bir varlık taşıyor.

### Üç katmanlı varlık modeli

1. **3B model** (`.glb`): yalnız görünüm. Kaynak, lisans ve ölçek bilgisi yanında durur.
2. **Nesne** (`.nobject` sürüm 2): birden çok parça, hiyerarşi, çarpıştırıcı, kütle ve malzeme.
3. **Araç**: nesne + katlar, motorlar, RCS, kenetlenme kapıları, aerodinamik tablo, kokpit. SLS, Falcon 9 ve Saturn V aynı biçimle tanımlanır.

Sahne nesnenin kopyasını değil başvurusunu ve yalnız değişen değerlerini tutar. Böylece Orion bir yerde düzeltilince beş bölümde de düzelir. Her varlığın kalıcı kimliği olur; dosya taşınınca bağ kopmaz.

### Editörde eklenecekler, öncelik sırasıyla

1. Proje yöneticisi: yeni proje, proje aç, son projeler, şablonlar (boş, uzay görevi, fizik oyunu).
2. "Visual Studio'da aç" ve "VS projesi olarak ver" komutları.
3. Araç düzenleyici: katlar, itki yönleri ve kapılar 3B görünümde; Δv, kütle ve itki/ağırlık anında görünür.
4. Görev düzenleyici: `mission.json` olayları zaman çizelgesinde. Şemadaki "tam 6 bölüm" ve "yalnız veri" kısıtları kalkar.
5. Yörünge aracı: başlangıç durumunu yörünge öğeleriyle girme, rotayı sahnede önizleme.
6. Yayın öncesi denetim: eksik dosya, boş sahne, lisanssız model ve kırık başvuru listesi.

## Görev simülasyonları

Her görev motora kalıcı bir yetenek bırakır; sıra bu yeteneklere göre seçildi.

| Görev | Oynanışın özü | Motora kalan | Doğrulama kaynağı |
| --- | --- | --- | --- |
| Artemis II | Kalkış, TLI, Ay geçişi, giriş ve denize iniş | Giriş güdümü, kapsül aerodinamiği, paraşüt, suya temas | [Yeniden kurulmuş uçuş yörüngesi, NAIF](https://naif.jpl.nasa.gov/pub/naif/ARTEMIS/kernels/spk/aareadme.txt); [NASA IAC-26 raporu](https://ntrs.nasa.gov/api/citations/20260008921/downloads/IAC-26-111000.pdf) |
| Crew-1 | 27 saatlik ISS yaklaşması ve kenetlenme | J2, fazlama planı, yaklaşma koridoru, uzun görevde zaman yönetimi | NASA zaman çizelgeleri. Dragon yörünge verisi depoda yok; tarihî ISS yörünge öğeleri bulunmalı |
| Apollo 17 | LM çıkarma, Taurus-Littrow inişi, Ay'dan kalkış ve buluşma | Motorlu iniş güdümü, Ay kütleçekimi, araçlar arası geçiş, yüzey yürüyüşü | NASA Apollo 17 kronolojisi. Kesintisiz yörünge verisi yok |

### Artemis II bölüm 6

1. Kapsül, girişe −6,0° ve 11,0 km/s ile başlar; bu durum bölüm 5'ten aktarılır.
2. Kaldırma vektörü yatışla yönetilir. Oyuncu elle ya da güdümle iner.
3. Isı akısı, g yükü ve iletişim kesintisi göstergeye yansır; aşırı g ya da ısı görevi bitirir.
4. Yavaşlatıcı, kılavuz ve ana paraşütler sırayla açılır; suya inişle biter.
5. Puanın ölçütü gerçek uçuştur: Orion hedefe 2,9 mil uzağa indi. Giriş açısı NASA'ca açıklanmadığından −6,0° tasarım değeri olarak işaretli kalır.

### Oyun deneyimi, üç görevde ortak

- **Üç zorluk:** İzleyici (tam otonom), Pilot (yardımlı), Komutan (elle, sınırlı yakıt ve veri).
- **Bölüm sonu özeti:** oyuncunun Δv, zaman ve konum değerleri gerçek uçuşla yan yana.
- **Arıza senaryoları:** itici kaybı, eksik yanma, tek paraşüt. Aynı fizik üzerinde çalışır; hepsi "kurgu" etiketi taşır.
- **Bekleme yok:** uzun süzülüş, bir sonraki karara kadar otomatik hızlanır ve öncesinde durur.
- **Kaynak görünür:** her olayın NASA kaynağı oyun içinden açılabilir. Tahmini değerler ayrı işaretlenir.

## Yol haritası

Önce proje formatı, sonra yeni içerik: her yeni bölüm eski düzende yazılırsa sonradan taşınması gerekir. Aşama adları `Roadmap.md` ile karışmasın diye P0–P7 kullanıldı. Ekip ve haftalık süre bilinmediği için tarih verilmedi.

| Aşama | İş | Bitti sayılır |
| --- | --- | --- |
| P0 Onarım | Dışa aktarmada boş sahne ve `Missions/` düzeltmesi, 17:56 olayı, tek çalışma kopyası | Bugünkü oyun dışa aktarılır, Visual Studio olmayan temiz bir Windows'ta açılır; `NebulaTests all` geçer |
| P1 SDK ve proje | NebulaPlayerLib, SDK paketi, proje şablonu, Scripts.vcxproj, proje yöneticisi | Yalnız Visual Studio kurulu makinede, editör ve motor kaynağı olmadan proje derlenir ve F5 ile oynanır |
| P2 İçerik ayrımı | Görevler `TarihiGorevler`, ISS Muhafızı ayrı projeye; sahne üreticileri editörden çıkar | Motor ve editör kaynağında "Artemis" geçmez; iki oyun aynı SDK ile derlenir |
| P3 Fizik duyarlığı | DE440 kesiti, J2, N-cisim hızlandırma, uçuş verisi testi | Fizik tablosundaki ilk üç satırın ölçütü sağlanır; Artemis II sapması ölçülüp yazılır |
| P4 Artemis II tamam | Bölüm 6, zorluk seviyeleri, bölüm sonu karşılaştırması | Altı bölüm art arda, durum aktarımıyla biter; otonom pilot hepsini başsız kipte kazanır |
| P5 Araç modeli ve Crew-1 | `.nobject` 2, araç ve görev düzenleyici, Crew-1 bölümleri | Falcon 9 ve Dragon motor kodu yazılmadan editörde kurulur; kenetlenme elle ve otonom tamamlanır |
| P6 Apollo 17 | İniş güdümü, Ay kütleçekimi, LM/CSM geçişi, yüzey bölümü | İniş, kalkış ve buluşma tek oturumda oynanır |
| P7 Prodüksiyon | Ses, performans, kurulum paketi, çökme raporu, belge ve örnek projeler | GTX 770'te 1080p çözünürlükte 60 kare/sn (öneri); dışarıdan biri belgeyle bir günde küçük oyun yapar |

P2 ile P3 aynı anda yürüyebilir. P1 bitmeden yeni görev sahnesi eklenmez.

**Durum (23 Aralık 2026):**

- **P0:** derleme ve testler tamam. Açık kalan: GTX 770 kare hızı ölçümü, `koyuyesil` altındaki kopyanın arşivlenmesi.
- **P1:** kod ve otomatik testler tamam (`project`, `projectbuild`, `exportgame`; ayrıntı `Architecture.md` §21b). Açık kalan:
  Visual Studio'su olan başka bir makinede deneme, sahne kurucu aracı (SceneBuilder) şablonu.
- **P3:** motor tarafı tamam. Ölçülen: Ay konumu Horizons'tan en çok 3,2 m (ölçüt 1 km); ISS düğüm kayması −4,95°/gün, analitikten
  %0,07 (ölçüt %1); hızlandırma 24 saatte 2,7 m (ölçüt 100 m); Artemis II'nin itkisiz yaylarında 24 saatte 4,5–14 km. DE440 ve J2
  sahne ayarıdır. Artemis II'nin beş bölümü bu modele geçti; ISS savunması eski modelde kaldı.
- **P2:** motor, çalışma zamanı, oynatıcı ve SDK kaynağında görev adı kalmadı (`layers` testi). Düzenleyicide
  sahne üreten kod da kalmadı: sahneler proje dosyasıdır ve derlemede çıktı klasörüne verilir (CLAUDE.md, "İçerik"). Altı eski
  bölüm (Ay'a iniş, Orion üçlüsü, ISS ↔ Ay) ile fizik, oyun ve betik örnek sahneleri kullanıcı kararıyla kaldırıldı. Oyun motordan ayrıldı: `example/AyGorevi`, kurulu SDK ile
  derlenir (motorun Release derlemesi kurar). Açık kalan:
  `TarihiGorevler` ve ISS Muhafızı'nın ayrı projelere bölünmesi.

### Her özellik için geçiş kapısı

1. Motorda durur, API'si göreve özgü ad taşımaz.
2. Editörden kullanılabilir ya da neden kullanılamadığı yazılıdır.
3. Testi ve `MatematikselModeller.md` satırı vardır.
4. Görev dışındaki küçük bir örnek sahnede de çalışır.

### Her aşamanın sonunda blog yazısı

Aşama raporu ve kaynak listesi `extras/docs/publish/article/` altında `.md` makale olarak yazılır, `extras/tools/article_yayinla.py` ile siteye taslak gönderilir ve onaydan sonra yayımlanır. Her kaynağın yanında ne için kullanıldığı yazar; varsayımlar ayrı listelenir.

## Riskler ve kararlar

| Risk | Karşılık |
| --- | --- |
| İçerik motordan hızlı büyür, ayrım yeniden bozulur | P1 önce biter; P2'deki "Artemis geçmez" denetimi teste eklenir |
| SDK sürümü değişince eski projeler kırılır | Sürüm numarası, sahne dosyasında yükseltme adımı, değişiklik günlüğü |
| Crew-1 ve Apollo 17 için yörünge verisi eksik | Olay zamanlarına göre hedeflenir, "yeniden kurulum" etiketi taşır |
| Model ve marka hakları (NASA, SpaceX logoları) | Her modelin lisansı kaydedilir; yayın öncesi denetim eksikse durdurur |
| Göz parlaması efekti kareyi ~410 ms'ye çıkarıyor | P7'ye kadar varsayılan kapalı; FFT çözümü sonra |

Verilen kararlar (22 Aralık 2026):

- [x] Görevler Crew-1 ve Apollo 17; ilk iş proje formatı ve SDK.
- [x] Tek çalışma kopyası `repos/NebulaGraphicLib`; `koyuyesil` altındaki arşivlenir.
- [x] SDK yalnız x64; 32 bit (Win32) derlemeleri kaldırılır.
- [x] Varsayılan kurulu SDK; gömülü kopya yalnız "VS projesi olarak ver" ile.
- [x] En düşük donanım GTX 770. Direct3D 11 yolu korunur, görüntü bütçesi 2 GB ekran kartı belleğine göre ayarlanır; kare hızı P0'da ölçülür.

## Kaynaklar

- Depo: `CLAUDE.md`, `extras/docs/Architecture.md`, `extras/docs/Roadmap.md`, `extras/docs/MatematikselModeller.md`, `game.json`, `Missions/`, `GameExporter.cpp`, `ScriptCompiler.cpp`, proje dosyaları
- [NAIF, Artemis II yörünge dosyaları](https://naif.jpl.nasa.gov/pub/naif/ARTEMIS/kernels/spk/aareadme.txt)
- [NASA IAC-26-111000, Artemis II'den dersler](https://ntrs.nasa.gov/api/citations/20260008921/downloads/IAC-26-111000.pdf)
- [NASA, Artemis II takip sayfası ve yörünge verisi](https://www.nasa.gov/missions/artemis/artemis-2/track-nasas-artemis-ii-mission-in-real-time)
- [Wikipedia, Artemis II uçuş çizelgesi](https://en.wikipedia.org/wiki/Artemis_II)
- Bölüm 6 için okunacak, henüz yalnız arama sonucunda görülen: [Orion giriş aerodinamiği ve L/D](https://ntrs.nasa.gov/api/citations/20160011319/downloads/20160011319.pdf), [Orion paraşüt bırakma ölçütü](https://ntrs.nasa.gov/api/citations/20140006468/downloads/20140006468.pdf)

ISS düğüm kayması, 420 km ve 51,6° için birinci derece J2 formülüyle hesaplandı.
