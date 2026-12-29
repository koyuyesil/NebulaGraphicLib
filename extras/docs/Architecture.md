# Nebula Engine Refactor Blueprint (Modular, Deterministic, Extensible)

Bu doküman, mevcut küçük render-centric iskeleti; uzun vadede sürdürülebilir, modüler, test edilebilir ve yüksek performanslı bir oyun engine mimarisine dönüştürmek için hedef mimariyi tanımlar.

> Kapsam: Tasarım + refactor planı. Kod tabanını tek seferde kırmadan, katmanlı ve aşamalı geçiş önerilir.

> Hesaplamaların kaynakları (hesaplama → dosya → kaynak): [MatematikselModeller.md](MatematikselModeller.md).

---

## 1) Yeni Engine Mimarisi

### 1.1 Yüksek seviye modül sınırları

- **Engine.Foundation**
  - Primitive tipler, hata modeli (`Result`/`Expected`), assertion, küçük yardımcılar.
- **Engine.Core**
  - Memory/allocators, logging, time, jobs, events, platform abstraction, reflection/serialization omurgası.
- **Engine.Math**
  - SIMD destekli vektör/matris/quaternion.
- **Engine.Graphics**
  - API-bağımsız renderer arayüzleri (RHI benzeri), render graph, shader/material/pipeline tanımları.
- **Engine.Graphics.Backends**
  - `Dx12`, `Vulkan`, `OpenGL`, `Metal` implementasyonları (dinamik yüklenebilir).
- **Engine.Asset**
  - Asset DB, import/cook pipeline, cache, streaming, hot reload.
- **Engine.Scene**
  - ECS + scene graph hibrit, prefab, transform hiyerarşisi.
- **Engine.Physics / Audio / Animation / Networking / Scripting**
  - Kendi API sınırlarına sahip, core ve asset ile kontrat üzerinden konuşan alt sistemler.
- **Engine.Runtime**
  - Oyun çalıştırma host’u; world update, system scheduling, play-mode lifecycle.
- **Engine.Editor**
  - Runtime’a IPC/command API ile bağlanan ayrı executable.
- **Engine.Tools**
  - Asset cooker, shader compiler, build orchestration.
- **Engine.Platform**
  - Windows/Linux/macOS spesifik implementasyonlar (window, file watcher, timing, threads, sockets).
- **Game.Runtime / Game.Content**
  - Oyun kodu ve içerik; engine’den net şekilde ayrılmış.

### 1.2 Binary stratejisi

- `Engine.*` modülleri ayrı static/shared library.
- `Editor` ve `Runtime` ayrı exe.
- Backendler ve pluginler için shared library (`.dll/.so/.dylib`) yükleme.
- Dar public API + PImpl ile ABI kırılmasını minimize etme.

---

## 2) Subsystem Dependency Grafiği

Katman prensibi: Yukarı katmanlar aşağıyı kullanır, yatay direkt bağımlılık minimumdur.

```text
Game.Content
   ↓
Game.Runtime ───────────────┐
   ↓                        │
Engine.Runtime              │
   ↓                        │
Engine.Scene ──→ Engine.Asset ──→ Engine.Core ──→ Engine.Foundation
   ↓              ↓             ↓
Engine.Graphics ←─┘         Engine.Math
   ↓
Engine.Graphics.Backends

Editor EXE:
Engine.Editor → Engine.Runtime.API (headless/control interface)
Engine.Editor → Engine.Asset / Engine.Scene / Engine.Graphics (tooling views)

Cross-cutting:
Engine.Platform impl only consumed via Engine.Core interfaces.
```

Kurallar:
- `Engine.Graphics.Backends` hiçbir şekilde `Engine.Scene` veya `Game.*` bilmez.
- `Engine.Asset` render backend bilmez; sadece resource descriptor üretir.
- `Engine.Editor` runtime internal type’larına include ile bağlanmaz; command/query API kullanır.

---

## 3) Runtime / Editor Ayrımı

- **Runtime EXE**
  - Deterministic tick, oyun simülasyonu, networking, render submission.
- **Editor EXE**
  - Asset browser, inspector, gizmos, scene editing.
  - Play-In-Editor için runtime’ı child process veya in-process sandbox host olarak başlatır.

İletişim modeli:
- Command bus (typed messages): `LoadScene`, `SpawnEntity`, `SetComponent`.
- Query API: `GetEntitySnapshot`, `GetAssetMeta`.
- Shared memory + ring buffer (yüksek bant genişliği), fallback TCP loopback.

Fayda:
- Editor crash runtime’ı düşürmez.
- Runtime shipping build editor kodu taşımaz.

---

## 4) Rendering Abstraction Planı

`IRenderBackend` daha güçlü bir **RHI sözleşmesi**ne evrilmeli:

- `IDevice`, `ICommandQueue`, `ICommandList`, `ISwapchain`
- `IBuffer`, `ITexture`, `IShaderModule`, `IPipelineState`, `IDescriptorSet`
- `RenderPass/FrameGraph` üstünde backend bağımsız scheduling

Prensipler:
- Resource handle’lar opaque (`BufferHandle`, `TextureHandle`).
- API objesi sızıntısı yok (`ID3D12*`, `GLuint` public API’de yok).
- Pipeline state immutable descriptor’dan üretilir.
- Shader reflection tool-time’da çıkarılır, runtime minimal metadata tüketir.

Backend değiştirme:
- Runtime başında backend plugin yüklenir.
- Capability query (`supportsMeshShader`, `rayTracingTier`) ile feature gating.

---

## 5) ECS Tasarım Önerisi

Hibrit yaklaşım:
- **Data-oriented ECS** (hot path): transform, renderable, physics body, animation state.
- **Scene graph** (authoring/view): parent-child, editor hierarchy.

Detay:
- Archetype/chunk tabanlı depolama (SoA).
- System scheduling declarative:
  - `Read<Transform>, Write<WorldMatrix>` gibi erişim imzası.
- Structural changes deferred (command buffer) -> frame sonunda apply.
- Stable `EntityId` + generation counter.

Determinism:
- Fixed tick simulation.
- System order explicit, hash’lenmiş schedule kaydı.

---

## 6) Asset Pipeline Mimarisi

Akış:
1. Source asset (`fbx/png/wav`) import.
2. Importer canonical ara formata çevirir.
3. Cooker platform/backend hedefi için optimize binary üretir.
4. Asset DB GUID + dependency graph ile ilişkilendirir.
5. Runtime resource cache üzerinden async stream eder.

Bileşenler:
- `AssetDatabase` (GUID, type, version, deps, tags).
- `AssetCompiler` (incremental build; content hash).
- `AssetStreamer` (IO thread + decompress thread + GPU upload queue).
- `HotReloadCoordinator` (asset swap + dependency invalidation).

---

## 7) Memory Yönetim Stratejisi

Allocator katmanları:
- **Frame allocator**: transient per-frame data (auto reset).
- **Pool allocator**: küçük sabit boyut objeler.
- **Linear arenas**: load-time batch allocation.
- **Persistent heap**: uzun ömürlü nesneler.
- **GPU allocators**: upload/default/readback heap policy.

Kurallar:
- Ownership açık: `unique_ptr` default, shared ownership sadece gerekliyse.
- Hot reload edilen kaynaklar için indirection table + generation handle.
- Leak detection + allocation tagging + memory budget dashboard.

---

## 8) Threading Modeli

- **Main/Game thread**: input, gameplay orchestration, high-level world tick.
- **Job worker pool**: ECS systems, animation blend, culling, asset decode.
- **Render thread**: render graph compile + command recording.
- **RHI/GPU submission thread** (opsiyonel backend bazlı).
- **IO thread(s)**: file streaming.

Senkronizasyon:
- Lock-free MPSC queue where possible.
- Double/triple buffering of frame data.
- Fine-grained jobs + work stealing.
- False sharing önlemek için cache line padding.

---

## 9) Plugin / Mod Sistemi

Plugin türleri:
- Engine plugin (render pass, importers, editor tools).
- Gameplay plugin/mod (script/native).

Manifest örneği:
- Name, version, engine ABI version, permissions, dependencies.

Sandbox yaklaşımı:
- Script modları için capability-based API.
- Native pluginler için sınırlı C API boundary + watchdog + crash isolation (process boundary opsiyonu).

---

## 10) Hot Reload Sistemi

Hot reload hedefleri:
- Shader/material.
- Script assembly/chunk.
- Asset data.
- (Sınırlı) native gameplay module.

Güvenli swap:
- Versioned handles.
- Quiescent point’te resource pointer swap.
- Eski kaynak deferred destroy queue’da GPU fence sonrası silinir.

Risk azaltma:
- Raw pointer yerine handle/reference indirection.
- State migration callback (`OnBeforeReload`, `OnAfterReload`).

---

## 11) Serialization / Versioning Yapısı

- Format: binary + debug için JSON view.
- Schema version + per-component version.
- Forward/backward compat için migration table.
- Deterministic field ordering.
- Networking ve savegame için aynı temel serializer, farklı policy katmanı.

GUID ve kimlik:
- Asset GUID (128-bit), Entity GUID (scene scope + optional global).

---

## 12) Networking Mimarisi

- Snapshot interpolation/rewind.
- Replication graph (ilgi alanı yönetimi).
- Deterministic sim gerekiyorsa lockstep opsiyonu (RTS türleri için).
- RPC + state replication ayrımı.

Katmanlar:
- Transport abstraction (UDP/ENet/Steam vb. değiştirilebilir).
- Net serialization packed/bitstream.
- Prediction + reconciliation hooks ECS sistemlerine entegre.

---

## 13) Build Sistemi Önerisi

- CMake + presets + toolchain files.
- Modül bazlı targetlar (`Engine.Core`, `Engine.Graphics`, ...).
- Unity build opsiyonel (default kapalı; CI’da ölçümlü).
- PCH sadece stabil, düşük churn header setiyle sınırlı.
- Incremental asset build ile code build ayrıştırılmış pipeline.

CI:
- Build matrix (Win/Linux/macOS).
- Backend bazlı smoke test.
- Serialization compatibility test.

---

## 14) Refactor Sırası (Aşamalı Geçiş)

1. Mevcut bağımlılık haritasını çıkar (include + link).
2. `Engine.Core` sınırını tanımla; logging/time/memory abstraction taşı.
3. Platform çağrılarını `Engine.Platform` altında topla.
4. Renderer API’yi RHI handle tabanlı hale getir.
5. Asset GUID + database omurgasını ekle.
6. Runtime loop’u fixed timestep deterministik scheduler’a geçir.
7. ECS çekirdeğini entegre et (önce transform/renderable).
8. Editor/runtime process ayrımını yap.
9. Hot reload coordinator + file watcher.
10. Plugin manifest/loader + ABI policy.
11. Networking/physics/audio gibi sistemleri modüler taşı.
12. Legacy global state temizliği + performans tuning.

---

## 15) Riskli Legacy Alanlar

Mevcut repo özelinde:
- Backend seçimi compile-time’a gömülü kalma riski.
- Resource tiplerinin render backend detaylarına fazla yakın olması.
- Application katmanında platform + engine yaşam döngüsünün iç içe olması.
- Command buffer’ın sadece draw odaklı kalıp compute/copy geçişlerinde yetersizleşmesi.

---

## 16) Performans Darboğazı Adayları

- CPU->GPU sync noktaları (map/unmap, fence wait).
- Tek thread command recording.
- Küçük draw call patlaması (batching/instancing eksikliği).
- Asset upload sırasında render thread bloklanması.
- ECS’de cache-miss yüksek component erişimi.

---

## 17) Anti-pattern Tespiti (Kaçınılacaklar)

- God object `Engine` singleton.
- Her yere açık global event bus.
- Backend specific type’ların public header’lara sızması.
- Ownership belirsiz ham pointer zincirleri.
- Editor kodunun shipping runtime içine derlenmesi.
- Script/runtime boundary’de kontrolsüz reflection.

---

