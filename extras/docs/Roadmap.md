# NebulaGraphicLib — Yol Haritası

Son güncelleme: 2026-12-17. Mimari ayrıntılar: [Architecture.md](Architecture.md) §21–§26.
Çalışma kuralları: depo kökündeki `CLAUDE.md` (ders kitabı yöntemleri, yeniden kullanılabilirlik, CPU/GPU, otonomi).

Her aşamanın sonunda şunlar yapılır:
- Release ve Debug x64 derlemeleri uyarısız geçer.
- Konsol testleri geçer (`test_ay` düzeni: analitik ya da bağımsız Python ön hesabıyla karşılaştırma).
- Görsel değişiklikler, kullanıcının izniyle ekran görüntüsü alınarak doğrulanır.
- Kullanıcı istemedikçe commit atılmaz.

---

## Tamamlananlar (özet)

| Konu | Durum |
|---|---|
| Katmanlı mimari: NebulaEngine (lib) / NebulaEditor / NebulaPlayer | bitti |
| game.json, oyuncu programı, tek tıkla exe dışa aktarma, ImGui başlangıç menüsü | bitti |
| Girdi (klavye/fare/XInput), tetik, raycast, betik API v4, Ay Görevi | bitti |
| Gerçek ölçekte Ay: kütleçekim, efemerisle Güneş/Dünya/gezegenler, gelgit çerçevesi, HUD ▼ işaretleri, gök haritası (M) | bitti |
| Kameraya göreli çizim (double konumlar), kilitli kamera takibi: 1000 km'de titreme giderildi | bitti |
| Çoklu izdüşüm kesitleri (Cozzi & Ring §6.4), görüş derinliğiyle kesit seçimi | bitti |
| NASA LOLA topoğrafyası + LROC rengi, bütün Ay öbekli LOD ile (`planet:Ay`), iniş yeri 67° G 44,5° B | bitti |

---

## Aşama 0: Kurallar ve belgeler (bu adım)
- `CLAUDE.md`'ye yeni kurallar: yeniden kullanılabilirlik, CPU/GPU hesaplama yolu, otonomi uyumu.
- `Architecture.md`'ye uzay uçuşu, otonomi ve gezegen çizimi mimarisi (§21–§26).
- Bu yol haritası.

## Aşama 1: Öbek başına normal haritası — bitti (2026-12-13)
**Sorun:** 5 km yükseklikte aydınlık-karanlık sınırında beyaz pikseller ve krater sırtlarında testere dişi gölgelenme. Sebebi, pikselden küçük kalan sentetik kraterlerin köşe normalleriyle örneklenmesi (örtüşme).

**Yöntem:** Her LOD öbeği için, öbeğin ızgarasından daha ince çözünürlükte bir nesne uzayı normal haritası üretilir.
- Mip zinciri kurulur (Cozzi & Ring böl. 12–13).
- Uzaktan bakıldığında mip filtrelemesi küçük ayrıntıyı ortalar; ayrıntı kendiliğinden kaybolur, örtüşme olmaz.
- Normal uzunluğundaki kısalma, Toksvig 2005 ("Mipmapping Normal Maps") düzeltmesiyle pürüzlülüğe çevrilir. Böylece filtrelenmiş yüzeyde parlama olmaz.

**İşler:**
- PBR gölgelendiricisine "nesne uzayı normal haritası" yolu eklenir (iki API).
- PlanetRenderer'da normal haritası arka iş parçacığında üretilir, GPU'ya ana iş parçacığında yüklenir.

**Kabul ölçütleri:**
- 5 km'den çekilen görüntüde aydınlık-karanlık sınırındaki izole parlak piksel sayısı ≈ 0.
- Yakın görünümde krater ayrıntısı korunur.

**Sonuç:**
- 128² RGBA16F öbek haritası; her teksel 2×2 alt örneğin ortalamasıdır. Bölünme ölçütü: teksel ekranda en çok 1,5 piksel.
- 5 km görüntüsünde arazideki izole parlak piksel sayısı 2 (önce krater sırtlarında yaygındı).
- Öbek kurma süresi tek çekirdekte 30–45 ms (önce 1 ms); arka iş parçacıklarında saniyede ~150–200 öbek.
- Testler: teksel değeri bağımsız hesapla 3e-8 içinde uyuşuyor, komşu öbek kenar tekselleri aynı. `FloatToHalf` 70 milyon değerde F16C ile bit bit aynı.
- Yan iyileştirme: `Texture` artık piksellerin CPU kopyasını tutmuyor (8k renk haritasında ~128 MB RAM kazancı).

## Aşama 2: LOD geçişleri — geomorphing (kullanıcı seçimi: "katmanlı geçiş" = c) — bitti (2026-12-13)
**Yöntem:** Ulrich 2002 §5 ve Cozzi & Ring böl. 14.
- Öbeğin her köşesi, ebeveyn öbekteki karşılık konumuna doğru bir "morph" farkı taşır.
- Köşe gölgelendiricisi, ekran hatasına bağlı t ∈ [0, 1] katsayısıyla iki konum arasında ara değerler.
- Bölünme ve birleşme sıçramasız olur. Normal haritası da aynı t ile karıştırılır.

**Kabul ölçütleri:**
- Yaklaşırken ya da uzaklaşırken art arda iki kare arasında ekran uzayında sıçrama ≤ 1 piksel. Yeniden oynatılan kamera yolunda kare farkıyla ölçülür.

**Sonuç:**
- Köşe başına morph farkı: çift (i, j) köşede 0; tek köşede kendi kenarının ya da a–d köşegeninin ortası (ebeveynin üçgen yüzeyi).
  Etek köşeleri kenar köşesinin farkını taşır. Köşe 13 float: konum, normal, renk UV'si, normal haritası UV'si, morph.
- Öbek katsayısı m = clamp((d_ebeveyn − D_öbek) / (D_ebeveyn − D_öbek)). Bölünmenin olduğu uzaklıkta m = 1 (ebeveyn şekli),
  öbeğin kendi bölünme uzaklığında m = 0. Gölge geçişi de aynı morph'u uygular.
