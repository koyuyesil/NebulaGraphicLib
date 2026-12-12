# NebulaGraphicLib — Bağımlılık analizi ve Rust değerlendirmesi

Tarih: 2026-12-12. Kaynak: `NebulaGraphicLib/src` (88 dosya, 21 975 satır, 16 modül).
Yeniden üretmek için: `python bagimlilik_analizi.py ../NebulaGraphicLib/src .`
Çıktılar: `bagimlilik.json` (ayrıntılı veri), `moduller.mmd` (Mermaid modül grafiği).

## 1. Modül katmanları (#include grafiğinden)

Katman 0 hiçbir proje modülüne bağlı değildir. Katman n, katmanı n'den küçük olan modüllere bağlıdır.

| Katman | Modül | Satır | Bağımlı olduğu modüller |
|---|---|---|---|
| 0 | Game.Runtime/App | 530 | — |
| 1–3 | Engine/Graphics/RenderCore · Renderer · Backends | 166 · 701 · 2340 | birbirleri (**döngü**, bkz. §2) |
| 4 | Engine/Geometry | 1089 | Graphics/Renderer (**sorun**, bkz. §2) |
| 4 | Engine/Graphics/PostProcess | 502 | Renderer |
| 4 | Engine/Simulation (GPU N-cisim, kara delik, kütleçekim dalgası) | 3639 | Renderer |
| 5 | Engine/Assets | 1401 | Geometry |
| 6 | Engine/Graphics/Pbr | 952 | Assets, Geometry, Renderer |
| 6 | Engine/Scene | 1309 | Assets, Geometry |
| 7 | Engine/Physics | 987 | Scene |
| 7 | Game.Runtime/Rendering | 691 | Geometry, Pbr, Renderer, Scene, Game.Runtime kökü (**döngü**) |
| 8 | Engine/Gameplay | 264 | Physics, Scene |
| 9 | Engine/Scripting | 959 | Gameplay, Scene |
| 10 | Game.Runtime/Editor | 3253 | Assets, Physics, Scene, Scripting, App, Rendering, kök (**döngü**) |
| 11 | Game.Runtime kökü (Example.cpp 2624 satır) | 3192 | **13 modülün hepsi** |

İyi haber: Engine katmanından Game.Runtime'a giden hiçbir bağımlılık yok. Motor, uygulamadan bağımsız derlenebilir.

## 2. Bulunan yapısal sorunlar (dil seçiminden bağımsız; Aşama 3'te düzeltilecek)

1. **Grafik çekirdeğinde döngü:** Renderer, Backends ve RenderCore birbirine bağlı.
   - Neden: ortak tip başlığı `Renderer/Resources.h`, Renderer klasöründe duruyor. RenderCore ve Backends de onu kullanıyor.
   - Dosya düzeyinde gerçek bir döngü yok; sorun modül sınırının yanlış çizilmesi.
   - Çözüm: `Resources.h` dosyasını `Graphics/Core`'a (RenderCore'a) taşımak.
2. **Geometri grafiğe bağlı:** `PrimitiveFactory.h`, `Resources.h`'yi içeriyor.
   - Neden: `BuildMeshDescription` (GPU mesh tanımı) geometriyle aynı yerde.
   - Sonuç: saf CPU hesabı olan geometri ve kütle özellikleri grafik katmanı olmadan derlenemiyor.
   - Çözüm: GPU mesh dönüşümünü Graphics tarafına almak.
3. **Uygulama katmanında döngü:** Game.Runtime kökü, Editor ve Rendering birbirine bağlı.
   - Neden: Editor ve Rendering, kökteki `ViewerMath.h` ve `PrimitiveSystem.h` dosyalarını içeriyor; kök de onları içeriyor.
   - Çözüm: bu iki dosyayı bir `Math` modülüne taşımak.
4. **Platform sızıntısı:** Win32 API beş modülde kullanılıyor: Assets, Scene, Scripting, Backends, App.
   - Assets ve Scene'de yalnızca UTF-8 yol çevirisi (`Widen`) için var; `std::filesystem::u8path` ile kaldırılabilir.
5. **Grafik API sızıntısı:** `Example.cpp` doğrudan `d3d11.h` içeriyor. Neden: ImGui arka ucunun yerel tutamaçları.
6. **Tanrı nesnesi:** `Example.cpp` 13 modüle bağlı ve 2624 satır. Katmanlı uygulama yapısına (Application + katman yığını) bölünmeli.

## 3. Dış bağımlılıklar ve Rust karşılıkları

