# NebulaGraphicLib — Çalışma Kuralları

## Grafik motoru: ders kitabına sadık kal

Render teknikleri, standart grafik literatüründeki (ör. *Real-Time Rendering*, *Fundamentals of Computer Graphics*,
*GPU Gems*, resmî D3D11/OpenGL dokümantasyonu) kabul görmüş yöntemlerle uygulanır. Görüntüyü benzetmek için
hile/kestirme kullanılmaz.

- Bir efekt, adının belirttiği tekniğin kendisi olmalı. Örnek: "bloom" = parlak bölgeyi ayıran + bulanıklaştıran +
  ekleyen bir post-process zinciri; aynı geometriyi ölçekleyip tekrar çizmek bloom **değildir**.
- Tel kafes, ışıklandırma, gölge, sis gibi hesaplar mümkün olduğunca GPU'da, shader içinde yapılır.
  CPU yalnızca veri hazırlar (geometri üretimi, sabitler, komut listesi).
- Kestirme/yaklaşık bir yöntem gerçekten gerekiyorsa (donanım kısıtı vb.) önce kullanıcıya sorulur, onay alınırsa
  kodda yorumla "yaklaşık yöntem" olarak işaretlenir ve panelde de öyle adlandırılır.
- Yeni bir teknik eklenirken hangi kaynağa/yönteme dayandığı kısa bir yorumla belirtilir ve `extras/docs/MatematikselModeller.md` tablosuna (hesaplama, dosya, kaynak) bir satır eklenir.

## Yeniden kullanılabilirlik: içerik dışındaki her şey motora

- Oyuna/göreve özgü **içerik**: harita, sahne yerleşimi, görev kuralları, metinler. Yalnız bunlar oyunun klasöründe
  (`example/<Oyun>/`) durur: betik (`Scripts/`), sahne (`Scenes/**/*.nscene`), görev paketi (`Missions/`), varlık (`Assets/`).
- Bunun dışındaki her şey motor kütüphanesine (`src/Engine`, `src/Runtime`) eklenir ve başka oyunlarda kullanılabilir olur:
  kontroller ve girdi eşlemesi, araç dinamiği, otomatik pilot, HUD öğeleri, efektler, LOD geçişleri, rota/yörünge hesapları,
  zaman hızlandırma, otonomi arayüzü. Betik bunlara yalnız betik API'si üzerinden erişir.
- Mimari ve yol haritası: `extras/docs/Architecture.md`, `extras/docs/Roadmap.md`. Yeni bir modül
  eklenince Architecture.md güncellenir.

## Motor ve oyun ayrı klasörlerdedir

- `NebulaGraphicLib/` motordur (`NebulaGraphicLib.sln`): motor, editör, oynatıcı, testler, SDK. Oyun dosyası konmaz; `Assets` altında
  yalnız editörün temel şekilleri (`Assets/Objects/shape_*.nobject`) bulunur. `layers` testi denetler.
- `example/<Oyun>/` oyundur, kendi çözümü vardır (`example/AyGorevi/AyGörevi.sln`): kod, betik, sahne, görev, model, doku ve bunları
  üreten araçlar (`Tools/`). Motor kaynağını değil kurulu SDK'yı kullanır.
- **Sıra:** motoru Release derle (SDK `%LOCALAPPDATA%/NebulaSDK` altına kendiliğinden kurulur) → oyunun çözümünü derle. Motorun Debug
  derlemesi SDK'yı değiştirmez. SDK için ayrı proje açılmaz. Yalnız sahne ya da betik değiştiyse oyunu derlemek yeter.
- Editör projesiz açılınca proje yöneticisi gelir; oyun, klasörü seçilerek açılır ve sahneler doğrudan o klasöre kaydedilir.

## Yardımcı dosyalar `extras/` altındadır

- Çözüme ait olmayan her şey kökteki `extras/` klasöründedir: `docs/` (belgeler, kaynaklar, makaleler), `tools/` (test koşusu,
  SDK paketi, makale gönderme), `analiz/` (raporlar), `captures/` (ekran yakalamaları, git dışında).
- Yapay zekânın ürettiği belge, rapor, araç ve yakalama buraya yazılır; `NebulaGraphicLib/` ve `example/` içine konmaz.
  Oyunun varlıklarını üreten araçlar oyunun `Tools/` klasöründe kalır.
- `Dependencies/` ve kökteki `x64/` OpenGX'e aittir, yerinde kalır.

## İçerik: sahneler ve varlıklar projede dosyadır