## 18) Örnek Klasör Yapısı

```text
/engine
  /foundation
  /core
  /math
  /graphics
    /include
    /src
    /rendergraph
  /graphics_backends
    /dx12
    /vulkan
    /opengl
    /metal
  /asset
  /scene
  /physics
  /audio
  /animation
  /networking
  /scripting
  /platform
    /windows
    /linux
    /macos
  /runtime
  /editor
  /tools
/game
  /runtime
  /content
/tests
/docs
```

---

## 19) Örnek Interface / Backend Ayrımı

```cpp
// Engine.Graphics (public)
struct BufferDesc { size_t size; BufferUsage usage; };
using BufferHandle = Handle<struct BufferTag>;

class IRenderDevice {
public:
    virtual BufferHandle CreateBuffer(const BufferDesc&) = 0;
    virtual void DestroyBuffer(BufferHandle) = 0;
    virtual ~IRenderDevice() = default;
};

// Engine.Graphics.Backends.Vulkan (private)
class VulkanRenderDevice final : public IRenderDevice {
    // VkDevice, VmaAllocator vb. sadece burada görünür
};
```

Bu ayrım compile-time dependency ve include hell’i dramatik azaltır.

---

## 20) Uzun Vadeli Ölçeklenebilirlik Stratejisi

- API stability policy (semver + deprecation window).
- Modül başına owner + code stewardship.
- Perf budget per subsystem (CPU ms, GPU ms, memory MB).
- Golden scene benchmark + regression gating.
- Telemetry-first yaklaşım (frame markers, allocator stats, IO latency).
- “No hidden dependency” kuralı: her yeni modül dependency review’dan geçer.
- Dokümantasyon yaşayan artefact: ADR (Architecture Decision Record) zorunlu.

---

## Modern Engine’lerden İlham (Kopya Değil)

- **Unreal-benzeri:** güçlü toolchain + reflection destekli editor üretkenliği.
- **Unity-benzeri:** component tabanlı iş akışı ve hızlı iterasyon.
- **idTech-benzeri:** performans ve render pipeline disiplini.
- **Source-benzeri:** modifiye edilebilir gameplay katmanları.
- **Godot-benzeri:** modülerlik ve açık sınırlar.
- **Frostbite-benzeri:** data-driven pipeline + büyük ölçek tooling.

Bu projede hedef; bu yaklaşımların dengeli sentezi: küçük public API, güçlü backend abstraction, deterministik runtime, ve uzun vadeli bakım kolaylığı.

---

## Uygulanan durum (sahne + fizik + düzenleyici katmanı)

Blueprint'in ilk somut adımı; tek `main()` içindeki görüntüleyici katmanlara ayrıldı:

| Katman | Dosyalar | Görev |
|---|---|---|
| `Engine/Scene` | `Scene.h/.cpp` | Varlık + isteğe bağlı bileşenler (Transform, MeshRenderer, RigidBody, Rotator, Trail) ve `SceneEnvironment` (dünya ayarları: ortam, yerçekimi, zaman adımı). Grafik API'sinden ve arayüzden bağımsız. |
| `Engine/Physics` | `PhysicsWorld.h/.cpp` | Rijit cisim öteleme dinamiği: düzgün yerçekimi + Newton kütleçekimi, hız-Verlet, sabit adım + biriktirici, enerji/momentum ölçümü. |
| `Engine/Simulation` | (mevcut) | GPU simülasyonları: N-cisim, Kerr ışın izleme, kütleçekim dalgası. |
| `Game.Runtime/App` | `AppSettings`, `Win32Window` | settings.json, işletim sistemi penceresi. |
| `Game.Runtime/Rendering` | `ViewerRendering` | Malzeme/efekt ayarları, shader sabitleri, mesh önbelleği, görünüm modlarıyla çizim. |
| `Game.Runtime/Editor` | `EditorPanels`, `OrbitCamera`, `EntityFactory`, `ProjectAssets` | Hiyerarşi, Özellikler, Sahne ayarları, fizik denetimi (Oynat/Duraklat/Durdur), hazır nesneler, projedeki sahne listesi, model içe aktarma. |
| `Game.Runtime/Example.cpp` | | Ana döngü, girdi, ana menü; Simülasyon/Efekt/Grafik pencereleri. |

Yeni bir nesne özelliği eklemek: `Scene.h`'de bileşen yapısı (yalnızca veri) → onu işleyen sistem (`PhysicsWorld` gibi) →
`EditorPanels.cpp`'de Özellikler penceresine çizimi ve "Bileşen ekle" menüsüne kaydı.

Sıradaki adımlar: çarpışma (şekil bileşenleri + temas çözümü), dönme dinamiği (eylemsizlik tensörü, açısal momentum),
sahne kaydetme/yükleme (serileştirme), görüntü alanında fareyle nesne seçimi, model dosyası yükleme.

## Simülasyon modları ve düzenleyici (Hazel düzeni)

**İki mod** (`SceneEnvironment::mode`, sahne başına; menü çubuğunda "Mod"):

| | Fizik modu (kesin) | Oyun modu (yaklaşık yöntem) |
|---|---|---|
| İntegratör | Hız-Verlet | Yarı örtük Euler |
| Çarpışma tespiti | Olay güdümlü: temas anı adım içinde polinom kökü olarak bulunur | Ayrık: adım sonunda iç içe geçme |
| Çarpma | Newton çarpma yasası + momentum; sahne başına e | Ardışık dürtüler; nesne başına e, μ (Box2D karışımı) |
| Dinlenen temas | Signorini koşullu LCP (Baraff 1994), Zeno limiti | Baumgarte düzeltmesi + izin verilen pay |
| Enerji | K + U + dağılan hesabı tutulur | Tutulmaz |

Kaynaklar `src/Engine/Physics/PhysicsWorld.h` başındadır. Bileşen: `ColliderComponent` (küre, sonsuz düzlem).

**Düzenleyici** (ImGui v1.92.8-docking + ImGuizmo):
- Kenetlenen pencereler; ortadaki "Sahne" penceresi post-process çıktısını ekran dışı hedeften gösterir
  (`IRenderBackend::GetRenderTargetUITexture`: D3D11 SRV / OpenGL doku adı; OpenGL'de v çevrilir).
- Fareyle seçme CPU'da ışın–üçgen (Möller–Trumbore) ile: iki API'de aynı sonuç, GPU geri okuması yok.
- Q/W/E/R tutamaçları ImGuizmo ile; matris düzeni (sütun-öncelikli, T·Rz·Ry·Rx·S) bizimkiyle aynıdır.
- Sahne dosyası `.nscene` (`SceneSerializer`): satır tabanlı metin, `%.17g` ile bit bit geri dönüş.
- İstatistik: kare başına çizim çağrısı / compute dispatch (`Renderer::GetLastFrameStats`).

## Oyun mantığı katmanı ve düzenleyici geçmişi

**Oyun mantığı** (`src/Engine/Gameplay/GameplaySystem`): grafik API'sinden ve arayüzden bağımsız; girdi `GameInput` ile gelir
(klavye, gamepad veya yapay zekâ aynı yoldan). Kare sırası: girdi → kuvvet (`PrePhysics`), fizik adımları, tetikler ve kurallar
(`PostPhysics`); yalnız Oynat sırasında çalışır, Durdur sahneyi Oynat anına döndürür.
- `PlayerControllerComponent`: yatay itme kuvveti (N), zıplama dürtüsü (N·s; yalnız zemin sınaması olumluyken), düşme sınırı, kamera takibi.
- `PickupComponent`: tetik küresi örtüşmesiyle toplanır, puan eklenir.
- Fiziğe yalnız fiziksel büyüklüklerle girilir: `RigidBodyComponent::externalForce` (her iki mod; fizik modunda kesin),
  `drag` = karesel hava direnci (yalnız oyun modu; yaklaşık yöntem).
- Yeni oyun bileşeni eklemek: Scene.h'de veri yapısı → GameplaySystem'de davranış → SceneSerializer'da bir satır → EditorPanels'te çizici.

**Geri al / yinele** (`Game.Runtime/Editor/EditorHistory`): sahnenin tamamının metin anlık görüntüsü (memento). Düzenleme
durulunca değişiklik varsa tek adım kaydedilir; bu yüzden yeni bileşenler ek iş gerektirmeden geri alınabilir. Nesne kimlikleri
dosyaya yazıldığı için geri almada seçim korunur. Pencere başlığındaki `*` kaydedilmemiş değişikliği gösterir.

**Nesne rengi**: `MeshRendererComponent::useColor/color`; kapalıyken Efekt ayarlarındaki ortak renk kullanılır.

## Betikler (C++), 3B model içe aktarma ve komut sistemi

**C++ betikleri** (`include/NebulaScript.h`, `src/Engine/Scripting/`): oyun kodu `Scripts/*.cpp` içinde yazılır, makinedeki
Visual Studio derleyicisiyle (MSVC, `vswhere` ile bulunur) tek bir DLL'e derlenir.
- Betik `Script` sınıfından türer, `NEBULA_SCRIPT(Ad)` ile kaydedilir; `OnCreate`, `OnUpdate(dt)`, `OnDestroy`.
- DLL ile motor arasında yalnız C ABI vardır (`NebulaHost` işlev tablosu, sürüm numarası): derleyici ayarı veya STL sürümü
  farkı motoru bozmaz. Betik sahneye yalnız bu tablodan erişir; kuvvet ve dürtü fiziğe verilir (F = m a, J = m Δv).
- Kare sırası: `GameplaySystem::PrePhysics` (girdi, kuvvetler sıfırlanır) → **betikler** → fizik → `PostPhysics`.
- Bir betik çökerse (erişim ihlali vb.) SEH ile yakalanır, yalnız o örnek durur, Konsol'a yazılır; düzenleyici çalışmaya devam eder.
- **Sıcak yükleme**: her derleme benzersiz adlı DLL üretir (yüklü olan kilitlidir). Başarılı derlemede örnekler `OnDestroy` ile
  kapatılır, eski DLL boşaltılır, yenisi yüklenir; oynarken örnekler bir sonraki karede yeni kodla yeniden oluşur.
- Kod penceresi: dosya listesi, düzenleyici (Consolas), Kaydet (Ctrl+S, kaydedince derle), Derle (Ctrl+B); derleme hatasına
  tıklamak dosyayı açıp satıra gider. Konsol: betik günlüğü ve derleme iletileri. Açılışta betikler arka planda derlenir.
- Sahne dosyası: `script "Sınıf" etkin`. Örnek sınıflar: `example/AyGorevi/Scripts/Ornekler.cpp`.

**3B model içe aktarma** (`src/Engine/Assets/ModelImporter`, `Game.Runtime/Editor/ModelLibrary`): Wavefront OBJ (çokgenler
yelpaze üçgenlemesiyle, kenarlar çokgen çevresi; negatif dizinler) ve glTF 2.0 (`.gltf`, `.glb`; cgltf, MIT). glTF düğüm ağacı
dünya matrisleriyle düzleştirilir, determinantı negatif dönüşümde sarma yönü çevrilir. Mesh adı `model:<yol>`; yol çalışma
klasörüne göreli yazılır, sahne açılınca eksik modeller dosyadan yüklenir. Dosya → 3D model içe aktar (Ctrl+I) veya dosyayı
pencereye sürükleyip bırakma. Sınır küresi 5 cm–50 m dışındaki modeller Transform ölçeğiyle 1 m'ye getirilir (geometri değişmez).

**Komut sistemi** (`Game.Runtime/Editor/EditorCommands`): her eylem bir kez kaydedilir (kimlik, kategori, ikon, kısayol,
etkinlik/işaret koşulu, eylem). Menüler, komut paleti (Ctrl+Shift+P; Türkçe harfler katlanarak bulanık arama, son kullanılanlar
önce) ve Yardım → Kısayollar aynı kayıttan beslenir. İkonlar Windows'un vektör ikon fontundan (Segoe Fluent Icons / Segoe MDL2
Assets); font yoksa yalnız metin gösterilir. Sahne penceresinde sürüklemeden sağ tık bağlam menüsü açar. Son açılan sahneler
`recent_scenes.txt`.