| C++ bağımlılığı | Kullanan modül | Rust karşılığı | Not |
|---|---|---|---|
| Direct3D 11 + DXGI + D3DCompiler | Backends, kök | `windows` crate (D3D11 bağlamaları) | Elle yazılacak, birebir taşınabilir. wgpu kullanılırsa D3D11 yok: wgpu D3D11 arka ucunu kaldırdı (DX12/Vulkan/GL/Metal var). Bu, "D3D11 ↔ GL çalışma anında geçiş" hedefini değiştirir. |
| OpenGL 4.3+ (glad, WGL), compute shader | Backends, Simulation | `glow` veya `gl` + `glutin` | GPU N-cisim compute shader'ları (GLSL) aynen kullanılabilir. |
| Win32 pencere, iletişim kutuları | App | `winit` + `rfd` | Taşınabilirlik kazanılır. |
| Dear ImGui (docking) | kök, App, Editor | `imgui` (imgui-rs) **veya** `egui` | imgui-rs'nin bakım durumu dalgalı ve docking desteği özellik bayrağına bağlı: güncel sürümü kullanmadan önce kontrol edilmeli. egui ile panel kodunun (~3300 satır) tamamı yeniden yazılır. |
| ImGuizmo | kök | `transform-gizmo` (egui ile) | imgui-rs için olgun bir karşılık bilmiyorum. |
| cgltf | Assets | `gltf` crate | Olgun; gömülü doku ve bufferView desteği var. |
| stb_image | Assets | `image` crate | Olgun. |
| **C++ betik sistemi** (MSVC ile DLL derleme + sıcak yükleme, SEH ile çökme yakalama) | Scripting | — | **En büyük engel.** Kullanıcı betikleri C++ ile yazılıyor. Rust'ta kararlı bir dylib ABI'si yok. Seçenekler: (a) betikler C++ kalır, Rust motor C ABI sunar; (b) betik dili Rust olur ve `extern "C"` ile sıcak yükleme yapılır (panik yakalanabilir, ama erişim ihlali yakalanamaz); (c) WASM (wasmtime) veya Lua (mlua). Her seçenek mevcut `Scripts/*.cpp` dosyalarını ve SDK'yı değiştirir. |

## 4. Değerlendirme: Rust'a geçmeli mi?

**Önerim: Aşama 3'ü (katmanlı refaktör) C++'ta yapmak. Rust'a tam geçişi şimdi önermiyorum.**

Gerekçeler:

- **Maliyet:** Yaklaşık 22 bin satır ve iki grafik arka ucunun yeniden yazılması gerekir. Doğrulanmış konsol testleri (fizik, düzenleyici, oyun, betik, grafik, varlık) da yeniden yazılmalı. Aşama 4–5 (sahne → kod, oyun dışa aktarma) aylarca gecikir.
- **Betik sistemi bozulur:** "Sahne → derlenebilir C++ kodu" kararı ve C++ betik SDK'sı doğrudan C++'a dayanıyor (§3). Rust'ta bu kararların yeniden alınması gerekir.
- **ImGui ve ImGuizmo ekosistemi:** Düzenleyicinin en büyük parçası. Rust'taki karşılıkları ya daha az olgun ya da tümden yeniden yazım istiyor.
- **Rust'ın getirisi** (bellek güvenliği, cargo, kolay test) en çok CPU tarafındaki saf modüllerde (geometri, fizik, serileştirme) hissedilir. Bu modüller zaten testli ve şu an sorun çıkarmıyor.

**Rust yine de istenirse en az riskli yol** (kullanıcı kararı gerektirir):

1. Önce Aşama 3'ü C++'ta yapmak. §2'deki döngüler kalkınca modüller ayrı ayrı taşınabilir hale gelir. Bu adım her iki durumda da gerekli.
2. Rust'ı ayrı bir dizinde (ör. `NebulaRust/`, cargo workspace) ve bağımsız başlatmak. Taşıma sırası katman sırasıyla, yapraktan köke:

   | Sıra | İçerik | Satır | Doğrulama |
   |---|---|---|---|
   | 1 | `nebula-math` + `nebula-geometry` | ~1,2 bin | Mevcut testlerle birebir sayı karşılaştırması: hacim, eylemsizlik. |
   | 2 | `nebula-scene` + `nebula-assets` | ~2,7 bin | Aynı `.nscene` / `.nobject` dosyaları iki tarafta birebir okunup yazılmalı. |
   | 3 | `nebula-physics` + `nebula-gameplay` | ~1,3 bin | Fizik testlerindeki enerji ve momentum değerleri bit düzeyinde karşılaştırılır (f64 ve aynı işlem sırası). |
   | 4 | Grafik arka uçları + PBR + post-process + simülasyonlar | ~7,4 bin | gfx_test'teki piksel geri okuma değerleri. |
   | 5 | Düzenleyici ve uygulama | ~7 bin | En pahalı adım; arayüz kitaplığı kararı burada verilir. |

3. Karma yol (C++ uygulama + Rust statik kütüphane, `cxx` crate ile): MSBuild ve cargo'nun birlikte kullanılmasını gerektirir. Derleme karmaşıklığı artar ve tek dilde kalmaya göre bakım yükü yüksektir. Yalnızca belirli bir modül Rust'tan gerçekten fayda görecekse düşünülmeli.

Ortam: Bu makinede `cargo 1.99.1` ve `rustc 1.99.1` kurulu.
