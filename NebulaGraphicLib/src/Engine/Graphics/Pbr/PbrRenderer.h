#pragma once

// PBR sahne çizicisi: gölge haritası geçişi + aydınlatılmış yüzey geçişi.
// Sahne modeline bağlı değildir: uygulama katmanı her karede DrawItem listesi verir (mesh + matris + malzeme).
//
// Kullanım (her kare):
//   pbr.Begin(frameInput);  pbr.Add(item) ...;
//   pbr.RenderShadows(renderer);          // kendi derinlik hedefine çizer
//   post.BeginScene(...);                  // sahne (HDR) hedefi bağlanır
//   pbr.DrawScene(renderer);               // kare sabitleri + yüzeyler
//
// Kare sabitleri (b1 / u_Frame[64]):
//   0..3  görüş × izdüşüm                 4..7  ışık görüş × izdüşüm (gölge)
//   8     kamera konumu, w = zaman        9     güneş yönü (yüzeyden ışığa), w = gölge açık
//   10    güneş ışınımı (doğrusal rgb), w = nokta ışık sayısı
//   11    gök ortam rengi (doğrusal × şiddet)  12  zemin ortam rengi
//   13    gölge: x = 1 / harita boyutu, y = normal ofseti (m), z = derinlik ofseti
//   14    sis rengi (doğrusal), w = sis yoğunluğu ρ (1/m)
//   16+2i nokta ışık i: xyz konum, w = menzil;  17+2i: doğrusal rgb × şiddet   (en çok 8)
//   40..44 atmosfer (AtmosphereShaders.h): merkez + açık, (a, b, üst yarıçap, H_R), (H_M, g, βM saçılma, βM sönüm),
//          βR, kutup ekseni
//   45     x = ön pozlama açık (t10 / u_Exposure: r = log2 E)
//   46     bulut katmanı: x = yüzeyden yükseklik (m), y = açık (t11 / u_Clouds), z = albedo
//   55..58 havadan perspektif tablosu (t16 / u_Aerial; AerialShaders.h AE)
//   50..54 kalınlığı olan bulutların görüntüsü ve gölge haritası (t15 / u_CloudLayer; CloudShaders.h CloudReadSource CK)
//   47..49 dünya (çizim uzayı) yönü → gövde çerçevesi (x asal meridyen, z kuzey) satırları; bulut haritası boylam/enlemi

#include "../Renderer/Renderer.h"
#include "StarField.h"
#include "ParticleRenderer.h"
#include "PlumeRenderer.h"
#include "EnergyEffectRenderer.h"
#include "EnvironmentProbe.h"