---

# Uzay uçuşu, otonomi ve gezegen çizimi mimarisi (2026-12)

Uygulama sırası ve kabul ölçütleri: [Roadmap.md](Roadmap.md).

## 21) Proje ve klasör düzeni (güncel)

| Proje | Klasör | İçerik |
|---|---|---|
| NebulaEngine (static lib) | `src/Engine/**`, `src/Runtime/**` | Motor: matematik, sahne, fizik, yörünge, oyun mantığı, betik sistemi, grafik (RenderCore/Backends/Pbr), çalışma zamanı (kamera, sahne döngüsü, çizim köprüleri, HUD, menü, AI köprüsü) |
| NebulaEditor (exe) | `src/Editor/**` | Düzenleyici arayüzü, hazır sahneler (yalnız içerik), dışa aktarma |
| NebulaPlayerLib (static lib) | `src/Player/**`, `include/NebulaPlayer.h` | Oynatıcı: pencere, menü, bölüm geçişi, ayarlar, kayıt (`Nebula::RunGame`); `--check` ile penceresiz içerik denetimi |
| NebulaPlayer (exe) | `src/PlayerExe/Main.cpp` | Hazır oynatıcı: yalnız `RunGame`'i çağırır; tek tıkla dışa aktarmada kopyalanır |
| NebulaTests (konsol exe) | `tests/*.cpp` | Motor testleri: `NebulaTests` (hızlılar), `all`, `list`, `<ad>`; bkz. §27 |
| Betikler | `Scripts/*.cpp` → DLL | Yalnız göreve özgü kurallar ve metinler |
| Araçlar | `extras/tools/*.py`, `example/<Oyun>/Tools/` | SDK paketi ve test koşusu; oyunun varlık üretimi/dönüştürmesi, `extras/tools/nebula_gym/` (Python Gymnasium ortamı) |

**Yeniden kullanılabilirlik kuralı (CLAUDE.md):** Harita, sahne yerleşimi, görev kuralları ve metinleri içeriktir. Bunların
dışındaki her şey motora girer: kontroller, araç dinamiği, otomatik pilot, HUD öğeleri, efektler, LOD geçişleri, rota ve yörünge
hesapları, zaman hızlandırma, otonomi arayüzü. Betik bunları yalnız API üzerinden kullanır.

## 21b) SDK ve oyun projesi

Her oyun, motorun sürümlenmiş SDK'sına bağlanan kendi Visual Studio çözümüdür; düzenleyici bu projeyi yalnız açar. Motor
`NebulaGraphicLib/`, oyunlar `example/<Oyun>/` altındadır (ilk oyun `example/AyGorevi`); belgelerdeki `Scenes/`, `Scripts/`, `Missions/`
ve `Assets/` yolları oyunun klasörüne göredir. Motorun kendi `Assets` klasöründe yalnız temel şekiller (`shape_*`) durur.

```text
<Oyun>/                         NebulaSDK/ (kurulu: %LOCALAPPDATA%/NebulaSDK/0.1)
  <Oyun>.sln                      sdk.json, NebulaSDK.props      sürüm, derleyici, bağlantı ayarları
  game.json  (engineVersion)      include/                       NebulaPlayer.h, NebulaScript.h, NebulaScripts.props
  Nebula.props  → SDK'yı bulur    include/Nebula/                Engine ve Runtime başlıkları
  Source/Game.vcxproj, main.cpp   lib/x64/{Debug,Release}/       NebulaEngine.lib, NebulaPlayerLib.lib
  Scripts/Scripts.vcxproj         bin/                           NebulaEditor.exe, NebulaPlayer.exe
  Scenes/ Missions/ Objects/ …    templates/, Assets/Objects/    yeni proje şablonu, temel şekiller
```

- **Üretim:** motorun her Release derlemesi SDK'yı `%LOCALAPPDATA%`'ya kurar (`NebulaEditor` derleme sonrası olayı →
  `extras/tools/build_sdk.py --install --after-release`; Debug kütüphaneleri de derlenir). `NebulaBuildRoot` ile yapılan derlemeler kurmaz. `--install` olmadan paket `x64/NebulaSDK` altına çıkar (testler için). Sürümün tek kaynağı `include/NebulaVersion.h`.
- **SDK'nın bulunması** (`Nebula.props`): `Nebula.local.props` → proje içindeki `NebulaSDK/` → `NEBULA_SDK` → kurulu SDK.
  Düzenleyicinin bulduğu paket bu sıranın dışındaysa (ör. `x64/NebulaSDK`) yolu, proje oluşturulurken ve açılırken
  `Nebula.local.props`'a yazılır (`ProjectGenerator::EnsureSdkPath`); elle yazılmış dosyaya dokunulmaz.
  `NebulaUseSource=true` + `NebulaSourceDir` ile hazır `.lib` yerine motor projeleri derlenir.
- **İçerik dosyadır:** sahne kodda üretilmez; `Scenes/**/*.nscene` düzenleyicide değiştirilir. `Game.vcxproj` içeriği listeler,
  `NebulaContent.targets` her derlemede `<çıktı>/Game/` altına çıkarır (Assets aynı diskte sabit bağ), kaynaktan silineni
  çıktıdan da siler.