- Normal haritası, ebeveynin haritasıyla (çeyreğine düşen UV'den) aynı m ile karıştırılır; vMF pürüzlülüğü karışım sonrasında hesaplanır.
- Testler: m = 1'de öbek şekli ebeveyn yüzeyine 0,2 mm içinde oturuyor; çift köşe farkı 0; ebeveyn UV dönüşümü hatasız; MorphFactor sınırları.
- Kabul ölçütü ölçüm yöntemi değişti: kare farkı yerine geometrik testler (m = 1 sürekliliği) kullanıldı, çünkü inişte kare farkının çoğu
  kameranın gerçek hareketinden gelir. −78 m/s inişte 30 karede 8×8 blok farkı düzenli (en çok 52/255), sıçrama tepesi yok.
- Kurma sırası önceliklendirildi: öncelik = ebeveynin bölünme uzaklığı / uzaklığı, en çok (çekirdek − 1) eşzamanlı iş. Açılışta kameranın
  önündeki ayrıntı ~2 s'de tamam (önce ~4,5 s). Öbek normal haritası 16×16 teksel karolarla, karo başına krater süzgeciyle kuruluyor
  (kurma ~20 ms; sonuç değişmedi).
- Yan düzeltme: uzak izdüşüm kesitlerinin örtüşmesi %0,1'den %2'ye çıkarıldı. Kesit sınırında gök görünen tek piksellik delikler
  30 karede 316'dan 4'e indi (geomorph'tan bağımsız; morph kapalıyken de vardı).
- Geliştirici modunda FPS altında LOD sayaçları (öbek, çizilen, bekleyen, kurulan).

**İzleyen iş (sonraya):** Öbek normal haritasının GPU compute ile üretilmesi (kurma süresinin asıl çözümü). Aynı CPU yoluyla
karşılaştırma testi yapılır.

## Aşama 3: Fizik hesaplama arka ucu (CPU / GPU seçimli) — bitti (2026-12-13)
Sahne ayarına `gravityBackend = Cpu | Gpu` eklenir. Yalnızca önerilen hesaplar çift yollu yazılır:

| Hesap | CPU | GPU |
|---|---|---|
| N-cisim kütleçekim ivmesi (adım) | ✔ | ✔ |
| Toplu rota yayılımı (çok sayıda ileri benzetim) | ✔ | ✔ |
| Lambert / hedefleme | ✔ | — |
| Kepler rayları | ✔ | — |
| Çarpışma / arazi | ✔ | — |

**Duyarlık:**
- GPU yolu çift duyarlıklı (fp64) gölgelendirici ister (D3D11 `DoublePrecisionFloatShaderOps`, GL 4.0+).
- Desteklenmiyorsa seçenek devre dışı kalır. Sessiz float yaklaşımı yapılmaz; gerekirse kullanıcıya sorulur.

**Belirlenimcilik:** Sabit adım ve sabit toplama sırası kullanılır; aynı girdiler aynı sonucu verir.

**Kabul ölçütleri:**
- CPU ve GPU sonuçları 1 gün boyunca benzetilen Dünya–Ay–araç sisteminde ≤ 1e-9 göreli farkla örtüşür.
- Aynı tohum ve girdilerle iki çalıştırmanın sonucu bit bit aynıdır.

**Sonuç:**
- `Engine/Physics/NBodyGravity`: `IGravityAccelerator` (tek ivme hesabı) ve `IBatchPropagator` (kısıtlı N-cisim: kütlesiz araçlar,
  kütleli cisimlerin ortak konum tablosu, hız-Verlet). CPU yolu grafikten bağımsız; GPU yolu `Engine/Simulation/GpuGravity`.
- `PhysicsWorld` karşılıklı çekimi bu arayüzle hesaplıyor; serbest düşen çerçevenin a_ref'i de aynı sonuçtan geliyor.
  Sahne ayarı `gravityBackend cpu|gpu` (Ortam paneli), etkin yol Fizik panelinde görünür. Cihaz fp64 desteklemiyorsa CPU.
- D3D11 SM5'te fp64 karekök/bölme yok: 1/√x float tahmininden 3 Newton–Raphson yinelemesiyle çift duyarlığa çıkarılıyor
  (Muller ve ark. 2010 §5.3); GLSL aynı yinelemeyi kullanıyor. Yaklaşık yöntem değil: tek ivmede CPU'ya göre en çok 5,8e-16.
- Ölçüm (Intel HD 530, D3D11 ve GL 4.6; test_gravity):

| Test | D3D11 | OpenGL | Sınır |
|---|---|---|---|
| Tek ivme, 300 cisim, 10³–10¹² m | 5,8e-16 | 5,8e-16 | 1e-13 |
| 1 gün Dünya–Ay–Güneş–araç (100 km), araç | 1,4e-12 | aynı mertebe | 1e-9 |
| Toplu yayılım, 512 araç × 8640 adım, son konum ve 144 örnek | 6,2e-12 | aynı mertebe | 1e-9 |
| GPU iki çalıştırma | bit bit aynı | bit bit aynı | — |
| PhysicsWorld (Ay iniş sahnesi, 480 adım) | 1,3e-18 m | 5,8e-19 m | 1e-6 m |

- Ölçüm çerçevesi: Ay'ın başlangıç dinlenme çerçevesi (Galilei dönüşümü, eylemsiz). Güneş merkezli koordinatta 1 AU'da ulp ~3e-5 m;
  orada CPU'nun kendisi de başlangıcı 1 ulp oynatınca 1 günde 4,4e-9 sapıyor (CPU/GPU farkı 5e-8). Ay yörüngesi rotaları bu yüzden
  Ay'a yakın orijinli çerçevede yürütülmeli (Aşama 4 ve 7 için not).
- Süre: toplu yayılımda GPU 0,06 s, CPU 0,22 s (512 araç). Adım başına tek ivme hesabında GPU, eşzamanlı gönderme/okuma yüzünden
  az cisimde yavaş (8640 adım 2,4 s); bu yol çok cisim ve doğrulama içindir.

## Aşama 4: Gerçek Dünya–Ay sistemi ve zaman hızlandırma
**Eylemsiz çerçeve:**
- Ay, efemeristen alınan başlangıç durumuyla Dünya etrafında dinamik olarak dolanır.
- Ay kendi ekseninde de döner (IAU W hızı, eş zamanlı dönme): yüzeydeki pist Ay'la birlikte hareket eder.
- Döner çarpıştırıcının temas kinematiği eklenir: yüzey hızı ω × r (Ay'da ~4,6 m/s).
- Güneş gelgiti korunur.

**Zaman hızlandırma** (motor kütüphanesinde `TimeWarp`):
- Fiziksel kademeler 1×–100×: sabit adım korunur, kare başına daha çok adım atılır.
- Ray kademeleri 1000×–100 000×: itki yoksa ve yüzeyden yeterince uzaktaysa yörünge, Kepler evrensel değişkenleriyle çözülür (Curtis böl. 3.7).
- Geçiş kuralları: itki ya da atmosfer olunca ray kademesinden çıkılır; yüzeye yakın sınırlar uygulanır; bir etki alanına (SOI) girerken kademe düşürülür.
- Kademe HUD'da gösterilir; tuşlar `,` ve `.`.

**Kabul ölçütleri:**
- Ay'ın 27,32 günlük yörünge sonrası konumu efemeristen ≤ %0,5 sapar (düşük duyarlıklı efemeris sınırı).
- Ray kademesi ile fiziksel integrasyon iki saat sonra ≤ 1 m farklıdır (itkisiz).

**Uygulanan yol (4a, bitti):** Kullanıcı kararıyla sahne eylemsiz değil, Ay'a bağlı ve Ay'la birlikte dönen gök çerçevesidir.
Gök (Güneş, Dünya, gezegenler, yıldızlar) JPL/IAU modellerine göre tarihle hareket eder; Ay'ın dönüşü dinamik cisimlere
Coriolis, merkezkaç ve Euler ivmesi olarak girer. Bu yolla yüzey eylemsiz çerçevede ω × r hızıyla zaten hareket eder; döner
çarpıştırıcı kinematiği gerekmez. ISS Dünya yörüngesinde (420 km, 51,6°, Kepler), Orion (Artemis) 100 km Ay yörüngesinde
(dinamik). GM değerleri JPL DE440'a güncellendi.

**Sonuçlar (4a):**

| Ölçüm | Sonuç | Sınır |
|---|---|---|
| Kepler rayı − hız-Verlet (h = 1/240 s), 2 saat, e = 0 ve 0,3 | 5,0·10⁻⁵ m, 5,2·10⁻⁵ m | 1 m |
| Kepler ileri + geri 2 saat | 1·10⁻⁸ m | 1·10⁻⁶ m |
| Kepler 30 gün, özgül enerji | 3,5·10⁻¹⁵ bağıl | 1·10⁻¹² |
| |ω| (merkezi fark, IAU tam model) / seküler Ẇ | 5,7·10⁻⁵ bağıl fark | 2·10⁻³ |
| ω yönü − Ay dönme kutbu | 0,014° | 0,1° |
| Dönen çerçevede 100 km yörünge, 2 saat − dönen eksenlerde Kepler | 3,2 mm (dönüş ihmal edilse 17,5 km) | 1 m |
| Ay sahnesi, Orion 10 dk (85 cisim, gelgit + dönen çerçeve) | irtifa 99,999–100,000 km | ±1 km |
| Güneş'in gökteki hareketi, 1 saat | 0,508° | ~0,5° |
| Ay yörüngesi N-cisim (Güneş–Dünya–Ay) − efemeris | 1 gün 27 km; 7 gün 1325 km; 27,32 gün 9262 km (%2,3) | %0,5 |

27,32 günlük ölçüt **karşılanamadı**. Fark zamanla karesel büyüyor (yörünge boyunca kayma): başlangıç hızı düşük duyarlıklı
Ay formülünün (boylam ~0,3°) sonlu farkından alındığından birkaç m/s hatalı. Fizik bu ölçütle değil, analitik çözümlerle
doğrulandı (yukarıdaki satırlar). Ölçütün anlamlı olması için başlangıç durumu ve karşılaştırma JPL Horizons vektörleriyle
yapılmalı (çevrim dışı dosya; ileride `Ephemeris` için isteğe bağlı kaynak).

**4b (bitti): `TimeWarp`** (`Engine/Physics/TimeWarp`). Kademeler 1, 2, 5, 10, 50, 100 (fiziksel) ve 1000, 10 000, 100 000 (ray).
Ray kademesi itkisiz araçları gravityFrame cismi etrafında Kepler yörüngesiyle ilerletir. Dönen gök çerçevesinde durum IAU dönme
modelinin tam dönüşümüyle eylemsiz eksenlere çevrilir. Yüzeyde duran araç yerinde kalır. Ray süresince üçüncü cisim gelgiti
ihmal edilir: bu yaklaşık yöntemdir, HUD'da "ray: Kepler, yaklaşık" yazar. Kurallar: itki, düzgün alan, hava direnci,
yeriberisi arazi üst sınırı + 10 km'nin altında kalan uçuştaki araç ya da etki alanını (Laplace) aşan yörünge ray kademesini
reddeder veya kapatır; bu durumda kademe 100×'e iner ve nedeni HUD'da yazar. Fiziksel kademede kare başına 40 ms hesap
bütçesi vardır; aşılırsa gerçekleşen hız ayrıca gösterilir, yörünge değişmez. Tuşlar `,` ve `.`; klavye düzenindeki karakterle
eşlenir, TR-Q'da da çalışır.

| Ölçüm (4b) | Sonuç | Sınır |
|---|---|---|
| Ray (1000×, 72 kare) − hız-Verlet, dönen çerçevede 100 km yörünge, 2 saat | 4,0 mm; hız 4,5·10⁻⁶ m/s | 1 m |
| Fiziksel 100×, 60 kare − 1×'te aynı 24 000 adım | bit bit aynı | — |
| 5 km yörünge / SOI'yi aşan yörünge / itki | reddedildi, nedeni doğru | — |
| Rayda itki başlayınca | 100×'e iniş, neden bildirildi | — |
| Yüzeyde duran araç, 100 000× ile 100 000 s | konum değişmedi (0 m) | 0 |

Not: Betik ve yapay zekâ erişimi (zaman hızlandırma eylemi) Aşama 5'teki `ControlChannel` ile eklenecek.

## Ara adım 4c (kullanıcı isteği, Aşama 5'ten önce): hedefe kilitlenme, otomatik yönelim, rota, yeni bölümler — bitti (2026-12-14)
Aşama 6, 7 ve 9'un bir kısmı öne alındı. Eksikler Aşama 7'de yeniden düzenlenecek.

- [x] **Hedef seçimi** (`Engine/Vehicle/PilotAssist`): Tab / Shift+Tab ile işaretli nesneler arasında uzaklık sırasıyla geçiş
  (Orion, ISS, pist…). HUD'da hedef çerçevesi, uzaklık, göreli hız, en yakın geçiş.
- [x] **Otomatik yönelim:** T SAS; 1 ileri, 2 geri, 3/4 normal/karşı normal, 5/6 radyal dış/iç, 7/8 hedefe/hedeften,
  9 göreli hızı sıfırla, 0 manevra yönü. Özeksenli, hız sınırlı denetim (Wie §7.3). 150° dönüş 11,9 s'de oturur.
  Elle dönme girdisi o eksende önceliklidir.
- [x] **Orion'a gidiş rotası:** Lambert (Curtis Alg. 5.2) ile aktarım planı (P); rota çizgisi ve varış işareti; manevra
  yönü ve kalan Δv. Gerçek sahnede (gelgit dahil, 85 cisim) plan Orion'a 0,1 m geçiş verdi (Δv1 0,236 m/s, 6997 s).
- [x] **Bölümler** (aynı oyun, `game.json`): Ay'a iniş, Ay'dan Orion'a (LM kalkış katı, pistten), Orion'la buluşma
  (100 km, 5 km geriden), Orion'dan Ay'a (Apollo LM, yörüngeden pistin üzerine).
- [x] Betik API v5: hedef, yönelim kipi, yönelim denetimi, yörünge/göreli/plan durumu, çift duyarlık konum.
- [x] Fizik düzeltmesi: arazide tepe noktası temas toleransı içinde kalan sıçrama olay olarak bulunur ve kalıcı temasa
  bağlanır (önceden pistte duran araç adım başına ~10 µm gömülüyordu).
- [x] **Orion → ISS ve ISS → Orion** (karar: ICPS benzeri ek itki katı; 55 t yakıt, oyun varsayımı) — bitti (2026-12-14):
  - [x] Gök çerçevesi Dünya ya da Ay merkezli; dönen ya da dönmeyen eksenler (`frameBody`, `frameRotating`).
  - [x] Çekici listesi ve etki alanı (Laplace); ray kipinde yamalı konikler (yaklaşık yöntem, Curtis §8.5).
  - [x] Yörünge özeti baskın cisme göre (ad, eğim).
  - [x] Dünya merkezli aktarım sahnesi (hazır sahne).
  - [x] İki görev betiği (kat ayırma), testler (`NebulaTests iss`, uçtan uca) ve bölümler (`IssdenAya`, `AydanIss`). *(Bölümler ve testleri 2026-12-23'te kaldırıldı.)*
  - [x] Dünya yüzeyi Ay'la aynı altyapıda: `planet:` öbekli LOD, Blue Marble NG rengi, WGS 84 + GEBCO yüksekliği
    (`CelestialBodies`, `example/AyGorevi/Tools/prepare_earth_maps.py`); dönen cisim arazisi (`CraterTerrain::SetOrientation`).
- [x] **Ay'ın yüksekten kaybolması düzeltildi:** Gezegen öbeklerinin ufuk ayıklaması yalnız köşe noktalarını sınıyordu. 100 km'de
  kök öbeklerin köşeleri ufkun arkasında kalırken aracın altındaki iç bölge görünürdü; öbek atılıyor, Ay çizilmiyordu.
  Artık önce sınır küresinin tamamı ufuk düzleminin arkasında mı diye bakılıyor (Cozzi & Ring §12.4.3).
- [x] **İz (gidilen rota) ve yörünge çizgileri:** aşağıdaki "İz ve dönen çerçeve" bölümüne bakın.

- [x] **Otonom yaklaşma ve kenetlenme (O tuşu; betik API'si de var):** Evreler CW aktarımı → kayma eğimi → son yaklaşma.
  Model ile fiziğin uyuşması ölçüldü:
  - Açık döngü CW, 5 km'de 1500 s sonra gerçek N-cisim fiziğinden 12 m sapıyor. Türetilmiş ikinci derece sınırı
    `½·3n²(|δr|²/r)t²` 48 m.
  - Kapalı döngü (gerçek sahne, 5 km geriden): bekleme noktası ıskası 0,29 m. Temasta kapanma hızı 0,088 m/s, yanal sapma
    0,000 m. Toplam Δv 6,55 m/s, süre 2505 s.
- [x] **Yeni HUD:**
  - Seyir küresi (jiroskop), irtifa ve dikey hız bantları, dönme hızı çubukları.
  - Hedefe göre konum (üstte/altta, ileride/geride, normal).
  - LVLH yan ve üst görünüm: itkisiz CW öngörüsü (sapma rotası), otopilot planı, koridor.
  - Yörünge eşleştirme tablosu ve kenetlenme göstergesi.
  - Gök cismi irtifası ve her cismin ufuk çemberi.
  - 3B'de LVLH basamak çizgileri.
- [x] Kullanıcı istekleri: rota tüneli (`RouteTube`, Aşama 8 öne alındı), araç içi görünüm (`cockpit`), RCS iticileri ve
  alevleri (`thrusters`), SAS RCS darbelerinin PWPF ile modülasyonu (`pwpf`). ISS yörünge koridoru (`OrbitLineComponent::tunnelHalfWidth`).
- [ ] HUD'daki yanlış simgelerin ayrıntısı kullanıcıdan bekleniyor.

### İz ve dönen çerçeve (matematik)
- **Saklama:** İz noktaları referans cisme göre tutulur: `p = r − r_ref`. Çizimde referansın güncel konumu eklenir. Gök
  çerçevesi cisme bağlı dönüyorsa sahne koordinatı zaten cismin gövde çerçevesidir: `r_B(t) = R(t) (r_I(t) − r_C(t))`.
  Burada `R(t)` eylemsizden gövdeye dönüşümdür (IAU dönme modeli).
- **Dönen cisimde uzayan iz:** Eylemsiz uzayda kapalı bir yörünge gövde çerçevesinde kapanmaz. Her turda düğüm, cismin
  dönmesi kadar geri kayar: `Δλ = −ω T`. Ay için `ω = 2π / 27,32 gün`. 100 km'lik yörüngede `T ≈ 118 dk`, tur başına kayma
  `≈ 1,08°` (yüzeyde ≈ 33 km; yörünge yarıçapında `r·ω·T ≈ 39 km`). Bu yüzden iz her turda yana kayarak uzar; bir yıldız ayında
  (27,3 gün, ≈ 333 tur) bütün küreyi tarar.
  - Test: 3 tur sonunda baş ile ilk nokta arası `r·ω·3T`: ölçülen 118 356 m, beklenen 118 382 m.
- **Eğrilik uyarlamalı örnekleme (Opheim 1982; Reumann–Witkam 1974):** Son tutulan nokta A, yeni nokta P. Arada atlanan
  noktalardan biri A–P parçasına ε'dan uzaksa bir önceki nokta tutulur. Göreli tolerans: `ε = k·|p|`.
  - Dairesel yörüngede yay sapması `s = r(1 − cos(θ/2)) ≈ rθ²/8`. Bu yüzden nokta aralığı `θ = √(8k)` ve tur başına
    `N = 2π/√(8k)` nokta. `k = 5·10⁻⁶` için N ≈ 993 (ölçülen 998). Sapma ≤ ε (ölçülen 9,18 m, ε = 9,69 m).
  - Düz kesimler (iniş, radyal düşüş) tek parça kalır; son tutulan noktadan araca kadar canlı bir parça çizilir.
  - Bellek: `maxPoints = 8000` ile Ay alçak yörüngesinde ≈ 8 tur (≈ 16 saat). Daha eskisi baştan atılır.
- **Yörünge çizgisi (anlık koni):** `OrbitLineComponent`, baskın çekiciye göre `r` ve eylemsiz `v = v_rel + ω × r`'den
  `h`, `e` ve `p = h²/μ` bulunur. Koni perifokal düzlemde örneklenir (Curtis §2.6, denklem 2.45 ve 3.13a):
  - Elipste eksantrik anomali eşit aralıklı (yeriberi yakınında sık).
  - Hiperbolde `ν∞ = acos(−1/e)` içinde ve etki alanı yarıçapına kadar.
  - İz yüzeye göre yolu, koni o anki eylemsiz yörüngeyi gösterir. İkisinin arasındaki açı tam olarak `Δλ` kaymasıdır.
- Aşama 7'ye kalanlar: çok turlu Lambert (Izzo), N-cisim atışıyla planın iyileştirilmesi, iniş güdümü (Klumpp),
  plan için zaman hızlandırmada otomatik durma.

## Ara adım (2026-12-17): toparlama — bitti
- Codex dalındaki (`codex/sas-pwpf`) ISS↔Ay tarih değişikliği geri alındı: RAAN seçimi o tarihe bağlı olduğundan görevler Δv
  bütçesini aşıyordu (`iss` testi). Mevcut bölümlere dokunulmaz; tarihî görevler ayrı bölümlerdir (Aşama 10).
- Uçuş verisinden (Artemis II SPK → CSV) hazır çizgi çizen `EphemerisPathComponent` kaldırıldı. Kural: oyundaki rota fizikle
  yürütülür; gerçek uçuş verisi yalnız başlangıç durumu ve testte karşılaştırma referansıdır. SPK çekirdekleri ve
  `example/AyGorevi/Tools/convert_artemis2_spk.py` kaynak olarak kalır.
- Editör varsayılan görünümü dokulu (PBR, "Gerçekçi"); derinlik sisi ve bloom kapalı. V ile tel kafes/katı kiplerine geçilir.

## Aşama 5: Kontrol ve otonomi arayüzü, yapay zekâ köprüsü
- **`ControlChannel`:** Araca giden tek eylem vektörü `VehicleCommand` (gaz, yönelim hızları ya da hedef yönelim, öteleme, araç değiştir…) ve gözlem `VehicleObservation`.
  - Kaynaklar: insan (girdi eşlemesi), kontrol betiği, otonom betik, dış yapay zekâ. Hepsi aynı yapıyı kullanır.
  - Araç başına bir etkin denetleyici vardır; insan her an devralabilir.
- Ay modülü betiğindeki kontrol ve otomatik pilot kodu motora taşınır (`VehicleController`, `Autopilot`). Betik yalnızca göreve özgü kuralları tutar.
- Betik API v6 (v5, 4c'deki pilot yardımcısıyla kullanıldı): `getObservation`, `setCommand`, `setController`. Pilot yardımcısı
  (hedef, yönelim kipi, plan) aynı eylem yapısına taşınır.
- **Yapay zekâ köprüsü (TCP, yerel):**
  - `NebulaPlayer --headless --ai-port 5555`.
  - Mesajlar: `spaces`, `reset(seed, senaryo)`, `step(eylem)` → (gözlem, ödül, terminated, truncated, info).
  - Eğitim için kilitli adım (lockstep), izleme için gerçek zamanlı kip.
- **Python tarafı:** `extras/tools/nebula_gym/`, Gymnasium uyumlu `NebulaEnv`. Ödül görev tanımından gelir (`Mission::Reward`).

- **Beceri katmanı ("ROS gibi, basit"; kullanıcı onayı 2026-12-17):** Her manuel manevra otonom da yapılabilir.
  - Düğümler (`AutonomyNode`): gözlemi okuyup `VehicleCommand` üretir. Sabit adımda, belirlenimci sırayla çalışır.
  - Konular (topic) yerine tek yönlü yayın: `VehicleObservation` → düğümler → seçici → `ControlChannel`. Ağ yok, süreç içi.
  - Beceriler: yönelim tut, itki yap (Δv vektörü), yörünge eşle, yaklaş, hizalan, kenetlen. Var olan rendezvous otopilotu
    ve `PilotAssist` ilk becerilere dönüşür. Görev betiği yalnız beceri sırasını ve kuralları verir.
  - İlk hedef: aracı (roket/itici takımı) istenen istasyon portuna otomatik kenetlemek.

**Kabul ölçütleri:**
- Rastgele eylemli 10 000 adımlık Gymnasium `check_env` testi geçer.
- Aynı kenetlenme insan girdisi, betik ve TCP'den gelen komutla aynı `VehicleCommand` dizisini üretir (kaydedilip karşılaştırılır).
- Python'dan yazılmış basit bir PD iniş denetleyicisi, betikteki otomatik pilotla aynı sonuca ulaşır.

## Aşama 6: Ay yörüngesinde uzay aracı ve araç değiştirme
- Yörünge aracı alçak Ay yörüngesinde dolanır: ~100 km, dairesel, kutupsal ya da iniş yerinin üzerinden geçen eğimde.
- Motoru daha güçlüdür; Ay'dan Dünya'ya dönüş için gereken Δv'yi (~1,1 km/s) karşılayacak yakıtı vardır.
- `VehicleComponent` (itki, Isp, yakıt, RCS) ve araç değiştirme: araca değince ya da kenetlenme yarıçapına girince denetim ve kamera yeni araca geçer.
- Ay'dan kalkışta yörüngeye çıkış ~1,7–1,9 km/s Δv ister. İniş modülünün yakıt bütçesi buna göre ayarlanır.

**Kabul ölçütleri:**
- 10 yörünge boyunca yörünge yüksekliği ±1 km içinde kalır (mascon olmadan, nokta kütle + gelgit).
- Değiştirme sonrası gözlem ve eylem yeni araca bağlanır.

## Aşama 7: Rota planlama — ideal rota ve sapma rotası
- **İdeal rota** (CPU, hedefleme):
  - İniş için güdüm profili: Apollo tipi iniş güdümü (Klumpp 1974) ya da enerji-optimal polinom güdüm.
  - Dünya'ya gidiş için: alçak Ay yörüngesi → periselende itki (Oberth) → Ay'ın etki alanından, Ay'ın Dünya etrafındaki hızına ters yönde çıkış (sapan geometrisi, Curtis §8.9) → ISS yüksekliğinde Dünya perigesi.
  - Hedefleme Lambert (Izzo 2015) ile başlar, tam N-cisim modelinde atış yöntemiyle (shooting, diferansiyel düzeltme) iyileştirilir.
  - B-düzlemi hedeflemesiyle varışta eğim 51,6°'ye getirilir. Böylece pahalı düzlem değişimi gerekmez.
- **Sapma rotası** (CPU/GPU, Aşama 3): Aracın o anki durumundan tam modelle ileri yayılım; rotaya göre sapma, en yakın geçiş ve gereken düzeltme Δv'si hesaplanır.

**Kabul ölçütleri:**
- İtkisiz yayılım ideal rotayı ≤ 1 km izler (sapan dahil).
- Gereken düzeltme Δv'si bağımsız bir Python ön hesabıyla %1 içinde uyuşur.

## Aşama 8: Rota tüneli çizimi
- Kare kesitli tünel; belirli aralıklarla yalnızca çerçevelerin dört köşesindeki L işaretleri çizilir.
- Çerçeve yönelimi paralel taşımayla belirlenir (Bishop 1975, "There is more than one way to frame a curve"); Frenet çerçevesi düz kesimlerde tanımsız kaldığı için kullanılmaz.
- CPU yalnızca rota örneklerini ve çerçeveleri hazırlar. Köşe işaretleri, örnek başına bir örnekleme (instance) ile köşe gölgelendiricisinde üretilir.
- Sapma rotası ince çizgi olarak çizilir; tünel dışına çıkılınca renk değişir.
- Tünel ölçeği kameraya göre ayarlanır (yakında metre, uzakta km), kameraya göreli çizilir.

**Kabul ölçütleri:**
- Tünel köşeleri rota eğrisine göre doğru yönelir. Yönelim sürekliliği testle ölçülür: ardışık çerçeveler arasında ani dönme yok.
- Ekran görüntüsüyle doğrulanır.

## Aşama 9: Görevler
1. **Ay'a iniş (güncellenmiş):** İdeal iniş rotası tünelle gösterilir, sapma çizgisi HUD'da. Mevcut kurallar korunur.
2. **Dünya'ya gidiş:**
   - Ay'dan kalkış → yörüngedeki araçla buluşma ve değiştirme → TEI itkisi ve Ay sapanı → Dünya'ya yaklaşma → ISS'ye paralel yörüngeye yerleşme.
   - Hedef yörünge: 420 km, 51,6°, dairesel.
   - Kazanma toleransı: yarı büyük eksen ±10 km, eğim ±0,5°, basıklık (e) < 0,005. ISS yörüngesinin düğüm boylamı ±1°, ISS'den ayrı ama paralel (iki parametre birlikte).
   - Zaman hızlandırma ile birkaç dakikada oynanabilir.

Her iki görev hem insan hem otonom (betik ya da yapay zekâ) denetimiyle tamamlanabilir olmalıdır. Kabul testi: otonom denetleyici her iki görevi başsız kipte kazanır.

## Aşama 10: Tarihî görev bölümleri (chapter)
Veri paketleri: `Missions/<Görev>/mission.json` (`NebulaMission 1`, Codex 2026-12-16). Her görev bir **chapter**, içindeki
adımlar **bölüm**dür. Mevcut Ay Görevi ve ISS↔Ay bölümleri değişmez. Sıra: Artemis II → Crew-1 → Apollo 17.

**Artemis II (örnek akış, kullanıcı tanımı):**
1. Dünya'dan kalkış: temsili ama fiziğe dayalı çıkış (yerçekimi dönüşü, kademe kütle/itki/Isp verisi, kademe ayrılmaları).
2. Yörüngeye yerleşme ve sistem kontrolü.
3. Ay'a geçiş (TLI) manevrası; sonrasında zaman hızlandırma serbest.
4. Ay yakın geçişi: düzeltme manevrası görevi, manuel ya da otonom.
5. Dönüş ve servis modülü ayrılması.
6. Atmosfere giriş, paraşütler, okyanusa iniş (son).

Crew-1 ve Apollo 17 aynı kalıpla kurulur (Crew-1: otonom ISS kenetlenmesi; Apollo 17: TLI sonrası CSM–LM aktarma ve kenetlenme,
iniş, yükseliş ve buluşma, TEI).

**Durum (2026-12-18):** Artemis II bölüm 1 (kalkış, otonom), 3 (TLI) ve 4 (Ay yakın geçişi) oynanabilir. Kalkış: SLS Block 1,
otonom tırmanma güdümü, oyun fiziğiyle MECO T+467 s (NASA 481 s), ilk yörünge 26 × 2 226 km (NASA 27,9 × 2 220,9 km).
Eklenenler: standart atmosfer ve sürükleme, dış basınçta itki, paralel katlar, yön komutu, `AscentGuidance`.
Bölüm 2 (yörünge, otonom): kalkışın vardığı durumdan başlar; ICPS yerberiyi 185 km'ye (23 s), yeröteyi 70 000 km'ye (985 s,
NASA ~18 dk) yükseltir, Orion ayrılır. Bölüm 5 (dönüş, otonom): EI'ye 5 sa 10 dk kala başlar; RTC-3 (1,7 m/s) giriş açısını −6,9°'den −6,0°'ye getirir, servis
modülü EI − 20 dk'da ayrılır, kapsül iticileri EI − 16 dk'da ince ayar yapar; EI'de −6,00°, 11,0 km/s. Fizikle hedeflenen
yolda EI 23:38 UTC (NASA 23:53). Uzayda pozlama: merkez ağırlıklı ölçüm (Artemis sahneleri).
Sırada: bölüm 6, atmosfere giriş (kapsül aerodinamiği, kaldırma ve yatış güdümü), paraşütler, okyanusa iniş.

**Motora eklenecek ortak parçalar** (betik değil): çok kademeli araç ve kademe ayırma, çıkış güdümü (yerçekimi dönüşü),
atmosfer yoğunluğu (US Standard Atmosphere 1976) ve sürüklenme, giriş ve paraşüt modeli, görev saati (UTC/MET), bölümler
arası durum aktarımı (yakıt, saat, hedefler), `mission.json` yükleyici.

**Gerçek veri:** Başlangıç tarihi ve olay saatleri görev paketinden gelir. Rota fizikle yürütülür. Artemis II için SPK'dan
türetilen CSV testte referanstır: itkisiz yaylarda fizik ile uçuş verisi arasındaki sapma ölçülür.

**Modeller:** Ücretsiz ya da NASA kaynaklı gerçek modeller (NASA 3D Resources: SLS, Orion, Saturn V, Apollo LM). Bulunamazsa
basit yer tutucu kullanılır, sonradan değiştirilir.

**Ana menü:** Arka planda bütün gezegenler ve uyduları basit grafikle, gerçek efemerisle gösterilir. Bir chapter'a girildikten
sonra menü o chapter'ın sahnesini (yer ve tarih) gösterir.

---

## ISS savunması: arcade geliştirmesi — bitti (2026-12-24)
- Üç bölüm: ISS Savunması (6 dalga), Devriye (yaklaşma, tarama, ikmal), Sonsuz Nöbet. Dokuz silah, dört savunma yeteneği, beş yeni düşman/dost
  aracı, Tiangong, Rus istasyonu konsepti ve üç uydu (yerleşimleri oyun gereği ISS'ye yakındır, gerçek yörüngeleri değildir).
- Hangar, pilot profili, savaş göstergesi, takip kamerası, sentezlenmiş sesler, ekran etkisi ayarları.
- Düzeltilen eski hata: güdümlü mermi hedefi bir adım ileride görüyordu (~128 m), yaklaşma yönüne göre ıskalıyordu.
- Testler: `arcadeweapons`, `arcadeflight`, `arcademissions`; görüntü: `Tests/scenarios/iss_arcade.json`.
- Açık: savaşa özel müzik parçası; OpenGL kapanışında kaynak silme uyarıları (1282, savaş dışı sahnede de var).

## ISS savunması: kokpit, gezilebilir kabin, silah modelleri — bitti (2026-12-26)
- Muhafız yeniden modellendi: camlı burunda kokpit (dört canlı ekran, düğmeler, kumanda kolları), arkasında gezilen kabin (deri kaptan
  koltuğu, kapitone kanepe, puf, büyük ekran, RGB şeritler). Dokuz silahın her biri kendi modeli ve ağzıyla.
- Motor: saydam malzeme, `CabinComponent`, `CabinLights`, `CabinDisplays` (Architecture.md §24).
- Test `cabin`; görüntü `Tests/scenarios/iss_kabin.json`.
- Açık: kabin ışıkları gölgesizdir (nokta ışık gölgesi yok); saydam yüzeylerde kırılma yok.

## ISS savunması: oynanan ekran oyunu ve zırhlı giysi — bitti (2026-12-26)
- Büyük ekrandaki top oyunu kanepeden oynanır (W / S raket, Boşluk başlatır ve güçlü vurur); düzeyler, kalkınca duraklama.
- Pilotun zırhlı uzay giysisi: 16 parça (`example/AyGorevi/Tools/astronaut_suit.py`), yürür ve oturur; N ile arkadan bakış.
- Motor: `PaddleGame`, `Humanoid`, `CabinCrew` (Architecture.md §24). Test `cabin`.
- Açık: giysi katı parçalıdır, kumaş kıvrılmaz (deri bağlama yok); parmaklar oynamaz. Ay yüzeyinde yürüyüş aynı iskeletle yapılabilir.

## Ay yüzeyi: zemin ayrıntısı ve kayalar — bitti (2026-12-27)
- Yakın planda mikro kraterli, pürüzlü regolit; boy dağılımına göre saçılan köşeli taşlar (5–50 cm), GPU örneklemesiyle.
- Motor: `builtin:regolith`, `SurfaceDetail`, `RockField`, `RockFieldRenderer`, `DrawCommand::instances` (Architecture.md §25). Test `rockfield`.
- İçerik: `Tools/generate_moon_assets.py` (`stone`), `Tools/moon_ground.py` (sahne satırları); görüntü `Tests/scenarios/ay_zemin.json`.
- Açık: gölge tek haritadır, 40 m'den uzaktaki kayaların gölgesi yok (kademeli gölge); ayak ve teker izi, toz yok; üs bölgesi dışında
  yükseklik verisi ~1,9 km/piksel; alanın kayaları çarpışmaz.

## Ay üssü: gerçek topoğrafya — bitti (2026-12-27)
- Üssün çevresi (enlem ±2,5°, boylam ±6,25°; ~150 × 150 km) LRO LOLA 118 m/piksel verisiyle; kenarda küresel haritaya yumuşak geçiş.
- Verinin gösterdiği boydaki (çap > 237 m) elle konmuş 103 krater kaldırıldı; daha küçük 59 krater kaldı (kurgu).
- Açık: bütün Ay için 118 m veri belleğe sığmaz (8,5 GB): yükseklik paftaları (`ImageryPyramid` benzeri) gerekir.

## Çizim başarımı ve harita testi — bitti (2026-12-27)
- Gökyüzü tek geçişte ve yalnız boş piksellerde; GPU zaman damgalarıyla (`GpuProfiler`) çizim kalemi dökümü; test `rendercost`.
- Her harita değişikliğinde `extras/tools/harita_basarim.py`; rapor `extras/analiz/harita-basarimi/`. En pahalı kalan: Dünya / Ay arazisi.

## Ay'a geçiş: otonom yanma, rota çizgisi, harita odağı — bitti (2026-12-27)
- Hata: zaman hızlandırılınca Dünya'dan ayrılış olmuyordu. Üç neden: (1) sahnede yanmayı yapacak program yoktu; 1000×'te yerberi ~1 saniyede
  geçiliyordu; (2) yolda Ay'ın çekimi öngörülen yerberiyi atmosfere indirince 1000× reddedilip 100×'e düşüyordu, oysa araç günlerce
  uzaktaydı; (3) haritadaki çizgi tek cisimli konikti, Ay geçişini gösteremiyordu.
- `ApsisManeuver` yakın geçiş yanması: Δv, Ay'ın varış anındaki konumuna göre N-cisim atış yöntemiyle; yanma içinde yeniden çözülür. Geçiş 6 544 km,
  8. günde motorsuz Dünya'ya dönüş; 1000×, 10 000×, 100 000× ve 24 / 60 kare/s'de aynı (`transfer` testi).
- Harita (F3): `TrajectoryForecast` ile ayrılış, geçiş ve dönüş çizgisi, Ay'ın geçiş anındaki yeri; odak çubuğu, Page Up / Page Down ya da tıklama
  ile her gök cismi ve araç (`maproute` testi; görüntü `Tests/scenarios/ay_rotasi.json`).
- "Ay yakın geçişi" bölümü: başarı ölçütü geçiş yüksekliği değil Dünya'ya dönüş yoludur (dönüş yerberisi −250…+350 km: geçişten bir gün
  sonra en çok 5 m/s ile giriş koridoruna getirilebilir). Eski 6 000–7 100 km ölçütü, Dünya'ya çok dik giren yolları da başarılı sayıyordu.
  Başlangıçtaki 5 500 km kurgudur (ayrılış yanması 0,6 m/s eksik); gerçek uçuşta düzeltme çok küçüktü. Uçuş bilgisayarı 10. dakikada iki
  hedefli düzeltme yapar: 6 544 km ve giriş açısı −6° (`flybycorrection`, test `flyby`).
- Ekran sözcükleri: "irtifa" aracın etki küresinde bulunduğu cismin yüzeyinden yüksekliktir ve cismin adıyla yazılır; başka her şey için
  "uzaklık" kullanılır. Etiketlerdeki uzunluklar kameradan değil araçtan ölçülür.

## Editörden oyun başlatınca iki oyun açılması — plan (henüz yapılmadı)
Neden: `game.playProject` komutu editörde oynayan oyunu durdurmuyor (fizik, ses ve çizim sürüyor); `GameExporter::Launch` süreç tutamacını hemen
kapatıyor, her basışta yeni bir oyun açılıyor.
1. "Başlangıç menüsüyle oyna" ve "Oyunu test et" önce editördeki oyunu normal "Durdur" yolundan durdurur (sahne Oynat öncesine döner, ses
   kesilir), sonra pencereyi açar. "Oyunu test et" oynarken de kullanılabilir.
2. Tek oyun penceresi: editör süreci izler; oyun açıksa yenisini açmaz, öne getirir. Süreç takibi motorda yeniden kullanılabilir parçadır.
3. Farklı içerik istenirse eski pencere normal yoldan (WM_CLOSE) kapanır, sonra yenisi açılır; kapanmazsa zorlanmaz, uyarı gösterilir.
4. Oyun açıkken editör sahne çizimini durdurur, "Oynat" kapanır; "Oyun ayrı pencerede çalışıyor" yazısı, "Öne getir" ve "Kapat" düğmeleri. Oyun
   kapanınca editör normale döner.
5. Editör kapanırsa oyun açık kalır.
6. Testler: art arda iki basışta tek pencere, oyun kapanınca editörün normale dönmesi, kaydedilmemiş değişikliklerin korunması.

## Dünya yüzeyi: hız ve çözünürlük — yapıldı (2026-12-28)
**Neden yavaştı:** arazi süresinin üçte ikisi havadan perspektifti (piksel başına 24 adımlı `AtmoScatter`), harita değil. **Neden bulanıktı:** saha
dışında harita 4,9 km/piksel, öbek renk dokusu 128×128'di.
- Havadan perspektif ve gökyüzü karede bir kez üretilen tablodan okunur (`Pbr/AerialShaders.h`). GTX 950M, 1280×720, `Kalkis` T+70 s: arazi
  15,7 → 6,1 ms, gökyüzü 4,1 → 0,5 ms, tablonun kendisi 0,7 ms (yalnız kamera ya da Güneş kıpırdayınca).
- Bütün Dünya gündüz ve gece 500 m (`Tools/build_global_500m.py`), öbek renk dokusu 256×256 BC7.
Kalan işler:
- İnce bulut örtüsünün haritası 2,4 km/piksel: yakın bakışta artık en bulanık katman o.
- 500 m'den ince görüntü yalnız Kennedy Uzay Merkezi çevresinde; kalkış koridoru için Sentinel-2 ya da USGS ayrı karar ister.
- Yükseklik haritası 4,9 km/piksel.
- `Kalkis` açılış yüklemesi (2026-12-28, aynı ölçüm): 8,4 s → 4,0 s. Uyarlamalı renk dokusu (32–256 texel), düz bölgede tek normal örneği, önceden hesaplanmış enlem.
- Bulut geçişi, parçacıklar ve ortam yoklaması saçılmayı hâlâ kendi ışın yürüyüşüyle hesaplar.

## Bulut katmanı ve bulut gölgeleri — yapıldı (2026-12-27)
Oyun ayarlarında (Ayarlar > Görüntü > Bulutlar) üç seçenek: **ince örtü** (varsayılan, eski görünüm), **katmanlı** (yaklaşık yöntem, onaylı) ve
**hacimsel** (ışın yürütme; Schneider & Vos 2015). Kalınlıklı iki kip bulut içinden geçmeyi ve yere düşen bulut gölge haritasını içerir.
GTX 950M, 1280×720: katmanlı +4–5 ms, hacimsel +6–14 ms (kalkış sahnesi). Kalan işler:
- Motor alevi, duman ve parçacıklar bulutun arkasında kalınca örtülmez (bulut görüntüsünü okumazlar).
- Bulutlar durağandır; rüzgârla taşınma ve kareler arası biriktirme yok.

## Bekleyen / sonraki işler
- **Bekleyen karar: simülasyon modunda gerçek astronomik birimler (2026-12-13).** AU, gün, Güneş kütlesi gibi birimler
  kullanıcıyla birlikte plan modunda tasarlanacak; kullanıcı istemeden başlanmaz.
- **Bekleyen karar: HUD'daki yanlış simgeler.** Ayrıntı kullanıcıdan bekleniyor (Ara adım 4c listesindeki madde).
- **Hata: göz parlaması çok yavaş (2026-12-20).** "İnsan gözü" algılayıcısında göz parlaması (Spencer ve ark. 1995) her
  1/4 çözünürlük pikseli için bütün fazla ışık texellerini doğrudan topluyor (O(N·M)). Kalkışta gökyüzü beyaz noktanın
  üstünde kaldığından bütün döşemeler dolu: 1600×900'de kare ~410 ms (Kamera algılayıcısında 28 ms). Çözüm: evrişim FFT
  ile (Spencer ve ark. 1995 §4'teki yöntem; teğet düzlemde kayma değişmez çekirdek, geniş açıda küçük yaklaşıklık: önce
  kullanıcıya sorulur). O zamana dek öneri: Kamera algılayıcısı ya da göz parlaması kapalı.
- Gerçek ses (miniaudio) ve 3B konumsal `AudioSource`.
- game.json giriş eşlemesi.
- Render performansı: sıralama anahtarı, arazi çiziminin maliyeti.
- IBL, kaskatlı gölge haritaları (CSM), SSAO, TAA.
- Dünya yüzeyi: atmosfer saçılması (Rayleigh/Mie), bulut katmanı, gece ışıkları.
- **Jeoit (EGM96 / EGM2008):** Dünya yüksekliği şimdilik elipsoide göre; GEBCO deniz seviyesine (jeoide) göredir, aradaki
  ±~100 m fark eklenmiyor (yaklaşık yöntem, kullanıcı kararı 2026-12-14: şimdilik eklenmeyecek). Dünya'ya iniş görevi
  eklenince NGA jeoit ızgarası `example/AyGorevi/Tools/prepare_earth_maps.py`'de yüksekliğe eklenir.

## İyileştirme görevi (plan notları, 2026-12-20; henüz yapılmadı)
Görüntü kalitesi bir standarda bağlanacak (kabul ölçütleri + yakalama senaryolarıyla karşılaştırma). Notlar:
- **Güneş diski:** kamera algılayıcısında diskin içinde siyah pikseller, göz algılayıcısında mavi pikseller görülüyor.
  Olası nedenler: L = E/Ω ışıklılığı RGBA16F sınırına (6·10⁴) kırpılırken pozlama/ton eşlemede NaN ya da taşma, parlama
  (glare) geçişinin yakın alanında renk kanallarının ayrı ayrı doyması. Yapılacak: NaN/taşma denetimi ve HDR değerleri
  için duyarlık (RGBA32F ya da ön pozlamalı saklama), disk renginin kanal oranını koruyarak kırpma.
- **Güneş'in çehresi:** disk düz renkli değil, "solid" ve tanınır olmalı: kenar kararması (limb darkening, Neckel & Labs
  1994 katsayıları), granülasyon ve leke dokusu; görünür boyu gerçek açısal çaptan (0,53°), parlama ayrı katman.
- **Uzaklığa göre gösterim standardı (LOD):** belli bir uzaklıktan sonra cisim yerine sabit ayrıntılı bir tel kafes
  (wireframe) ya da sabit ekran boyutlu sembol gösterimi; geçiş uzaklıkları piksel ölçütüyle (ekrandaki çap) seçilir,
  sıçrama olmadan karışır (mevcut geomorph geçişleriyle aynı kural). Hangi cisimlerin (araç, uydu, gezegen) hangi kipte
  çizileceği tek bir tabloda tanımlanır.
- **Önceden var olan iki görüntü hatası:** SRB ayrılması anında (T+126 s) ekranda keskin kenarlı büyük beyaz disk
  (büyük olasılıkla kameraya çok yakın duman parçacığı); T+150 s'de çekirdek katın aşırı parlak görünmesi.