#include <cmath>
#include <future>
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace Nebula::Pbr
{
    enum MaterialTextureSlot : size_t { BaseColorSlot = 0, MetalRoughSlot, NormalSlot, OcclusionSlot, EmissiveSlot, MaterialSlotCount };

    // GPU'ya hazır malzeme (renkler doğrusal uzayda).
    struct MaterialParams
    {
        float baseColor[4] = { 0.8f, 0.8f, 0.8f, 1.0f };
        float emissive[3] = { 0.0f, 0.0f, 0.0f };   // doğrusal × şiddet
        float metallic = 0.0f;
        float roughness = 0.5f;
        float occlusionStrength = 1.0f;
        float normalScale = 1.0f;
        float uvScale = 1.0f;                        // UV çarpanı; üç düzlemde metre başına tekrar
        float alphaCutoff = 0.0f;                    // 0: kapalı (glTF alphaMode MASK)
        bool triplanar = false;                      // mesh'te UV yok
        bool blend = false;                          // yarı saydam (glTF BLEND): saydam geçişte, uzaktan yakına
        // LOD öbeği (PbrShaders.h, "LOD öbeği varyantı"): normal dokusu nesne uzayında normalleştirilmemiş ortalama
        // normaller (RGBA16F, ikinci UV ile), köşeler geomorph farkı taşır. Mesh LitVertexChunkLayout biçiminde olmalıdır.
        bool lodChunk = false;
        std::array<std::shared_ptr<Texture>, MaterialSlotCount> textures{};
        // Yakın plan yüzey ayrıntısı (PbrShaders.h, "Yüzey ayrıntısı"): t14. Boşsa kapalı.
        std::shared_ptr<Texture> detail;
        float detailTile = 3.0f;                     // m
        float detailStrength = 1.0f;
    };

    // Örneklenmiş çizimde (DrawItem::instances) örnek başına veri: (konum xyz, ölçek), (dördey xyzw), (albedo çarpanı, ayrıntı
    // dokusunun kayması uv, boş). Konum ve dönme çizim uzayındadır; öğenin model matrisi kullanılmaz.
    constexpr size_t InstanceFloats = 12;

    struct DrawItem
    {
        std::shared_ptr<Mesh> mesh;                  // LitVertexLayout biçiminde
        float model[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }; // sütun ana
        MaterialParams material;
        float boundsCenter[3] = { 0, 0, 0 };         // dünya uzayı sınır küresi (gölge kutusunu sığdırmak için)
        float boundsRadius = 1.0f;
        bool castShadows = true;
        bool receiveShadows = true;
        bool doubleSided = false;
        // LOD öbeğinin kademeli görüntüden hazırlanan renk dokusu (t6, sRGB; normal haritasıyla aynı UV) ve geomorph için
        // ebeveyninki (t7). Varsa taban renk dokusunun yerini alır.
        std::shared_ptr<Texture> chunkColor, parentChunkColor;
        bool chunkNight = false;   // öbek renk dokusunun alfası gece ışıkları ayrıntısı (√L; gölgelendiricide Brovey birleştirmesi)
        bool distant = false;                        // ana izdüşümün uzak düzleminin tamamen ötesinde (yalnız uzak kesitlerde)
        float distance = 0.0f;                       // sınır küresi merkezinin görüş derinliği (−z_görüş; kesit seçimi)
        uint32_t firstIndex = 0;                     // alt mesh dizin aralığı; indexCount == 0: tamamı
        uint32_t indexCount = 0;                    // false: arka yüzler ayıklanır (yalnız kapalı, dışa dönük, tutarlı ağlar)
        // Geomorph (yalnız material.lodChunk): m ∈ [0, 1] (1: ebeveyn şekli), ebeveynin normal haritası ve öbeğin
        // ebeveyn içindeki çeyreği (s, t yönünde 0/1).
        float morph = 0.0f;
        std::shared_ptr<Texture> parentNormalMap;
        float parentQuadrant[2] = { 0.0f, 0.0f };
        // Ayrıntı dokusunun nesne uzayındaki başlangıcı (m; DetailPeriod(tile) ile sarılmış): aynı yüzeyin öbekleri arasında süreklidir.
        float detailOrigin[3] = { 0.0f, 0.0f, 0.0f };
        float detailBlock[3] = { 0.0f, 0.0f, 0.0f }; // başlangıcın blok dizini: ⌊konum / DetailPeriod⌋ mod DetailBlocks
        float detailScale = 1.0f;                    // nesne birimi → m
        std::shared_ptr<GpuBuffer> instances;        // örnekleme: [firstInstance, firstInstance + instanceCount)
        uint32_t firstInstance = 0, instanceCount = 0;
        const char* profileLabel = nullptr;          // GpuProfiler etiketi (çizim bitene dek yaşamalı)
    };

    // Sınır küresi görüş hacminin yan düzlemlerinden (sol, sağ, alt, üst) birinin tamamen dışında mı? Düzlemler görüş × izdüşüm
    // matrisinin (sütun ana) satırlarından çıkarılır (Gribb & Hartmann 2001). Yakın/uzak düzlem sınanmaz: derinlik kesitleri
    // (FrustumSlice) aynı yan düzlemleri paylaşır, derinlik elemesi kesit başına yapılır.
    bool OutsideFrustumSides(const float viewProjection[16], const float center[3], float radius);

    // Ayrıntı dokusunun dört ölçeği tile, 13 tile, 169 tile, 2197 tile. İlk ikisi DetailPeriod uzaklığında, son ikisi
    // DetailBlocks × DetailPeriod uzaklığında kendini yineler.
    constexpr double DetailPeriod(double tile) { return 169.0 * tile; }
    constexpr double DetailBlocks = 2197.0;
    // Nesne uzayı konumunu (m) blok içi kalana ve blok dizinine ayırır.
    inline void SplitDetailOrigin(double at, double tile, float& origin, float& block)
    {
        const double period = DetailPeriod(tile), index = std::floor(at / period);
        origin = static_cast<float>(at - period * index);
        block = static_cast<float>(index - DetailBlocks * std::floor(index / DetailBlocks));
    }

    // Çoklu izdüşüm hacmi kesiti (Cozzi & Ring, "3D Engine Design for Virtual Globes" §6.4): aynı görüş, farklı
    // yakın/uzak düzlem. Uzak/yakın oranı ~1000 tutulur: 24 bitlik derinlikte göreli duyarlık ~10⁻⁴.
    struct FrustumSlice
    {
        float viewProjection[16] = {};
        float nearPlane = 1.0f;
        float farPlane = 1000.0f;
    };

    struct PointLight
    {
        float position[3] = { 0, 2, 0 };
        float color[3] = { 1, 1, 1 };                // doğrusal
        float intensity = 10.0f;                     // ışık şiddeti (ışınım = renk × şiddet / d²)
        float range = 10.0f;                         // m: bu uzaklıkta katkı yumuşakça sıfıra iner
    };

    struct LightingSettings
    {
        float sunAzimuthDeg = 35.0f;                 // +Z'den +X'e doğru
        float sunElevationDeg = 50.0f;               // ufkun üstünde
        float sunColor[3] = { 1.0f, 0.96f, 0.90f };  // sRGB
        float sunIntensity = 3.0f;
        // Ay ışığı: yön ve Güneş'e göre aydınlık oranı (0: kapalı). Işınım = güneş ışınımı × oran; atmosferde Güneş ışığı
        // gibi süzülür (Dünya gölgesi dahil). Güneş noktada tutulmadaysa gölge haritası Ay yönünden çizilir.
        float moonAzimuthDeg = 0.0f;
        float moonElevationDeg = -90.0f;
        float moonRatio = 0.0f;
        // YAKLAŞIK YÖNTEM: yarıküre ortam ışığı (gök / zemin).
        float skyColor[3] = { 0.55f, 0.65f, 0.85f }; // sRGB
        float groundColor[3] = { 0.30f, 0.26f, 0.22f };
        float ambientIntensity = 0.5f;
        bool shadows = true;
        int shadowMapSize = 2048;
        float shadowDistance = 30.0f;                // m: sahne bundan büyükse gölge kutusu odak çevresinde bu yarıçapla sınırlanır
        float depthBias = 0.0005f;
        float fogDensity = 0.0f;                     // 1/m, 0: kapalı
        float fogColor[3] = { 0.6f, 0.68f, 0.8f };   // sRGB
        // Atmosferli sahnede ortam ışığı yoklaması (EnvironmentProbe): gök + yerin yansıttığı ışık, SH9. Açıkken yarıküre
        // ortam ışığının (skyColor/groundColor) yerini alır.
        bool environmentProbe = true;
    };

    // Bulut çizimi (oyuncu ayarı; Pbr/CloudShaders.h).
    enum class CloudMode { Shell, Layered, Volumetric };   // ince örtü | katmanlı (yaklaşık yöntem) | hacimsel
    CloudMode ParseCloudMode(const std::string& id);       // shell | layered | volumetric (bilinmeyen: shell)

    // Gök cisminin atmosferi (Scene AtmosphereComponent'ten; AtmosphereShaders.h).
    struct AtmosphereSettings
    {
        bool enabled = false;
        double center[3] = { 0, 0, 0 };              // dünya konumu (çizim orijinine göre çevrilir)
        float pole[3] = { 0, 1, 0 };                 // kutup ekseni (birim)
        double equatorialRadius = 0.0, polarRadius = 0.0;
        float height = 100000.0f;
        float rayleigh[3] = { 0, 0, 0 };
        float rayleighHeight = 8000.0f;
        float mieScattering = 0.0f, mieExtinction = 0.0f, mieHeight = 1200.0f, mieG = 0.8f;
        // Bulut katmanı: örtü haritası (eşdikdörtgen, gövde çerçevesi), yükseklik, albedo; dünya → gövde dönüşümü (satır düzeni).
        std::shared_ptr<Texture> clouds;
        float cloudAltitude = 5000.0f, cloudAlbedo = 0.8f;
        float groundAlbedo = 0.30f;                  // ortam yoklamasında yerin Bond albedosu (Dünya 0,30; YAKLAŞIK)
        float bodyFrame[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
    };

    struct FrameInput
    {
        float viewProjection[16] = {};
        float cameraPosition[3] = { 0, 0, 0 };
        float focus[3] = { 0, 0, 0 };                // kamera hedefi (gölge kutusu sınırlanınca merkez)
        // Çizim uzayının dünya konumu (kameraya göreli çizim; tüm float konumlar buna göre). Gölge kutusu texel
        // ızgarasına dünya uzayında oturtulur, böylece orijin kamerayla kayarken gölge kenarları kıpırdamaz.
        double origin[3] = { 0, 0, 0 };
        float time = 0.0f;
        LightingSettings lighting;
        std::vector<PointLight> pointLights;
        StarSettings stars;                          // gök küresi yıldızları (uzak bölmeden önce çizilir)
        AtmosphereSettings atmosphere;               // yıldızlardan sonra gökyüzü geçişi + yüzeylerde havadan perspektif
        std::shared_ptr<RenderTarget> exposure;      // ön pozlama (PostProcessChain::Exposure); boşsa E = 1
        const ParticleSystem* particles = nullptr;
        const EnergyEffects* energyEffects = nullptr;   // kurgu kalkan, ışın ve patlamalar (EnergyEffectRenderer)
        float luminanceScale = 1.0f;                    // cd/m² → sahne birimi (SceneEnvironment::LuminanceScale)
        std::vector<PlumeInstance> plumes;           // roket egzoz jetleri (PlumeRenderer; dumandan önce çizilir)
        CloudMode cloudMode = CloudMode::Shell;
        float viewportWidth = 1920.0f;
        float viewportHeight = 1080.0f;   // piksel (piksel altı parçacıklar, kare sabiti 45.z)   // duman ve parlama (opak yüzeylerden sonra, ParticleRenderer.h)
        bool orthographic = false;                   // dik izdüşüm: kırpma w'si derinlik değildir
    };

    struct FrameStats
    {
        size_t items = 0;
        size_t shadowCasters = 0;
        size_t distantItems = 0;
        size_t culledItems = 0;    // görüş hacminin dışında kaldığı için çizilmeyen öğeler
        size_t slices = 0;         // derinlik kesiti sayısı (ana kesit dahil)
        size_t stars = 0;
        float shadowRadius = 0.0f;
    };

    // Atmosfer güneş geçirgenliği tablosu T(r, μ) (Bruneton & Neyret 2008; eşleme Bruneton 2017): genişlik μ,
    // yükseklik r; satır ana, texel başına rgb. Küresel gezegen (alt yarıçap = ekvator yarıçapı a). Çift duyarlıkla,
    // yamuk kuralıyla 500 adım. Gezegene çarpan ışınlar tabloda yoktur (shader'da ayrıca sınanır).
    void ComputeTransmittanceTable(const AtmosphereSettings& atmosphere, std::vector<float>& rgb);
    // Tablo texel'inin (i, j) temsil ettiği yarıçap ve μ (shader'daki eşlemenin tersi; test için).
    void TransmittanceTexelToRMu(const AtmosphereSettings& atmosphere, int i, int j, double& r, double& mu);

    // sRGB → doğrusal (IEC 61966-2-1).
    float SrgbToLinear(float c);
    // Güneş yönü (yüzeyden ışığa doğru birim vektör).
    void SunDirection(const LightingSettings& lighting, float out[3]);
    void MoonDirection(const LightingSettings& lighting, float out[3]);

    class PbrRenderer
    {
    public:
        void Initialize(Renderer& renderer);
        void Shutdown();
        bool IsReady() const { return m_surfaceMaterial != nullptr; }

        void Begin(const FrameInput& frame);
        void Add(const DrawItem& item) { m_items.push_back(item); }
        // Ana izdüşümün ötesindeki kesitler, yakından uzağa. Uzaktan yakına çizilir, aralarında derinlik temizlenir.
        void SetFarSlices(std::vector<FrustumSlice> slices) { m_slices = std::move(slices); }
        void RenderShadows(Renderer& renderer);
        // Ortam ışığı yoklaması (atmosferli sahne): odak noktasında SH9 ışınım. RenderShadows'tan sonra, sahne geçişinden önce.
        void RenderEnvironment(Renderer& renderer);
        // Kalınlığı olan bulutlar: yarım çözünürlüklü görüntü ve bulut gölge haritası (CloudShaders.h). Sahne geçişinden önce.
        void RenderClouds(Renderer& renderer);
        // Havadan perspektif tablosu (AerialShaders.h): yalnız kamera, Güneş ya da atmosfer değişince yeniden üretilir.
        void RenderAerial(Renderer& renderer);
        bool CloudsPending() const { return m_cloudNoiseJob.valid(); }   // gürültü hacmi üretiliyor (o sırada ince örtü çizilir)
        const EnvironmentProbe& Probe() const { return m_probe; }
        void DrawScene(Renderer& renderer);
        const FrameStats& Stats() const { return m_stats; }
        const std::shared_ptr<RenderTarget>& ShadowMap() const { return m_shadowMap; }
        const StarField& Stars() const { return m_stars; }
        size_t ParticleCount() const { return m_particles.Count(); }

    private:
        void EnsureShadowMap(Renderer& renderer, int size);
        bool PrepareAtmosphere(Renderer& renderer, float atmoVec[5][4]);
        void SubmitSurface(Renderer& renderer, const DrawItem& item, DepthMode depth);
        // Yarı saydam yüzeyler [near, far] derinlik aralığında, uzaktan yakına (ressam algoritması; Real-Time Rendering 4. bs. §5.5).
        bool HasTransparent(float nearDepth, float farDepth) const;
        void SubmitTransparent(Renderer& renderer, float nearDepth, float farDepth);

        ParticleRenderer m_particles;
        PlumeRenderer m_plumes;
        EnergyEffectRenderer m_energy;
        void SubmitEnergy(Renderer& renderer, const float viewProjection[16], float depthNear, float depthFar);
        EnvironmentProbe m_probe;
        bool m_probeValid = false;
        std::shared_ptr<Material> m_surfaceMaterial;
        std::shared_ptr<Material> m_shadowMaterial;
        std::shared_ptr<Material> m_chunkMaterial;        // LOD öbeği varyantı (nesne uzayı normal + geomorph)
        std::shared_ptr<Material> m_chunkShadowMaterial;  // gölge geçişi, geomorph
        std::shared_ptr<Material> m_instancedMaterial, m_instancedShadowMaterial;   // örnekleme (GL 4.3 yoksa boş)
        std::shared_ptr<Shader> m_skyShader;              // atmosfer gökyüzü geçişi (tam ekran)
        std::shared_ptr<Shader> m_cloudShader;
        std::shared_ptr<Shader> m_aerialShader;
        std::shared_ptr<RenderTarget> m_aerialTarget;
        std::array<float, 64> m_aerialKey{};              // tabloyu üreten sabitler
        bool m_aerialValid = false;
        std::shared_ptr<Texture> m_cloudNoise;            // 3B gürültü atlası (CloudNoise.h); ilk gerektiğinde arka planda üretilir
        std::future<TextureDescription> m_cloudNoiseJob;
        std::shared_ptr<RenderTarget> m_cloudTarget;
        float m_cloudRead[5][4] = {};                     // CloudReadSource sabitleri; [0][3] > 0: bu karede bulut görüntüsü var
        std::shared_ptr<Texture> m_atmosphereTable;       // güneş geçirgenliği tablosu (parametreler değişince yeniden)
        std::array<double, 12> m_atmosphereTableKey{};
        std::shared_ptr<RenderTarget> m_shadowMap;
        int m_shadowMapSize = 0;
        FrameInput m_frame;
        std::vector<DrawItem> m_items;
        float m_lightViewProjection[16] = {};
        std::vector<FrustumSlice> m_slices;
        bool m_shadowsRendered = false;
        bool m_shadowFromMoon = false;   // gölge haritası Ay yönünden (odak Güneş'e göre gezegen gölgesinde)
        FrameStats m_stats;
        StarField m_stars;
    };

    // Dosyadan ve yordamsal dokular: yol + renk uzayı başına bir kez yüklenir.
    // Yerleşik yordamsal dokular "builtin:" önekiyle: checker, grid, bricks, noise, flat-normal.
    class TextureLibrary
    {
    public:
        explicit TextureLibrary(Renderer& renderer) : m_renderer(renderer) {}
        // srgb: renk verisi (taban renk, yayılım); false: doğrusal veri (normal, metal-pürüzlülük, örtme).
        std::shared_ptr<Texture> Get(const std::string& path, bool srgb, bool gray = false)   /* gray: tek kanal (R8), örtü haritaları */;
        // Çalışırken üretilen doku (ör. "display:radar"): aynı adlı girdinin yerini alır.
        void Set(const std::string& path, bool srgb, std::shared_ptr<Texture> texture);
        bool Has(const std::string& path, bool srgb) const;
        const std::string& LastError() const { return m_lastError; }
        void Clear() { m_cache.clear(); }
        static std::vector<std::string> BuiltInNames();

    private:
        struct Entry { std::string key; std::shared_ptr<Texture> texture; };
        Renderer& m_renderer;
        std::vector<Entry> m_cache;
        std::string m_lastError;
    };
}