- **Editörün kaynakları** çıktısında tek klasördedir (`<çıktı>/Editor/`: temel şekiller, proje şablonları, betik API'si); klasör
  taşınınca da çalışır (`ProjectAssets::EditorResources`). Yeni projeye başlangıç nesneleri şablondan kopyalanır.
- Motorun kendi derleme ayarları `NebulaBuild.props` dosyasındadır.
- **Derleme kökü:** `NebulaBuildRoot` ortam değişkeni verilirse motor projeleri, `run_tests.py` ve `build_sdk.py` `x64/` ve `obj/`
  yerine oraya yazar ve oradan okur; deneme derlemeleri depodaki çıktıya karışmaz.
- **Görev sahnesi üreticisi** `example/AyGorevi/Tools/SceneBuilder`: yalnız `NebulaTests mission --generate [--force]` ile çalışır.
- **Sürüm uyumu:** 0.x'te ana ve alt sürüm aynı olmalı, 1.0'dan sonra SemVer. Uyumsuzlukta derleme (NEBULA003), oynatıcı
  ve düzenleyici açık hata verir (`GameProject::IsCompatible`).
- **Kütüphaneler `/GL` olmadan derlenir:** `/GL` nesneleri derleyicinin tam sürümüne bağlıdır, başka makinede bağlanmayabilir.
- **Betiklerin tek derleme yolu:** `ScriptCompiler`, `Scripts.vcxproj`'u MSBuild ile derler; dosya yoksa aynı ayarları
  (`NebulaScripts.props`) kullanan geçici bir proje üretir. Düzenleyici ve Visual Studio aynı sonucu verir.
- **Editör:** `ProjectGenerator` (şablondan proje, eksik VS dosyaları, "VS projesi olarak ver"), `ProjectManagerPanel`,
  `EditorUserData` (son projeler, dışa aktarma hedefi: makineye özel, `game.json`'a yazılmaz). Proje değişince düzenleyici
  `--project <klasör>` ile yeniden başlar.
- Yalnız x64. OpenGX dışındaki projelerde Win32 yapılandırması yoktur.

## 22) Koordinatlar ve duyarlık

- Dünya konumları `DVec3` (double). Çizim kameraya göreli yapılır (Cozzi & Ring §5.4): `FrameContext.origin` kameranın dünya
  konumudur, view yalnız dönme içerir, model ötelemesi `float(konum − origin)`.
- Gezegen öbekleri merkeze göreli (RTC): köşeler öbek merkezine göre float, merkez double.
- Derinlik: çoklu izdüşüm kesitleri (§6.4), uzak/yakın oranı 1000. Kesitler uzaktan yakına çizilir, aralarında derinlik
  temizlenir. Öğeler kesitlere **görüş derinliğiyle** atanır (izdüşüm düzlemleri derinlikte kırpar).
- Fizik çerçevesi (Aşama 4): eylemsiz çerçeve (Dünya–Ay sistemi), Güneş ve gezegenlerin gelgiti. Gök cisimlerinin dönmesi
  IAU kutup ve W açısıyla.

## 23) Fizik ve yörünge modülleri

```text
Engine/Physics
  PhysicsWorld            sabit adım, hız-Verlet (fizik modu), temas/çarpışma, arazi (CraterTerrain + ReliefMap)
  NBodyGravity            IGravityAccelerator ← CpuGravity | GpuGravity (Engine/Simulation)   (sahne: gravityBackend)
                          IBatchPropagator ← CpuBatchPropagator | GpuBatchPropagator; BuildMassiveTable
  CelestialFrame          gök çerçevesi: bir cisme (env.frameBody: Ay ya da Dünya) bağlı yerel ufuk çerçevesi; cisimle
                          döner ya da eksenleri epochJd'de sabittir (env.frameRotating); gök cisimleri, Güneş, yıldızlar ve
                          ω, ω̇ tarihten (Ephemeris + IAU dönme modeli); PhysicsWorld dönen çerçeve ivmelerini uygular
                          (Coriolis hız-Verlet içinde örtük ve kapalı biçimde çözülür). Çekiciler (Attractors: merkez + kütleli
                          gök cisimleri, Laplace etki alanı), DominantAttractor, OrbitStateAbout (baskın cisme göre r, v)
  Ephemeris               JPL düşük duyarlıklı konumlar, IAU WGCCRE dönme modelleri, GM: JPL DE440
  CelestialBodies         gök cisimleri kurulumu (Ay ve Dünya merkezli sahneler ortak): AddSkyBodies (merkez dışı efemeris
                          cisimleri: model, gök bileşeni, kinematik kütle, işaret), AddCenterBody (yükseklik haritalı küre
                          çarpıştırıcısı + "planet:<ad>" öbekli LOD yüzeyi; dönmeyen çerçevede yönelim tarihten),
                          AddTerrainSurface (var olan cisme aynı arazi; Artemis II sahnelerinde Ay),
                          ModelToBodyFrame. Arazi ve PlanetRenderer cismin dönüşünü kullanır (CraterTerrain::SetOrientation)
  EphemerisKernel         JPL DE440 kesiti (Assets/Ephemerides/*.neph; env.ephemeris, varsayılan boş). Ephemeris::Use etkin
                          kesiti seçer (CelestialFrame::Update uygular); aralık dışında düşük duyarlıklı formüller
  Oblateness              J2 çekimi (env.oblateness, varsayılan kapalı); CelestialFrame kutup yönünü yazar, PhysicsWorld ve
                          NBodyPropagator aynı işlevi kullanır; açıkken yapay uydular Orbital/SatelliteEphemeris'ten
  TimeWarp                fiziksel kademe 1–100× (aynı h, kare başına çok adım, gerçek süre bütçesi) | ray kademesi
                          1000–100 000× (tek çekicide kesin Kepler; birden çok çekici ya da J2'de uyarlamalı N-cisim, aynı
                          kuvvet modeli; araçların birbirini çekmesi yok). Çıkış: itki, düzgün alan,
                          direnç, baskın cismin yüzeyine yakın yeriberi.
                          SceneRuntime sahiplenir; F5 / F6 (KeyLayout). Yüzeye inen yolda ray ancak varışa minTimeToSurface kala bırakılır, HUD: DrawTimeWarpHud
Engine/Vehicle
  PilotAssist             hedef seçimi (Tab, işaretli nesneler uzaklık sırasıyla), otomatik yönelim kipleri (SAS, ileri/geri,
                          normal, radyal, hedef, göreli hızı sıfırla, manevra; özeksenli hız sınırlı denetim, Wie §7.3),
                          yörünge özeti (yeriberi/yeröte, Kepler.Apsides), göreli durum ve en yakın geçiş, Lambert aktarım
                          planı (uçuş süresi taraması, en az Δv1+Δv2, yüzey açıklığı denetimi; her kare sabit varış noktasına
                          yeniden çözülür, yakında göreli hızı sıfırlama). Plan modeli iki cisimdir; N-cisim atışı Aşama 7.
                          SceneRuntime sahiplenir; betik API v5 (hedef, yönelim, yörünge, plan, çift duyarlık konum)
  TrajectoryForecast      haritadaki rota: N-cisim yolu, yapılmamış manevranın dürtüsel eşdeğeriyle; yalnız yol bir cismin etki küresine girerse.
                          TrajectoryForecaster saklar, itkisiz uçuşta yeniden çözmez. Çizim: Runtime/UI/MapOverlay
  RouteMonitor            hedefli yakın geçişin izlenmesi: güdüm ızgarasında 120 s × zaman hızında bir ve itkiden 3 s sonra yeniden öngörü;
                          5 km'lik sapma, yitirilen geçiş ve dönüş bildirimi. Kurtarma seçenekleri: Orbital/RescuePlanner. Panel: Runtime/UI/RoutePanel.
                          İstek `VehicleCommand::rescue`, gözlem `VehicleObservation::route*`: insan, betik, otonomi ve dış yapay zekâ aynı yolu kullanır
  OblatePrediction        güdüm için J2'li serbest uçuş öngörüsü (giriş açısı, karşı apsis); EntryTargeting ve ApsisManeuver kullanır
  RendezvousGuidance      otonom yaklaşma ve kenetlenme (O): CW aktarımı bekleme noktasına (kapalı döngü, sabit varış),
                          kayma eğimi (Hablani, Tapper & Dana-Bashian 2002), son yaklaşma; çıkış kazanılacak hız v_g (Battin
                          §14). PilotAssist sahiplenir; betik API: StartRendezvous / StopRendezvous / RendezvousState
Runtime/UI/PilotHud           seyir küresi (yerel ufka göre gök/yer, yunuslama basamakları, pusula; ileri/geri, normal, radyal,
                              hedef, manevra, güdüm işaretleri), irtifa ve dikey hız bantları, dönme hızı çubukları; uçuş/
                              yörünge paneli; hedefe göre konum (üstte/altta, ileride/geride, normal), LVLH yan ve üst
                              görünüm (CW itkisiz öngörü, otopilot planı, koridor), yörünge eşleştirme tablosu, kenetlenme
                              artı işareti; 3B'de LVLH basamak çizgileri, Lambert rotası; PFD düzeni (Orion), Pe/Ap işaretleri,
                              üstten yörünge panosu; kokpitte (V) üç ekran birimi DU1 PFD, DU2 ortak (yörünge, uçuş,
                              eşleştirme, kenetlenme, görev yayı), DU3 sistemler (yakıt/Δv, RCS düzeyleri, Güneş/gölge);
                              sayfalar çerçeve tuşlarıyla (CockpitDisplays, oyuncuda tutulur)
Runtime/UI/CelestialHud       gök cismi işaretleri (yakında yüzeyden irtifa), her cismin geometrik ufuk çemberi
Engine/Scene TrailComponent   iz referans cisme göre saklanır; eğrilik uyarlamalı akışlı sadeleştirme (Opheim 1982), canlı baş
Engine/Scene OrbitLineComponent  baskın çekiciye göre anlık Kepler koniği (SceneView çizer; Orbital/OrbitPath örnekler)
Engine/Math/CelestialMath.h   ekvatoral → yerel ufuk dönüşümü (yıldızlar ve gök çerçevesi ortak)
Engine/Scene AtmosphereComponent  gök cisminin atmosferi (elipsoit, Rayleigh/Mie katsayıları); CelestialBodies Dünya'ya ekler
Engine/Graphics/Pbr/AtmosphereShaders.h  tek saçılma (Nishita 1993) HLSL/GLSL ortak gövde: yüzeyde havadan perspektif ve güneş
                              geçirgenliği, tam ekran gökyüzü (O'Neil 2005): tek geçiş, L_in + hedef × T (BlendMode::DualSource); opaklardan sonra,
                              ilk saydamdan önce, yalnız örtülmeyen piksellerde (RenderState::markCovered şablonu).
                              Güneş geçirgenliği tablosu (Bruneton 2008) PbrRenderer'da CPU'da bir kez hesaplanır, kare dokusu
                              t9 / u_AtmoLut. PbrSceneRenderer kameraya en yakın atmosferli cismi seçer (kare sabitleri 40..44)
Engine/Graphics/PostProcess  otomatik pozlama (SceneEnvironment.autoExposure): LogLum (1/16) → 64 kutulu histogram → uyum
                              (1×1 RGBA32F, ping-pong). Sonuç log2 E ön pozlama olarak kare dokusu t10 / u_Exposure; PBR yüzeyi
                              (kare sabiti 45.x), yıldızlar ve gökyüzü çarpar. Oyuncu/düzenleyici PostProcessChain::Exposure →
                              PbrSceneRenderer::SetExposure ile bağlar
Engine/Scene AtmosphereComponent.cloudMap  bulut katmanı (örtü haritası, yükseklik, albedo): PbrSceneRenderer dokuyu ve
                              dünya → gövde dönüşümünü (reliefFrame · Rᵀ) verir; kare dokusu t11 / u_Clouds, sabitler 46..49.
                              PBR yüzeyi kabuğu görüş ve güneş ışınıyla keser (bulut önde, yerde bulut gölgesi)
Engine/Graphics/Pbr AerialShaders  havadan perspektif ve gökyüzü tablosu (PbrRenderer::RenderAerial, t16 / u_Aerial): kamera, Güneş ya da
                              atmosfer değişince yeniden üretilir; yüzey ve gökyüzü gölgelendiricisi ışın yürütmek yerine okur
Engine/Graphics/Pbr CloudShaders/CloudNoise  kalınlıklı bulutlar (CloudMode Layered/Volumetric; oyuncu ayarı PlayerSettings::clouds):
                              PbrRenderer::RenderClouds sahneden önce yarım çözünürlüklü görüntü + gölge haritası üretir (t15 / u_CloudLayer);
                              yüzey ve gökyüzü gölgelendiricisi uzaklığa göre bindirir. Gürültü ilk gerektiğinde arka planda üretilir
Engine/Core/ComputeBackend.h   Cpu | Gpu seçimi (Scene ve Physics ortak kullanır)
Engine/Simulation/GpuGravity   fp64 compute (D3D11 cs_5_0 + GL 4.3); 1/√x Newton–Raphson ile çift duyarlıkta
Runtime/Scene/GpuComputeBinding  GPU hesaplayıcısını grafik cihazının ömrüne bağlar (oyuncu ve düzenleyici)
Runtime/Scene/SceneHandoff  bölüm devri (açık dünya): canlı araç/enkaz durumu eylemsiz çerçeve üzerinden sonraki
                          bölümün sahnesine; konuklar Kepler ile canlı ana; saat sürer (PhysicsWorld::SetTime);
                          oyuncu aynı görev paketindeki "Sonraki bölüm"de yükleme ekranı göstermeden kullanır;
                          yakalama senaryosu "continueAt" ile denenir; test: handoff
Engine/Gameplay/MissionTimeline  görev olayları (mission.json "timeline"), MET, algılayıcılar (Done/Off/Missed)
Engine/Gameplay/AutonomyTimeline  otonom görevler (yanma yönelimi, ateşleme, motor kesme, kuyruk Güneş'e, dönüş düzeltmesi) aynı çizelgede
Runtime/UI/MissionTimelineHud  ekranın altında yayvan görev yayı (yayın tarzı aşama göstergesi)
Runtime/UI/SeparationCallouts  ayrılan katın üstünde "<ad> ayrıldı" yazısı (kılavuz çizgi, ince yazı, iki kez yanıp söner);
                          aracın görünen adı bağlı katlara göre (StageSpec::stackLabel, Nebula::DisplayName)
Engine/Orbital/OrbitSelection  yörünge çizim kuralları: her yörünge tam (kapalı) koni; gezegen Güneş'e, doğal uydu ana
                          gezegene (efemeris), yapay uydu/araç baskın çekiciye göre. Gösterim kipi (oyuncu ayarı
                          OrbitDisplay): kapalı / yalnız seçili hedef (Tab) / tümü (gök cisimleri + işaretli nesneler).
                          Oyuncunun aracının yörüngesi normal görünümde çizilmez (harita görünümünde çizilir). Tüneller
                          (OrbitTunnel, RouteTube) kütüphanede durur, çizimi varsayılan kapalı (ViewParams::drawTunnels)
Runtime/UI/HudWidgets     tıklanabilir gösterge düğmesi (HudButton) ve ortak fare durumu (HudInput): göstergedeyken kamera dönmez, sahneye tıklanmaz.
Runtime/UI/ViewToolbar    sağ alt araç çubuğu: gösterim uzaklığı, yörünge çizgileri, harita, gök haritası, tuşlar. Eylemi RunGame uygular (tuşla aynı yol).
MapCameraMode             harita kamerası (Home): yıldızlara sabit, yörüngeyle dönen, dışarıdan izleyen; eksenler OrbitCamera::framed ile verilir.
Runtime/Camera/MapView    harita görünümü (F3; odak seçimi: MapFocusOptions, SelectMapFocus): kamera baskın çekicinin merkezine, yörünge normalinden 30° eğik; kadraj
                          yeröte yarıçapı ve görüş açısından; aracın, seçili hedefin (ve "tümü"nde diğerlerinin) yörüngesi
Engine/Orbital
  Kepler                  evrensel değişkenlerle yayılım (Curtis §3.7, Alg. 3.3–3.4), öğeler → durum (Alg. 4.5)
  RelativeMotion          hedefin LVLH çerçevesi, Clohessy–Wiltshire durum geçişi ve iki itkili hedefleme (Curtis §7.2–7.5),
                          yörünge parametre karşılaştırması (göreli eğim, faz, Δa, düğüm, düzlem Δv)
  OrbitPath               anlık koninin örnekleri (elips: eksantrik anomali; hiperbol: etki alanına kadar; Curtis §2.6)
  OrbitalElements         (planlı) durum → yörünge öğeleri (Curtis Alg. 4.2)
  Lambert                 evrensel değişkenlerle tek turlu Lambert (Curtis Alg. 5.2; z ikiye bölmeyle, 180° üstü aktarım
                          referans normalle); çok turlu Izzo 2015 Aşama 7'de
  TrajectoryPropagator    toplu ileri benzetim: Physics/NBodyGravity IBatchPropagator üstüne rota katmanı
  ManeuverPlanner         ideal rota: Lambert başlangıcı + atış yöntemi (diferansiyel düzeltme), B-düzlemi hedefleme
  RouteDeviation          sapma rotası, en yakın geçiş, düzeltme Δv'si
```

**CPU/GPU kuralı:**
- Yalnız önerilen hesaplar iki yolla yazılır: N-cisim ivmesi ve toplu rota yayılımı.
- İki yol aynı arayüzü uygular ve aynı testle karşılaştırılır.
- GPU yolu fp64 ister; destek yoksa seçenek kapanır. Float'a düşürmek yaklaşık yöntemdir ve kullanıcı onayı gerektirir.

**Gök çerçevesi (Scene):** `SceneEnvironment::celestialFrame` açıkken `SceneRuntime::Update` her karede, fizikten önce
`CelestialFrame::Update(scene, epochJd + t/86400)` çağırır. `CelestialBodyComponent` taşıyan varlıklar ya efemeris cismidir
(`body ≥ 0`) ya da ana cismi etrafında Kepler yörüngesindeki yapay cisimdir (`body = −1`, ör. ISS; yönelim LVLH). Dinamik araçlar
(ör. Orion) bu bileşeni taşımaz; fizik onları dönen çerçevede integre eder.

**Belirlenimcilik:** sabit adım, sabit toplama sırası, tohumlu rastgelelik. Aynı başlangıç ve eylem dizisi aynı sonucu verir. Hem yeniden oynatma hem de yapay zekâ eğitimi bunu gerektirir.

## 24) Kontrol ve otonomi

```text
           ┌────────────── VehicleObservation (durum, yönelim, yakıt, hedef, rota sapması) ─────────────┐
           │                                                                                              ▼
 İnsan (girdi eşlemesi) ┐                                                                           betik / AI
 Kontrol betiği         ├─► ControlChannel ──► VehicleCommand ──► VehicleController ──► fizik (kuvvet, tork)
 Otonom betik/Autopilot │        (araç başına tek etkin denetleyici; insan her an devralır)
 Dış yapay zekâ (TCP)   ┘
```

- `VehicleCommand`: gaz [0,1], hedef yönelim ya da açısal hız, öteleme [−1,1]³, araç değiştir ve kenetlen istekleri.
- `VehicleObservation`: konum ve hız (hem eylemsiz hem hedef cisme göre), yönelim kuaterniyonu, açısal hız, kütle ve yakıt, irtifa, ideal rotaya göre sapma, görev durumu.
- Kare sırası: girdi → **denetleyiciler (eylem üretir)** → `VehicleController` (eylem → kuvvet) → betikler → fizik → görev kuralları.
- **Betik API v5:** `getObservation`, `setCommand`, `setController`. Otonom betikler insanla aynı eylemleri üretir.
- **AI köprüsü** (`Runtime/Ai/AiBridge`):
  - Yerel TCP, uzunluk önekli JSON mesajlar.
  - Mesajlar: `spaces`, `reset{seed, scenario}`, `step{action}` → `{obs, reward, terminated, truncated, info}`, `close`.
  - Kipler: eğitim için lockstep (benzetim eylemi bekler, pencere gerekmez, gerçek zamandan hızlı); izleme için gerçek zamanlı.
- **Ödül:** görev tanımından gelir (`Mission::Reward`: hedefe ilerleme, yakıt, sapma, kaza cezası).
- **Python:** `extras/tools/nebula_gym/` paketinde `NebulaEnv(gymnasium.Env)` var; süreci başlatır ve bağlanır.
- **Sabit tuş düzeni** (`Engine/Control/KeyLayout`, 2026-12-22):
  - Her `GameAction` klavyedeki fiziksel tuşa bağlıdır: PC tarama kodu (küme 1, `0xE0xx` genişletilmiş). Klavye dili değişse de tuşun yeri aynıdır.
  - Çalışırken o anki düzende sanal tuşa çevrilir (`MapVirtualKeyExW`, düzen değişince önbellek yenilenir).
  - Ekrandaki tuş adı o anki klavye dilindedir (`GetKeyNameTextW`, düzenin dil kuralıyla büyük harf). Karakter üretmeyen tuşların adları sabittir (oklar, Boşluk, Shift, Ctrl).
  - Okuyanlar: `VehicleInputMap` (insan → `VehicleCommand`), `PilotAssist::HandleInput`, `SceneRuntime`, `MapView`, gök haritası, oyuncu programı.
  - Betik ve senaryo tuş kodu yazmaz. Testler `KeyLayout::Press` ile eyleme basar.
  - `Runtime/UI/KeyHelp`: F1 paneli (oyuncu ve düzenleyici, her ekranda) ve Ayarlar > Kontroller aynı tablodan üretilir.
  - Düzenleyicide oyun oynatılırken düzenleyici kısayolları kapalıdır (F tuşları, Ctrl birleşimleri, Tab, Delete…).
  - Yapılandırılabilir eşleme (dosyadan okuma) ileride bu tablonun üstüne kurulacak.

**Uygulanan (2026-12-17, ilk dilim):**
- `Engine/Vehicle/VehicleController`: `VehicleComponent` (sahne satırı `vehicle …`, katlar `stage "ad" …`) taşıyan aracı
  `ControlChannel` komutuyla sürer. Kare başında ayrık istekler `PilotAssist`'e; her sabit fizik adımında
  (`PhysicsWorld::preStep`) yönelim (otomatik kip → AttitudeControl → PWPF), itki, yakıt ve kat yerleşimi ilerler; zaman
  hızlandırmada yönelim ve yakıt fizikle aynı saatte kalır. Otonom yaklaşmanın v_g'si gövde ötelemesine çevrilir.
  `Runtime/Input/VehicleInputMap`: klavye/gamepad → `VehicleCommand` (Ay Görevi betiğinin tuş düzeni). `SceneRuntime`
  insan komutunu kanala verir, çözümü denetleyiciye uygular. Test sahnesi `Scenes/Test/KenetlenmeTesti.nscene`, test `dock`.
- Kenetlenme: `DockingPortComponent` (`dockport x y z ax ay az`, gövde ekseninde). Kapılar değince yakalama zarfı
  denetlenir; zarf içinde araç taşıyıcıya sert bağlanır (`VehicleComponent::matedTo`), yığın kütle ve eylemsizliği
  taşıyıcıya eklenir; zarf dışında halka çarpması. Kenetliyken G ayrılır (0,1 m/s, momentum korunur). Güdümün temas
  uzaklığı kapılardan her karede alınır. Pilotsuz araçlar `attitudehold lvlh` ile LVLH'ye göre yönelim tutar.
- `Engine/Control/VehicleControl.h`: `ControlSource` (insan, betik, otonomi, dış), `VehicleCommand` (gaz, öteleme ve dönme
  [−1,1]³ gövde ekseninde; `burnTime` itki süresi: motor fizik adımının içinde kesilir, kare hızından bağımsız; ayrık istekler: yönelim kipi, hedef, kat ayırma, plan, otonom yaklaşma, zaman hızlandırma),
  `VehicleObservation` (durum, yakıt ve Δv, pilot yardımcısının hedef/yörünge/plan/yaklaşma özetleri).
- **Komut, fizik ve FPS:** fizik sabit adımla ilerler; FPS yalnız kare başına adım sayısını değiştirir. Güdüm (tırmanış, apsis,
  giriş) `SceneRuntime::GuidanceStep` ile fizik saatinin 1/30 s ızgarasında çalışır: kat ayırma, yanma ve yön komutları kare
  hızından bağımsızdır. Kare başına kalanlar: insan girdisi, plan yönü (`PilotAssist::UpdatePlan`), düşman yapay zekâsı (`CombatAI`),
  çizim; ray kademesinde (fizik adımı yok) güdüm.
- `Engine/Control/ControlChannel`: kaynakların bu adımdaki komutlarını birleştirir. Etkin denetleyici tabanı verir; insanın
  ölü bölgeyi aşan ekseni ve sıfırdan büyük gazı o ekseni ezer; ayrık istekler birleşir (çakışmada insan). İsteğe bağlı
  kayıt: kaynaklar arası eşdeğerlik testi.
- `Engine/Vehicle/VehicleDynamics`: sahneden bağımsız araç modeli (`VehicleSpec`, `VehicleState`). Euler rijit cisim
  denklemi ve kuaterniyon, ardışık katlar (alttan üste, isteğe bağlı otomatik ayırma), Isp'den yakıt akışı, otomatik
  yönelimin PWPF darbeleri. Ay modülü betiğindeki yasaların çok kademeli genellemesidir; eski bölümlerin betikleri
  şimdilik kendi kopyalarını kullanır (mevcut bölümlere dokunulmaz).
- Sırada: betik API v6, otonomi düğümleri, TCP köprüsü.

**Fırlatma aracı ve otonom tırmanma (2026-12-18, Artemis II kalkış bölümü):**
- `Engine/Physics/CapsuleContact`: kapsül–kapsül temas (Ericson §5.1.9) ve dönmeli rijit cisim darbesi (Mirtich 1996). Araç
  `VehicleSpec::hull`, katlar `StageSpec::hull` kapsülleriyle; `VehicleController` her fizik adımında araç ile ayrılmış katları
  ve katları birbiriyle çarpıştırır (ayrılırken iç içe olan çift, bir kez açılana dek denenmez).
- `Runtime/Camera/RealScale`: ekranın fiziksel boyu ve göz uzaklığından gerçek ölçek görüş açısı (oyuncu ayarı, varsayılan
  açık); oyuncuda Shift + tekerlek yakınlaştırma (görüş açısını ×1–×64 daraltır, orta tuş sıfırlar).
- `Engine/Effects/RocketPlume` + `Engine/Graphics/Pbr/PlumeRenderer`: egzoz jeti. İtici bileşeninde `thrusterplume` (p₀, ε,
  γ, ışıklılık, renk, optik kalınlık, Mach diski) varsa koni yerine ışın yürütmeli jet çizilir; `Thrusters::Update` dış
  basıncı yazar, `PbrSceneRenderer` jet örneklerini kurar. Yeni karışım kipi `BlendMode::Premultiplied` (D3D11 ve OpenGL).
- `Runtime/UI/HudDock`: göstergeler için sol/sağ kenar sütunları; `SetArea` ile sütun bir pencereye (kokpit ekran birimi)
  taşınır. `PilotHud` göstergeleri (ufuk, yorunge, yorunge_ust, konum, eslestirme, kenetlenme) bağımsız; yerleşim `VehicleComponent::hudLeft/hudRight` (dosyada `hud left … right …`).
- `Engine/Math/Geodesy.h`: WGS 84 sabitleri ve jeodezik dönüşüm; atmosfer verisi, pilot yardımı (irtifa, yerel düşey,
  apsisler r − a) ve gök cismi işaretleri (irtifa, elipsoidin ufuk eğrisi) aynı tanımı kullanır (MatematikselModeller.md,
  "Uzaklık ve yükseklik referansları").
- Kat ayırma: `StageSpec::jettisonTime` her itkisiz kata ayrı atılma anı verir (kaplamalar T+3:13, LAS T+3:30);
  `StageSpec::inertia` asal eksenleri gövdeyle çakışmayan serbest parçalar için tam tensör. Sahne anahtarları
  `stagejettison`, `stageinertia`. Kalkış Orion'u `SLS_Orion_ESM.glb` (kanatsız gövde), kaplamalar `SLS_SAJ_1..3.glb`
  (`example/AyGorevi/Tools/orion_launch_parts.py`).
- `StageSpec::after` (dosyada `stageafter`): kat ayrılınca kalan aracın eylemsizlik silindiri, dönme sınırı, süzülüş tutuşu ve
  takip kamerası. Böylece fırlatma yığını ile üstündeki uzay aracı tek sahnede, tek araçla uçar. Artemis II'nin ilk bölümü
  (`Scenes/ArtemisII/Kalkis.nscene`) kalkış ve yörüngedir: tırmanış programı bitince `SceneRuntime` apsis manevralarını başlatır.
  Yalnız yörünge aşaması `Scenes/Test/Yorunge.nscene`'dedir (senaryolar ve devir testi). `launchtoorbit` testi bütün uçuşu denetler.
- `Engine/Vehicle/Appendages`: menteşeli eklentiler (`AppendageComponent`, sahne anahtarları `appendage`, `appendagetrack`):
  ebeveyne bağlı kinematik zincir, açılma programı, Güneş izleme (SADM). Orion'un dört kanadı (kök + iki Z katlı panel,
  `orion_kanat_kok.glb`, `orion_kanat_panel.glb`) kalkıştan beri katlı durur, T+18 dk'da açılır. Şaka konuğu: kırık panelli Soyuz
  "PITIPITIPIW PIW PIW" (`example/AyGorevi/Tools/soyuz_pitipiw.py`), kalkışta kendi yörüngesindedir; yerberi
  yükseltmeden sonra Orion'un 250 m yanında, 0,15 m/s yavaş. Kütleli eklentiler (`appendagemass`
  m cx cy cz Ixx Iyy Izz) araç dinamiğine katılır: `Appendages::BodyProperties` her fizik adımında eylemsizlik tensörünü,
  türevini ve göreli açısal momentumu verir; `VehicleDynamics` tam tensörle çözer (açılırken gövde tepki torku alır).
