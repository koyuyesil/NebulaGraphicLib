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
- Yeni bir teknik eklenirken hangi kaynağa/yönteme dayandığı kısa bir yorumla belirtilir ve `NebulaGraphicLib/docs/MatematikselModeller.md` tablosuna (hesaplama, dosya, kaynak) bir satır eklenir.

## Yeniden kullanılabilirlik: içerik dışındaki her şey motora

- Oyuna/göreve özgü **içerik**: harita, sahne yerleşimi, görev kuralları, metinler. Yalnız bunlar betikte (`Scripts/`) ya da
  hazır sahnede (`ScenePresets`) durur.
- Bunun dışındaki her şey motor kütüphanesine (`src/Engine`, `src/Runtime`) eklenir ve başka oyunlarda kullanılabilir olur:
  kontroller ve girdi eşlemesi, araç dinamiği, otomatik pilot, HUD öğeleri, efektler, LOD geçişleri, rota/yörünge hesapları,
  zaman hızlandırma, otonomi arayüzü. Betik bunlara yalnız betik API'si üzerinden erişir.
- Mimari ve yol haritası: `NebulaGraphicLib/docs/Architecture.md`, `NebulaGraphicLib/docs/Roadmap.md`. Yeni bir modül
  eklenince Architecture.md güncellenir.

## Hesaplama yolu: CPU ve GPU

- Yeniden kullanılabilir fizik/yörünge hesaplarından **yalnız önerilenler** (N-cisim kütleçekim ivmesi, toplu rota yayılımı)
  hem CPU'da hem GPU'da (compute) yazılır. Sahne ayarından seçilir, aynı arayüzü uygular ve aynı testle karşılaştırılır.
- GPU yolu çift duyarlık (fp64) ister; yoksa seçenek kapanır. Float'a düşürmek yaklaşık yöntemdir: önce kullanıcıya sorulur.
- Benzetim belirlenimcidir: sabit adım, sabit toplama sırası, tohumlu rastgelelik.

## Otonomi: insan, betik ve yapay zekâ aynı arayüzü kullanır

- Araç yalnız `ControlChannel` üzerinden yönetilir: eylem `VehicleCommand`, gözlem `VehicleObservation`.
- İnsan girdisi, kontrol betikleri, otonom betikler ve dış yapay zekâ (yerel TCP köprüsü, Python/Gymnasium) aynı eylem ve
  gözlem yapısını kullanır. Yeni bir kontrol eklenince bu dört yolun hepsinden kullanılabilir olmalıdır.

## Kapsam

- Çalışma alanı `NebulaGraphicLib/` projesidir. `OpenGX/` projesine dokunulmaz.
