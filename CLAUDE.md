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
- Yeni bir teknik eklenirken hangi kaynağa/yönteme dayandığı kısa bir yorumla belirtilir.

## Kapsam

- Çalışma alanı `NebulaGraphicLib/` projesidir. `OpenGX/` projesine dokunulmaz.