- Ay ışığı: `SceneEnvironment::moonAzimuthDeg/moonElevationDeg/moonIlluminanceRatio` (`CelestialFrame` doldurur),
  `LightingSettings::moon*`; PBR kare sabitleri 32 (yön + bayrak) ve 33 (ışınım).
- Bölüm bitişi: başarıda benzetim sürer, alt ortada sonuç ve "Sonraki bölüm (N)" düğmesi; 3 dk sonra kendiliğinden duraklar.
  Sonraki bölüm kendi sahnesinden açılır, sonradan akan benzetimden etkilenmez.
- Oyuncuda duraklat/devam: F7 ya da Pause, üst ortada düğme (`DrawPauseButton`); benzetim durur, kamera serbest.
- Yakalama senaryosunda `"hud": true`: kare arayüz çizildikten sonra alınır (göstergelerin görsel doğrulaması).
- `Engine/Physics/Actuators`: eyleyici kümesi — gövdede sabit noktadan kuvvet veren her şey (RCS nozulu, motor, drone
  pervanesi; pervanede tepki torku κ). Kuvvet/tork toplamı, kütle akışı, eksen kapasitesi ve önbellekli denetim dağıtımı (NNLS).
  `VehicleDynamics` aracın RCS'ini `spec.rcs` kümesinden türetir (yoksa soyut eksen modeli); `VehicleController` kümeyi sahnedeki
  grup 0 iticilerinden kurar (`ThrusterComponent::thrust`, dosyada `thrusterforce`), alevler dinamiğin düzeyleriyle yanar.
  Yönlendirilebilir motorlar (`GimbalEngine`): iki eksenli açı, tam kuvvet/tork, ağırlıklı sahte ters ile tork dağıtımı ve
  denge açısı. `StageSpec::engines` (dosyada `stageengine`) kat motorlarını tanımlar; itki varken araç dönüşünü motorlar yapar,
  alevler motorun açısıyla döner.
  SAS ve buluşma kazançları eksen kapasitesinden (`ControlTorqueAxes`, `TranslateThrustAxes`).