- **Sahne kodda üretilmez.** Her sahne `Scenes/**/*.nscene` dosyasıdır: düzenleyicide açılır, değiştirilir, kaydedilir. Yeni proje
  şablonlarının sahneleri de dosyadır (`sdk/templates/Scenes`). Yörünge çözümü gibi hesapla kurulan ilk sürüm için
  oyunun `Tools/SceneBuilder` aracı kullanılır; bu araç düzenleyiciye ve oyuna bağlanmaz, var olan sahnenin üzerine kendiliğinden yazmaz.
- **Sahnenin kullandığı her nesne proje klasöründedir** (model, doku, efemeris, yıldız, ses, görev dosyası) ve göreli yolla
  yazılır. Dışarıdan alınan dosya önce projeye kopyalanır (`ProjectAssets::AdoptModel`). `content` testi denetler.
- **İçerik Visual Studio projesinin parçasıdır:** `Scenes`, `Missions`, `Objects`, `Assets` oyunun `Game.vcxproj` dosyasında
  listelenir; düzenleyicide kaydedilen sahne elle eklenmeden projeye girer.
- **Derleme bütün içeriği çıktı klasörüne verir** (`<çıktı>/Game/`, `sdk/NebulaContent.targets`). Çıktı klasörü başka yere
  taşınsa da exe çift tıklamayla eksiksiz açılmalıdır. Yeni bir içerik klasörü eklenirse hem bu hedefe hem proje dosyalarına yazılır.
- **Çıktı klasörü temiz kalır:** `x64/` ve `bin/` kullanıcının derlemesidir. Yapay zekâ ve deneme derlemeleri oraya yazmaz;
  `NebulaBuildRoot` ortam değişkeniyle depo dışındaki ayrı bir klasöre çıkar (`run_tests.py`, `build_sdk.py` aynı değişkeni okur).

## Hesaplama yolu: CPU ve GPU

- Yeniden kullanılabilir fizik/yörünge hesaplarından **yalnız önerilenler** (N-cisim kütleçekim ivmesi, toplu rota yayılımı)
  hem CPU'da hem GPU'da (compute) yazılır. Sahne ayarından seçilir, aynı arayüzü uygular ve aynı testle karşılaştırılır.
- GPU yolu çift duyarlık (fp64) ister; yoksa seçenek kapanır. Float'a düşürmek yaklaşık yöntemdir: önce kullanıcıya sorulur.
- Benzetim belirlenimcidir: sabit adım, sabit toplama sırası, tohumlu rastgelelik.

## Otonomi: insan, betik ve yapay zekâ aynı arayüzü kullanır

- Araç yalnız `ControlChannel` üzerinden yönetilir: eylem `VehicleCommand`, gözlem `VehicleObservation`.
- İnsan girdisi, kontrol betikleri, otonom betikler ve dış yapay zekâ (yerel TCP köprüsü, Python/Gymnasium) aynı eylem ve
  gözlem yapısını kullanır. Yeni bir kontrol eklenince bu dört yolun hepsinden kullanılabilir olmalıdır.

## Başarım: her harita değişikliğinde ölçülür

- Bir harita (`.nscene`) ya da kullandığı varlık değişince, eklenince: `python extras/tools/harita_basarim.py` (yalnız değişen haritaları
  ölçer). Çizim kodu ya da shader değişince: `python extras/tools/harita_basarim.py hepsi`. Commit'ten önce çalıştırılır.
- Gerileme (çıkış kodu ≠ 0) düzeltilir; bilinçli kabul edilecekse kullanıcıya sorulur, sonra `--kaydet` ile yeni başvuru yapılır.
  Rapor ve başvuru `extras/analiz/harita-basarimi/` altındadır ve commit'e girer.
- İnceleme harita bazındadır; test bir araca, gezegene ya da modele özel yazılmaz. Yeni çizim türü eklenirse
  `DrawItem::profileLabel` ile "tür/ad" etiketi alır, böylece dökümde görünür.

## Windows: pencere thread'i COM'u STA açar

- Editörün ana thread'i COM'u **ilk iş olarak STA** açar (`EditorMain.cpp`, `ComApartment`); ses (`SynthAudio`, MTA ister) ve
  pencereler ondan sonra kurulur. Sıra bozulursa klasör/dosya seçme pencereleri hiç görünmez ve editör donar.
- Belirti yalnız "Proje klasörü aç..." gibi gözat düğmelerinde çıkar; son projeler listesindeki "Aç" pencere açmadığı için hatayı
  gizler. Dosya/klasör penceresine dokunan değişiklik, son projeler listesi boşken de denenir.

## Kapsam

- Çalışma alanı `NebulaGraphicLib/` (motor), `example/` (oyunlar) ve `extras/` (belge ve araçlar) klasörleridir. `OpenGX/` projesine dokunulmaz.