- `Runtime/Capture`: görsel test yakalaması (`NebulaPlayer --capture senaryo.json`): `CaptureSession` (ileri sarma, canlı adım,
  pozlama oturması, PNG/PFM + telemetri JSON), `SkyTelemetry` (gözlem yeri/anı, gök cisimleri ve yıldızlar için az/yük ve piksel).
  Senaryolar `example/AyGorevi/Tests/scenarios/`.
- `Engine/Physics/StandardAtmosphere`: U.S. Standard Atmosphere 1976 ve `Aerodynamics::Air` (merkez cismin elipsoidine göre
  yükseklik, havaya göre hız, Mach, q). `AirData` (`Physics/AirData.h`) her fizik adımında `VehicleComponent::air`'e yazılır.
- `VehicleDynamics`: paralel katlar (`parallel`: üstündeki katla birlikte yanar), birlikte ayrılma (`withNext`), yan konum
  (`side`), katın denetim torku (`controlTorque`, TVC), deniz seviyesi itkisi (`seaLevelThrust` → çıkış alanı), azalan itki
  (`thrustEnd`). `VehicleSpec::dragArea` (C_D·A). Sahne satırları: `stage … sl paralel birlikte x z tork son`, `aero cdA`,
  `ascent …`. Geliştirici modunun sonsuz yakıtı katları kapsamaz.
- `VehicleCommand::direction` + `AttitudeMode::Direction`: itki eksenini verilen yöne çeviren yön komutu (güdüm, betik,
  yapay zekâ ortak). `VehicleObservation`: merkeze göre eylemsiz durum ve eksen dönüşümü, kutup, hava verisi, motor itkisi ve
  kütle akışı, yan itici ve itkisiz kat bilgisi.
- `Engine/Vehicle/AscentGuidance`: yalnız gözlemden komut üreten otonom tırmanma (düşey, tekme, yerçekimi dönüşü, kat
  ayırma, kapalı döngü doğrusal açı yasası, enerji kesmesi). `SceneRuntime`, pilotlu araç `ascent` programı taşıyorsa
  güdümü sahne başında açar ve `Autonomy` kaynağından kanala verir; bitince denetim insana döner.
- `ApsisManeuver` yakın geçiş yanması (`flybyburn peri|apo <cisim> <yükseklik m> <serbest dönüş 0/1>`): bir gök cisminin yanından geçen yola
  sokar (ör. Ay'a geçiş); Δv cismin varış anındaki konumuna göre çözülür, yanma içinde yenilenir. Gözlem `julianDate` ve `attractorGm` taşır.
- `ApsisManeuver` yol düzeltmesi (`flybycorrection <s> <cisim> <yükseklik m> <dönüş yerberisi m>`): verilen anda yakar, geçiş yüksekliğini ve
  merkeze dönüşü birlikte tutturur; oyuncu araya girerse kalanı yeniden hesaplar. Betikler öngörüyü `FlybyState()` ile okur.
- `Engine/Vehicle/ApsisManeuver`: otonom apsis yanmaları (yerötede/yerberide karşı apsisi hedefe getir, sonra isteğe bağlı
  kat ayır). Yalnız gözlemden komut üretir; zaman hızlandırmayı yanmaya yaklaşınca düşürür (`VehicleObservation::timeWarp`).
  Sahne satırları `apsisprogram ayır gecikme öncelik refR` ve sıralı `apsisburn apo|peri yükseklik`. `SceneRuntime` pilotlu
  araçta sahne başında açar.
- Bölümler arası durum aktarımı: `SimulateArtemisLaunch` kalkış bölümünü oyun fiziğiyle uçurur; yörünge bölümü çekirdek
  ayrılmasındaki durumdan (konum, hız, an, Orion ve ICPS yakıtı) başlar.
- `Engine/Vehicle/EntryTargeting`: dönüş yolunda giriş koridoru (EI uçuş yolu açısı) için son düzeltme yanması, EI'den önce
  en alttaki katın (servis modülü) ayrılması ve kapsül öteleme iticileriyle ince ayar. Sahne satırı `entryprogram …`.
- Otomatik pozlama ölçümü sahne ayarıdır: `exposureMetering merkez σ alt üst` (merkez ağırlıklı histogram, yüzdelik
  penceresi). `MeshRendererComponent::emissiveScale` (`emissivescale`): modelin yayıcı ışımasını sahnenin ölçeğine uydurur.
- `Engine/Assets/ImageryPyramid` + `SurfaceMaterial::imagery` (`imagery "klasör"`): kademeli gezegen görüntüsü. Her LOD öbeği
  kurulurken kendi çözünürlüğüne uyan paftalardan renk dokusu hazırlar (CPU), çizimde t6/t7 (öbek ve ebeveyn rengi).
  Dünya: `Assets/Earth/Paftalar` (Blue Marble Nisan 2004: bütün Dünya z0–z6, 500 m; KSC çevresi USGS NAIP z8–z12, parlaklığı tabana eşlenmiş), gece `Paftalar_gece` (z0–z6).
  Üreticiler `example/AyGorevi/Tools/`: `build_imagery_pyramid.py`, `build_night_pyramid.py` (z0–z3), `build_global_500m.py` (z4–z6; açık
  deniz ve ışıksız pafta yazılmaz). Öbek dokusu verinin inceliğine göre 32–256 piksel, arka iş parçacığında BC7'ye sıkıştırılır (`RenderCore/BlockCompression`).
- `Engine/Effects`: `ParticleSystem` (sahnede `Scene::particles`, durumsuz parçacıklar: konum/yarıçap/optik kalınlık
  zamanın kapalı fonksiyonu), `ExhaustEffects::Step` (fizik adımında: `ThrusterComponent::smoke` > 0 iticilerin izi ve jeti,
  rampa bulutu, serbest katların ayırma motorları). Çizim `Engine/Graphics/Pbr/ParticleRenderer` (duman: alfa, uzaktan
  yakına sıralı; parlama: toplamalı; her derinlik diliminde). Oynatıcıda F1 arayüzü gizler.
- İçerik: `example/AyGorevi/Tools/SceneBuilder/MissionScenes` (SLS Block 1, LC-39B, dönen Dünya çerçevesi), `Scripts/ArtemisII.cpp` (`ArtemisLaunch`:
  olay günlüğü, HUD, başarı). Test `artemis`: oyun fiziğiyle MECO'ya dek uçuş, NASA zaman çizelgesi ve ilk yörüngeyle.

## 24b) Savaş: silahlar, parçalanma, karşılaşma yöneticisi

```text
 VehicleCommand (fire, selectWeapon, cycleWeapon, aimAssist) ──► CombatSystem::ApplyCommand
 VehicleObservation (hull, weapon, ammo, laserTemperature, leadDirection, leadTime) ◄── CombatSystem::Observe
 PhysicsWorld ─ preStep ─► VehicleController::StepPhysics + CombatSystem::PreStep (ağ sökme kiti)
              ─ postStep ► CombatSystem::PostStep: mermi/parça yayılımı → çarpışma → çarpma (ram) → ateş
 SceneRuntime::Update ──► CombatSystem::EndFrame (görsel parçacık/enkaz) ──► EncounterDirector::Update (dalga, puan, son)
```

- `Engine/Combat/CombatTypes`: `CombatComponent` (takım, dayanım joule cinsinden, isabet kutuları, silahlar, otonomi). Takım 0
  korunan cisim (yok edilmez, yalnız işaretlenir), 1 oyuncu, 2 düşman. Sahne dosyasında `combat`, `hitbox`, `weapon`, `autonomy` satırları.
- `Engine/Combat/CombatSystem`: dört silah. **Kinetik top** (geri tepmeli test parçacığı mermi), **lazer** (Gauss ışını, ısıl model,
  aşırı ısınınca soğuma), **güdümlü önleyici** (gerçek orantılı seyrüsefer, Δv bütçesi), **ağ** (açılan ağ yakalar; sökme kiti
  hedefi yörüngeden düşürür). Taret: silah yalnız `gimbalDeg` konisi içinde önleme yönüne döner. Dayanımı biten cisim NASA standart
  parçalanma modeliyle (`Fragmentation`) enkaza dönüşür; enkaz da çarpar.
- `Engine/Combat/CombatAutonomy`: `CombatAI::Decide` yalnız `VehicleObservation` okur, `VehicleCommand` üretir (avcı: duruş uzaklığı
  ve atış; dron: orantılı seyrüseferle çarpma). İnsan, betik, otonomi ve dış yapay zekâ aynı alanları kullanır.
- `Runtime/Combat/EncounterDirector`: içerik `Missions/<ad>/dalgalar.json` (korunan cisim, oyuncu, tohum, puan, dalgalar). Dalga
  araçları sahnedeki etkin olmayan şablonların kopyasıdır, korunan cismin LVLH çerçevesine yerleştirilir. Kazanma/kaybetme
  `GameplaySystem::FinishLevel` ile.
- **Kurgu bölüm sistemleri** (hepsi oyun kuralıdır, gerçek sistem modeli değildir): enerji havuzu, yenilenen kalkan, plazma, railgun,
  enerji roketleri, EMP ve Nova; hasar emici alan, flare, sis, karıştırma (`CombatTypes`, `CombatSystem`). Enerjisi (`energyMax`) olmayan
  sahneler eski davranışı korur.
- `Engine/Effects/EnergyEffects.h` + `Engine/Graphics/Pbr/EnergyEffectRenderer`: ışın, kalkan, şok dalgası, patlama topu (HLSL ve GLSL).
- `Runtime/Combat/EncounterDirector` ek alanları: `stations` (onarım/ikmal), `drones` (refakatçi doğuşu), `objectives` (reach, scan, supply,
  kills), `endless`; seri, madalya, telsiz. `Runtime/Combat/PilotProfile`: deneyim, kredi, yükseltme, silah kilidi, başarım (pilot.json).
- `Runtime/Combat/CombatFeedback`: sarsıntı, parlama, titreşim, ses olayları. `Runtime/Audio/SynthAudio`: `IGameAudio`'nun sentezli efekt yolu.
- Parçalanma görselleri: `environment.debrisTemplates` (`debrisTemplate "ad"`) etkin olmayan şablon varlıklardır; büyük parçalar bunların
  kopyası olarak serbest döner, küçükler noktadır. Parçalar araca çarpınca seker (`EventType::SparkHit`, ses `debris_hit` / `spark_hit`), ömrü dolunca kaybolur.
- Silahlı araçta tuşlar takip kamerası çerçevesindedir (`VehicleInputMap::Frame`): A/D dönüş, Q/E yatış, W burun aşağı, S burun yukarı;
  ayar "W / S dikey eksen ters" (`invertPitch`). `ShortcutKeyGuard`: oyun öndeyken yapışkan/filtre tuş kısayollarını askıya alır, sonra geri verir.
- Takip kamerası: `energyMax > 0` ve `chase` eksenleri olan araçta gövdeye bağlıdır (`OrbitCamera::chase`); harita ve sabit çekimde kapanır.
- Güdüm hedefi ve mermi aynı ana getirilir (fizik adımından sonra hedef t+h, mermi t anındadır).
- Oynatıcı seçenekleri: `--hidden` (pencere gösterilmez, ses kapalı), `--backend d3d11|opengl` (yalnız yakalamada).
- `Runtime/UI/CombatHud`: silah paneli, dayanım çubukları, dalga ve puan, hedef ayraçları, nişan halkası, lazer çizgisi (arayüz).
- Gezilebilir kabin: `CabinComponent` (sahne satırları `cabin zemin göz ışık`, `cabinseat "ad" göz bakış basma`, `cabinarea`), kabin çerçevesi
  (sağ, yukarı, ileri) `CockpitComponent`'ten. `Engine/Vehicle/CabinWalk` kalkma, yürüme ve oturmayı `VehicleCommand::cabinMove / cabinUse /
  cabinLights`'tan yürütür (insan, betik, otonomi, dış yapay zekâ aynı yol); gözlemde `hasCabin`, `cabinSeat`, `cabinPosition`. Pilot kaptan
  koltuğunda değilken uçuş tuşları aracı sürmez, SAS yönelimi tutar; dış kameraya geçince koltuğa döner. Tuşlar: K kalk / otur, L ışık.
- `Engine/Effects/CabinLights`: `lightcycle dönem faz` satırlı ışıklar (LED); kip aracın kabininden (RGB, neon, çalışma, kapalı), dayanım
  %30 altında kırmızı alarm. En çok 8 nokta ışık çizildiği için şeritlerin çoğu yalnız yayılımdır (şiddet 0).
- `Runtime/UI/CabinDisplays` + `DisplayCanvas`: malzemenin yayılım haritası `display:radar|gemi|silah|seyir|oyun` ise içerik benzetimden
  çizilir (sayfa başına ~10 Hz, `TextureLibrary::Set`). glTF'te doku adresi olarak yazılır. Kabinde savaş konsolu ve radar bu ekranlardadır.
  `oyun` sayfası `Engine/Gameplay/PaddleGame`'i çizer ve oynanırken her karede yenilenir. Sahnede `cabinconsole koltuk açı` satırı olan koltuktan
  oynanır; girdi `VehicleCommand::cabinPad / cabinButton`, gözlem `cabinConsole`, `game*` alanları (insan, betik, otonomi, dış yapay zekâ aynı yol).
- `Engine/Animation/Humanoid`: katı parçalı insan iskeleti (yürüyüş, oturma, kumanda tutuşu); sahneden bağımsızdır. `Engine/Vehicle/CabinCrew`
  bunu kabin durumundan sürer ve `crewpart "araç" parça` satırlı varlıkları yerleştirir (gezilebilir kabinin pilotu). Birinci şahısta miğfer
  çizilmez; N tuşu pilotun arkasına geçer, kamera `cabinroom` kutusunda (isteğe bağlı eğik köşeleriyle) kalır.
- Saydam malzeme: glTF `alphaMode BLEND` (`SurfaceMaterial::blend`, sahnede `blend 1`); opaklardan sonra sıralı çizilir, gölge düşürmez.
  Sıralama alt ağ sınır küresinin merkezine göredir: iç içe geçen saydam yüzeylerde sıra yanlış olabilir.
- İçerik: `Scenes/IssSavunma/IssSavunma.nscene`, `game.json` bölümü "ISS Muhafızı (kurgu)",
  modeller `Assets/Models/Araclar/Savas/` (`example/AyGorevi/Tools/combat_vehicles.py`; Muhafız `muhafiz_model.py`, sahne yerleşimi `cabin_fittings.py`). Testler: `cabin`, `combat` (hızlı), `issdefense` (yavaş, tam oyun).

## 25) Gezegen çizimi

- `planet:<cisim>` mesh adı, cismin çarpıştırıcısını (topoğrafya + kraterler) çizer. Görünen yüzey çarpışma yüzeyidir.
- Öbekli LOD (Ulrich 2002): küp-küre dörtlü ağaç, 33×33 öbek, etekler, ekran hatası ρ = εK/D.
  - Ayıklama: yan düzlemler ve ufuk (Ring 2013).
  - Öbekler arka iş parçacıklarında kurulur.
- **Normal haritası** (Aşama 1): öbek başına nesne uzayı normal dokusu ve mip zinciri; Toksvig pürüzlülük düzeltmesi.
- **Geomorphing** (Aşama 2): köşeler ebeveyn konumuna doğru morph farkı taşır; t ekran hatasından hesaplanır.
- **Yüzey ayrıntısı:** malzemenin `surfacedetail "doku" döşeme eğim` satırı (`SurfaceMaterial::detailMap`; yerleşik doku `builtin:regolith`).
  Gölgelendirici eğim ve albedoyu dört ölçekte (1, 13, 169, 2197 döşeme) ekler; son ikisi yükseklik haritasının çözemediği
  aralığı (uzak tepeler) doldurur ve cismin bütün yüzeyinde ~1100 km'de bir yinelenir (`SplitDetailOrigin`). Her PBR malzemesinde çalışır, yalnız gölgelenmeyi değiştirir:
  siluet, düşen gölge ve çarpışma yüzeyi aynı kalır.
- **Kaya alanı:** `RockFieldComponent` (sahne satırları `rockfield tohum k enküçük enbüyük`, `rockmesh`, `rockclear yön yarıçap`).
  `Engine/Physics/RockField` hücre hücre belirlenimci üretir, `Runtime/Rendering/RockFieldRenderer` eler ve (model, düzey) başına tek
  örneklenmiş çizimle gönderir (`DrawCommand::instances`: DX11 StructuredBuffer, OpenGL 4.3 SSBO; 3.3'te kaya alanı çizilmez).
  Alanın kayaları **çarpışmaz**; araçları etkileyecek boydaki (≳ 0,5 m) kayalar çarpıştırıcılı varlık olarak konur. Uzak düzeyler
  `<model>_lod1.glb`, `<model>_lod2.glb`. Test: `rockfield`.
- Veri: NASA CGI Moon Kit (LOLA 16 ppd, LROC 8k), `example/AyGorevi/Tools/prepare_moon_maps.py`, `Assets/Moon/KAYNAK.txt`.
- **Bölgesel topoğrafya:** `reliefpatch yol batı güney doğu kuzey geçiş` (`ColliderComponent::reliefPatch`, `ReliefPatch`) küresel haritanın bir
  enlem/boylam penceresini ince veriyle değiştirir. `CraterTerrain::Height` içinde uygulandığından çizim, çarpışma ve ışın aynı yüzeyi görür.
  Üs için LOLA 118 m: `Tools/prepare_moon_region.py` (8,5 GB dosyanın yalnız penceresini indirir), `Tools/moon_region_scene.py`
  (sahneyi yeni zemine oturtur). Test: `moonbase`.

## 25b) Gök küresi ve ana menü

- `Pbr::StarField` (motor) iki katman çizer. İkisi de J2000 ekvator koordinatlarındadır ve `CelestialToLocal` ile sahneye döner.
  - **Parlak yıldızlar:** BSC5 (`Assets/Sky/bsc5_stars.csv`; konum, V, B−V, özdevinim).
    - Sahne tarihine özdevinimle taşınır.
    - Yıldız başına dörtgen ve normalize Gauss PSF ile çizilir; hâle bloom zincirinden gelir.
  - **Arka plan (isteğe bağlı):** sönük yıldızlar ve Samanyolu.
    - Eşdikdörtgen Radiance HDR (`skybackground`), birim küp üzerinde piksel başına yön → (α, δ).
    - Parlaklık kuzey gök kutbundaki tümleşik yıldız ışığına kalibre edilir.
- Sahne ayarları:
  - `stars`: katman pozlaması `starExposureEV`.
  - `skybackground "<hdr>" <kutup mag/″²>`.
- Veri:
  - NASA SVS Deep Star Maps 2020 (`milkyway_2020_4k`, EXR → HDR: `example/AyGorevi/Tools/convert_exr_to_hdr.py`).
  - BSC5 (`example/AyGorevi/Tools/generate_moon_assets.py`).
- Güneş merkezli gök çerçevesi (`frameBody` 0):
  - Güneş yönü tanımsızdır; yönlü ışık kapanır.
  - Güneş nokta ışıktır (`LightComponent`, ters kare).
- Ana menü (`Scenes/GunesSistemi.nscene`):
  - Gezegenler JPL ortalama elemanlarından, gerçek uzaklık ve yöndedir.
  - Boyutlar şematiktir (×1500, Güneş ×5).
  - Oynatıcı menüde tarihi bugüne alır (`menu.currentDate`).
  - Kamera ayarları: `menu.cameraDistance`, `menu.cameraPitchDeg`.

## 26) Rota tüneli ve HUD

- Yörünge göstergesi (`Runtime/UI/OrbitOverlay`): oyunda seçili hedefin (Tab), "tümü" kipinde gösterim uzaklığındaki nesnelerin
  ve haritada oyuncunun aracının yörüngesi ekran göstergesi olarak çizilir (pencere değil). Hedef listesi tek yerde:
  `OrbitSelection::Targets`; sahne çizimi (`SceneView`) de aynı listeyi kullanır, `orbitLinesOnHud` açıkken yalnız tünelleri çizer.
- Seçili hedefin göstergesi (KSP, Celestia, SpaceEngine düzeninde): kalın çizgi, nesnenin arkasında parlak önünde soluk (hareket
  yönü), yerberi/yeröte işaretleri (yükseklik), nesnenin üstünde hız oku (kameraya doğru ⊙, uzağa ⊗). Diğerleri ince ve soluk.
- Etiketler uzaklığa bağlı (çakışmasın): ekranda 30 px içindeki işaretler tek etikette kümelenir ("Orion +3"; öncelik seçili
  hedef ve izlenen nesne, sonra görünür büyüklük); yerberi/yeröte yazıları yörünge ekranda 160 px'ten küçükse gizlenir, 24 px'ten
  küçükse işaret de; nesnenin üstündeki ya da aracın apsisine yakın apsis yazısı, LVLH basamak yazıları ve savaş hedef yazısı da
  ekrandaki boya göre gizlenir.
- Harita odağı (`Camera/MapView`): H haritası Tab hedefinin yörüngesini kadrajlar (ana cisim merkezde, düzleme 30° eğik);
  hedef yoksa oyuncunun aracı. Haritadayken Tab odağı değiştirir.
- Gösterim uzaklığı (`OrbitSelection::RangeSteps`, oyuncu ayarı `displayRange`, L / Shift+L): 100 km … 10 AU, sınırsız ya da
  otomatik (kamera uzaklığına göre; haritada uzaklaştıkça genişler). İşaretleri (`DrawSceneMarkers`), Tab adaylarını
  (`PilotAssist::selectionRange`) ve "tümü" yörüngelerini sınırlar; uzaklık yüzeye ölçülür. Seçili hedef her zaman görünür.
- `Engine/Orbital/RouteTube`: yol boyunca dönmesi en az çerçeveler (Bishop 1975; çift yansıma, Wang ve ark. 2008), sapma
  ölçümü (u radyal, v yanal) ve kare kesitli tünelin köşe L işaretleri. Motor modülüdür: HUD, sahne çizimi ve testler kullanır.
- `PilotAssist` transfer planı (P): önerilen yol plan anında dondurulur (ilk itkiden sonraki eylemsiz durum); her kare
  şimdiden varışa örneklenir. Sapma yolu aracın o anki durumundan itkisiz Kepler öngörüsüdür. Örnekler kendi anlarındaki
  sahne eksenlerindedir (dönen çerçevede aracın izleyeceği yol). Tünel yarı genişliği `PilotAssist::tube` ayarından.
- `SceneView`: tünel ve sapma yolu izlerle aynı çizgi yolundan çizilir (geometri CPU'da üretilir; iki arka uçta da çalışır).
  Sapma yolu tünel içinde yeşil, dışında turuncu. HUD plan satırında tünel durumu: içinde/dışında, radyal ve yanal sapma,
  öngörünün tünelde kalan oranı.
- HUD öğeleri (`Runtime/UI`) motordadır ve görevden bağımsızdır: ▼ işaretler, gök haritası, araç paneli, zaman hızlandırma
  göstergesi, seyir küresi, LVLH çizimleri, yörünge eşleştirme, kenetlenme göstergesi.

- Rota tüneli yarı genişliği, plan anındaki başlangıç–varış doğru uzaklığının oranıdır (`RouteTube::Settings`); yol boyu
  kullanılmaz, çünkü evreleme aktarımlarında yol çok uzun, hedeflenen sapma küçüktür.

- `Engine/Orbital/OrbitTunnel`: hedefin yörüngesi için eylemsiz uzayda sabit, bir turluk tünel (kare kesit, köşe ışınları,
  L işaretleri). En yakın nokta Newton ile, çerçeve düzlemsel dönmesi en az çerçeve. Kesitler E'de 2'nin kuvveti adımlarla
  nicemlenir, böylece kamera kıpırdayınca kaymaz. Aynı modülün kameraya uyarlanmış eğri örneklemesi bütün yörünge çizgilerinde
  kullanılır; çizgi cismin konumundan başlar ve cismin içinden geçer. Tünel bir tur sonra ya da hedef değişince yeniden kurulur.
- Dinamik manevra yardımı (`PilotAssist::assist`, P / Shift+P, betikte `SetManeuverAssist`): giriş noktası hedefin bekleme
  uzaklığı kadar gerisidir. Plan aracın sınırlarıyla (`VehicleLimits`: RCS ve ana motor ivmesi, kalan Δv, dönme hızı) kurulur.
  Bütçeyi aşan ya da itkisi uçuşa göre uzun manevra önerilmez; ana motor gerekiyorsa kalkış dönme süresi kadar ertelenir.
  Araç tünelden çıkarsa yeni durumdan yeniden planlanır. Sınırları betik bildirir (`SetVehicleLimits`).
- Tünel puanı (`PilotAssist::Score`, betikte `TunnelScore`): en yakın tünele (giriş rotası ya da hedef yörüngesi) göre
  içeride geçen süre ve Σ dt·(1 − (d/w)²). Eğitim ve ödül içindir, arayüzde gösterilmez.

## 26b) Kokpit görünümü ve arazi tesviyesi

- `CockpitComponent` (Scene.h): gövde çerçevesinde göz noktası, bakış ve yukarı yönü, görüş açısı. `V` tuşu ya da betikten
  `SetCockpitView` ile kamera hedefinin kokpitine geçilir; `SceneRuntime::FollowCamera` gözü `RotationMatrix` ile dünyaya
  taşır, `OrbitCamera` birinci şahıs kipinde (yakın düzlem 5 cm) çizer. Fare başı çevirir, dış görünüme dönünce eski
  kamera açıları geri gelir. İnsan, betik ve dış yapay zekâ aynı oyun durumu (`GameplayState::cockpitView`) üzerinden kullanır.
- `TerrainPad` (Scene.h, CraterTerrain): arazi küresinde tesviye edilmiş bölge (pist, üs zemini). İçeride yükseklik sabit,
  geçişte C¹; fizik, ışın, gezegen ve arazi ağları aynı yükseklik fonksiyonunu kullanır. Sahne dosyasında `pad` satırı.

- `Engine/Vehicle/Pwpf`: RCS darbe modülatörü (PWPF). Sürekli tork komutunu açık/kapalı itici darbelerine çevirir; betik API
  `PwpfModulate` (durum betikte, eksen başına). `PilotAssist::AttitudeCommand` SAS'ta yönelimi yakalayıp tutar; darbe
  modülasyonunun ölü bölgesi dönme kayması bırakmaz, araç tutulan yönelimin çevresinde sınır döngüsünde kalır.
- `ThrusterComponent` + `Engine/Vehicle/Thrusters`: araca bağlı itici alevleri (koni mesh'i). Ana motor gibi gruplar
  doğrudan düzeyle (`SetThrusterGroup`), RCS iticileri gövde eksenindeki öteleme/dönme komutundan seçilir
  (`SelectThrusters`). Yerleşim fizik ve betiklerden sonra `SceneRuntime::Update` içinde yapılır; itki dinamiği araç
  modelinde kalır, bu modül yalnız görseldir. Yeni bir araç için yalnız sahnede itici varlıkları tanımlanır.

## 26c) Yükleme ekranı ve sunum bekçisi

- `Runtime/UI/LoadingScreen`: bölüm ya da menü arka planı yüklenirken tam ekran çizilen, game.json menü temasını kullanan
  ekran (oyun ve bölüm adı, ilerleme çubuğu, adım metni). Oyuncu programı yüklemeyi adımlara böler (sahne okuma, model
  çözme, ısınma, arazi) ve her adımdan sonra pencere mesajlarını işleyip bir kare sunar; pencere hep yanıt verir.
- `PbrSceneRenderer::BeginWarmUp / WarmUp`: ilk çizimde eşzamanlı yapılacak işler (aydınlatılmış mesh üretimi, doku okuma)
  önceden, kare başına bütçeyle (~80 ms) yapılır. İlk sahne karesi 3,3 s'den ~0,9 s'ye iner (ISS modeli tek başına 0,8 s).
  Gezegen öbeklerinin %90'ı kurulunca (ya da 8 s sonra) oyun başlar; eksik öbeklerin yerinde üst öbekleri çizilir.
- D3D11 sunum bekçisi (`DirectX11Backend::EndFrame`): ikili GPU'lu dizüstülerde açılışta dikey tarama bildirimi kaybolabiliyor;
  o zaman her eşitlemeli Present 2 s'lik zaman aşımıyla dönüyor ve kenarlıksız tam ekranda görüntü donuyor. Art arda iki
  yavaş sunumda tamponlar yeniden kurulur (ResizeBuffers, sunum yolu sıfırlanır); iki denemeden sonra eşitlemesiz sunum ve
  yenileme hızında CPU beklemesine geçilir.

## 26d) Cisimler arası planlar (yamalı konikler)

- `Engine/Orbital/PatchedConic`: saf matematik (hiperbolik Δv, B-düzlemi nişanı, kaçış itkisi anı, bir sonraki taban).
- `PilotAssist` plan türleri (`PlanKind`, `Engine/Vehicle/PilotAssistTransfer.cpp`): P'ye basılınca aracın ve hedefin baskın
  çekicisine göre seçilir. Aynı cisim etrafında `Rendezvous` (Lambert buluşması); hedef aracın çekicisinin uydusuysa
  `ToBody` (ana cisim merkezli Lambert ızgarası, B-düzlemi nişanı, varışta yakalama Δv'si); araç hedef cismin etki
  alanındaysa `Capture` (tabana Lambert düzeltmesi, tabanda daire yörünge); araç bir uydunun etrafında ve hedef ana cismin
  etrafındaysa `Escape` (ana cisim merkezli Lambert'ten v∞, park yörüngesinde asimptotu en iyi itki anı). Etki alanı
  değişince plan kendiliğinden bir sonrakine geçer (ToBody → Capture, Escape → Rendezvous). Plan iki cisim modelindedir;
  fizik her zaman N-cisimdir ve güdüm her karede aracın gerçek durumundan yeniden çözülür.
- Uzun varış itkileri (ör. Ay dönüşünde 3 km/s yakalama) ortası varış anına gelecek biçimde erken başlar.
- Aktarım itkisi `0,5 rp/vp` saniyeden çok uzunsa bölünür (`TransferPlan::raise`): önce yeröte yükseltme (hedef enerjiye
  dek), bir sonraki yerberide plan yeniden kurulur. Yanaşmada göreli hız büyükse hedefin dairesel yörüngesine girilir,
  sonra yerel buluşma planı kurulur.
- Rota ve sapma çizgileri merkez cismin eylemsiz çerçevesindeki koniklerdir; bütün örnekler cismin ŞU ANKİ konumu ve
  yönelimiyle sahneye taşınır (yörünge çizgileri ve hedef yörünge tüneliyle üst üste oturur).
- Dünya merkezli sahnelerde Dünya da Ay gibi `planet:` öbekli LOD ile çizilir (`Assets/Earth`, `example/AyGorevi/Tools/prepare_earth_maps.py`).

## 27) Testler

- `tests/TestRegistry.h`: her dosya `NEBULA_TEST(ad, açıklama, işlev, yavaş)` ile kaydolur; işlev bir program girişi gibidir
  (`argv[1]` içerik kökü, sonrası ek bağımsız değişkenler), 0 döndürürse başarılıdır. Çalışma klasörü içerik köküdür.
- `NebulaTests` hızlı testleri, `NebulaTests all` hepsini çalıştırır; çıkış kodu başarısız test sayısıdır. `--engine` motor kaynağını verir
  (varsayılan: exe'nin iki üst klasörü), `--root` içerik kökünü (varsayılan: `<motor>/../example/AyGorevi`).
- `python extras/tools/run_tests.py [all | <ad>…]` testleri ayrı süreçlerde koşut çalıştırır; günlük her test için ayrı dosyadadır.
- `python extras/tools/harita_basarim.py [hepsi | <harita>…]` haritaları tek tek gizli pencerede ölçer: GPU süresini tür/ad etiketine göre
  böler, başvuruyla karşılaştırır, gerilemede sıfırdan farklı döner. Yakalama senaryosundaki `"profile": true` dökümü çekim kaydına yazar.
  Kaynak: `Engine/Graphics/RenderCore/GpuProfiler` (zaman damgaları; D3D11 ve OpenGL kaynağı arka uçta), etiketler `DrawItem::profileLabel`.
  GPU istemeyen parçaları (eleme, süre dağıtımı) `rendercost` testi denetler.
- `project` şablonları ve sürüm kuralını, `projectbuild` üretilen projenin ve depodaki oyunun SDK ile derlenip açılmasını, `exportgame`
  depodaki oyunun dışa aktarılıp paketten eksiksiz yüklendiğini denetler (son ikisi Visual Studio ister).
- `layers` katman kuralını denetler: Engine, Runtime, Player, include ve sdk içinde görev adı geçmez, alt katman üsttekini içermez, motor klasöründe oyun
  içeriği durmaz. `content` oyunun sahnelerinin andığı her dosyanın oyunun klasöründe olduğunu denetler.
- Doğrulama ilkesi: her sayısal yöntem bağımsız bir çözümle ya da türetilmiş bir hata sınırıyla karşılaştırılır (ör. CW ↔ Kepler
  ikinci derece sınırı, CPU ↔ GPU bit eşitliği, iz sadeleştirme ↔ ε). Kaynaklar: `extras/docs/MatematikselModeller.md`.
- Derleme: kendi kodumuz `/W4` ve uyarı = hata (`NebulaBuild.props`); dış kütüphaneler `/W3`.
