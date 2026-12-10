#pragma once

// GPU üzerinde doğrudan toplama (all-pairs) N-cisim simülasyonu: merkezlerinde süper kütleli kara delik bulunan
// iki disk galaksinin çarpışması.
//
// Fizik tamamen compute shader'da, çizim tamamen vertex/pixel shader'da yapılır; parçacık verisi GPU buffer'larında
// kalır. CPU yalnızca başlangıç koşullarını üretir (panel için kara delik durumu ara sıra geri okunur).
//
// Kaynaklar:
//  - Kuvvet hesabı (karo/paylaşımlı bellek ile O(N^2) doğrudan toplama):
//    L. Nyland, M. Harris, J. Prins, "Fast N-Body Simulation with CUDA", GPU Gems 3, bölüm 31, 2007.
//  - Plummer yumuşatması: a_i = G * Σ m_j r_ij / (|r_ij|^2 + ε^2)^(3/2)  (Aarseth 1963; GPU Gems 3, denklem 31-4).
//  - Zaman integrasyonu: simplektik leapfrog, kick-drift-kick (Binney & Tremaine 2008, §3.4.1; Springel 2005, §3).
//  - Galaksi modeli (Hernquist 1993, ApJS 86, 389 kurulumu):
//      * üstel ince disk, dönme eğrisi Freeman 1970 (B&T 2.165); Toomre Q ile hız dağılımı (Toomre 1964; B&T 6.71),
//        epicycle oranı (B&T 3.100), asimetrik sürüklenme (B&T 4.228), sech² dikey yapı (Spitzer 1942);
//      * Hernquist 1990 küresel bulge (ApJ 356, 359), izotropik Jeans denklemiyle hız dağılımı
//        (B&T 4.215; disk kütlesi bu hesapta küresel dağılmış kabul edilir, Hernquist 1993 §2.2);
//      * merkezde süper kütleli kara delik.
//  - Kara delikler yutak (sink) parçacıklarıdır: yutma yarıçapı içinde, kara deliğe kütleçekimsel olarak bağlı ve
//    en yakın kara deliği o olan yıldız parçacıkları yutulur; kütle, momentum ve kütle merkezi korunur
//    (Bate, Bonnell & Price 1995, MNRAS 277, 362, §2.2). İki kara delik birleşme yarıçapı içinde ve birbirine bağlıysa
//    momentumu koruyarak birleşir (Springel, Di Matteo & Hernquist 2005, MNRAS 361, 776, §2.3).
//    Kütleçekimsel dalga geri tepmesi ve kütle kaybı modellenmez.
//  - Karşılaşma geometrisi: parabolik yörünge, Toomre & Toomre 1972 (ApJ 178, 623).
//  - Fiziksel yakalama (CaptureModel::RelativisticLossCone): v << c ile yaklaşan bir yıldız Schwarzschild kara deliğinin
//    olay ufkuna ancak özgül açısal momentumu J < 4GM/c ise düşer (Shapiro & Teukolsky 1983, "Black Holes, White
//    Dwarfs and Neutron Stars", §12.4; Misner, Thorne & Wheeler 1973, §25.5). Kayıp konisi kavramı: Frank & Rees 1976,
//    Lightman & Shapiro 1977; Merritt 2013, "Dynamics and Evolution of Galactic Nuclei", bölüm 6.
//    Yörüngenin yumuşatma bölgesi (r < ε) içindeki kısmı çözülemediği için yakalama orada, küresel potansiyelde korunan
//    J ile değerlendirilir. Bu modelde kara delik çiftleri birleştirilmez: ayrılık ε'un altına indiğinde çiftin
//    evrimi (sertleşme, kütleçekim dalgası salınımı; Begelman, Blandford & Rees 1980) çözünürlüğün dışındadır.

#include "../Graphics/Renderer/Renderer.h"

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace Nebula
{
    // Kod birimlerini (G = 1) fiziksel birimlere bağlayan birim sistemi. Uzunluk ve kütle birimi seçilir;
    // hız ve zaman birimi G'den türetilir: v0 = sqrt(G M0 / L0), t0 = L0 / v0.
    struct PhysicalUnitSystem
    {
        double lengthKpc = 5.0;          // 1 kod uzunluk birimi (kpc)
        double massMsun = 1.0e11;        // 1 kod kütle birimi (Güneş kütlesi)

        static constexpr double GravitationalConstant = 4.30091e-6; // kpc (km/s)^2 / M☉
        static constexpr double SpeedOfLightKms = 299792.458;
        static constexpr double KpcPerKmsInMyr = 977.792;           // 1 kpc / (1 km/s) = 977,79 milyon yıl
        static constexpr double AuPerKpc = 2.06265e8;

        double VelocityKms() const { return std::sqrt(GravitationalConstant * massMsun / lengthKpc); }
        double TimeMyr() const { return lengthKpc * KpcPerKmsInMyr / VelocityKms(); }
        double SpeedOfLight() const { return SpeedOfLightKms / VelocityKms(); } // c, kod biriminde
    };

    struct GalaxyCollisionSetup
    {
        uint32_t particleCount = 8192;   // 256'nın katına yuvarlanır (iş grubu boyutu)
        float blackHoleMass = 0.01f;     // merkezdeki süper kütleli kara delik (G = 1 birim sistemi)
        float bulgeMass = 0.8f;          // Hernquist bulge kütlesi
        float bulgeScale = 0.25f;        // Hernquist ölçek uzunluğu a
        float bulgeParticleFraction = 0.3f; // bir galaksinin parçacıklarından bulge'a ayrılan oran
        float diskMass = 0.25f;          // disk kütlesi
        float diskScaleLength = 0.6f;    // üstel diskin ölçek uzunluğu R_d
        float diskCutoff = 6.0f;         // disk R_d'nin bu katında kesilir
        float diskScaleHeight = 0.06f;   // sech^2 dikey profilin ölçek yüksekliği z0
        float toomreQ = 1.5f;            // diskin yerel kararlılığı (Q > 1: eksenel simetrik kararlı)
        float massRatio = 1.0f;          // ikinci galaksinin kütlesi / birincinin kütlesi
        float pericenter = 2.0f;         // parabolik yörüngenin en yakın geçiş mesafesi
        float initialSeparation = 10.0f; // merkezler arası başlangıç uzaklığı
        float inclination1Deg = 0.0f;    // disk eğimleri, yörünge düzlemine göre (0 = düz, doğrudan yönlü)
        float inclination2Deg = 60.0f;
        float softening = 0.05f;         // Plummer yumuşatma uzunluğu ε
        uint32_t seed = 7;
    };

    // Yerel Küme: Samanyolu (MW), Andromeda (M31), Üçgen (M33). Kaynak: van der Marel ve ark. 2012, ApJ 753, 9
    // ("The M31 Velocity Vector. III"), kanonik model: Tablo 1 (galaksi modeli), Tablo 2 (başlangıç koşulları), §2.1, §3.
    // Galaktosentrik çerçeve (Paper II §4): X güneşten Galaksi merkezine, Y Güneş'in dönüş yönünde, Z kuzey galaktik kutup.
    struct LocalGroupGalaxy
    {
        const char* name = "";
        double virialMassMsun = 0;      // M_vir (Tablo 2)
        double concentration = 10;      // c_vir = r_vir / r_s (Tablo 2; Klypin ve ark. 2011)
        double haloScaleKpc = 0;        // Hernquist halo ölçeği a (§3.1)
        double diskMassMsun = 0;        // M_d (Tablo 2)
        double diskScaleKpc = 0;        // R_d (Tablo 1)
        double diskHeightKpc = 0;       // z0 (Paper III'te verilmez; z0 = 0,1 R_d seçildi)
        double bulgeMassMsun = 0;       // M_b (Tablo 1)
        double bulgeEffectiveKpc = 0;   // R_b (Tablo 1, R^1/4 etkin yarıçap)
        double blackHoleMassMsun = 0;   // gözlenen değer (§2.1); 0: kara delik yok
        double positionKpc[3] = {};     // Galaktosentrik konum (MW başlangıçta durgun, orijinde)
        double velocityKms[3] = {};
        double spin[3] = { 0, 0, 1 };   // disk dönme ekseni (açısal momentum birim vektörü)
        double particleWeight[3] = {};  // halo, disk, bulge parçacık sayısı (Tablo 1; parçacık kütle oranlarını korur)
    };

    struct LocalGroupSetup
    {
        uint32_t particleCount = 32768;
        LocalGroupGalaxy galaxies[3];
        double haloCutoff = 10.0;       // halo a'nın bu katında kesilir (Hernquist profili kesilmeden sonsuza uzanır)
        double diskCutoff = 6.0;        // disk R_d'nin bu katında kesilir
        double softeningKpc = 0.4;      // Plummer ε
        double toomreQ = 1.5;
        uint32_t seed = 11;
        PhysicalUnitSystem units{ 1.0, 1.0e10 };   // 1 kpc, 1e10 M☉ -> v0 = 207,4 km/s, t0 = 4,715 milyon yıl

        static LocalGroupSetup Canonical();
    };

    enum class CaptureModel
    {
        SinkRadius,            // yutak yarıçapı (Bate, Bonnell & Price 1995) + yarıçapla birleşme (Springel ve ark. 2005)
        RelativisticLossCone   // J < 4GM/c görelilik yakalama koşulu; kara delik çiftleri birleştirilmez
    };

    struct NBodyStepSettings
    {
        float timeStep = 0.004f;         // dt (simülasyon birimi)
        int stepsPerFrame = 3;
        bool paused = false;
        bool blackHoleSinks = true;      // yutma ve kara delik birleşmesi
        float accretionRadius = 0.04f;   // yutak yarıçapı
        float mergeRadius = 0.1f;        // kara delik birleşme yarıçapı
        CaptureModel captureModel = CaptureModel::SinkRadius;
        float speedOfLight = 0.0f;       // c, kod biriminde (yalnızca RelativisticLossCone)
    };

    enum class StarColorMode
    {
        ByGalaxy,
        BySpeed
    };

    struct NBodyRenderSettings
    {
        float starSizePx = 2.5f;         // yıldız görüntüsünün (Gauss PSF) yarıçapı, piksel
        float brightness = 0.12f;        // HDR parlaklık çarpanı (8192 parçacığa göre normalize)
        StarColorMode colorMode = StarColorMode::ByGalaxy;
        float colorA[3] = { 0.55f, 0.75f, 1.0f };  // sRGB: 1. galaksi / yavaş
        float colorB[3] = { 1.0f, 0.70f, 0.40f };  // sRGB: 2. galaksi / hızlı
        float colorC[3] = { 0.55f, 1.0f, 0.60f };  // sRGB: 3. galaksi (Yerel Küme: M33)
        bool showDarkMatter = false;     // karanlık madde ışık yaymaz; yalnızca dağılımını görmek için soluk gösterim
        float darkMatterBrightness = 0.15f;
        float speedScale = 1.5f;         // BySpeed: bu hız ve üstü colorB
        bool showBlackHoleMarkers = true; // kara delik konum işaretçisi (ışık yaymaz; yalnızca konum gösterir)
        float markerSizePx = 9.0f;
    };

    // Bir galaksinin merkezi: ışıklı parçacıklar üzerinde daralan küre yöntemi (Power ve ark. 2003, MNRAS 338, 14, §2.5).
    struct GalaxyCenter
    {
        float position[3] = {};
        float velocity[3] = {};
        uint32_t particles = 0;   // son küredeki parçacık sayısı
        bool valid = false;
    };

    struct BlackHoleState
    {
        float position[3] = {};
        float velocity[3] = {};
        float mass = 0.0f;
        float initialMass = 0.0f;
        bool alive = false;
    };

    // Backend değişiminde simülasyonun kaldığı yerden sürmesi için tüm GPU durumu.
    struct NBodySnapshot
    {
        std::vector<float> positions, velocities, accelerations;
        uint32_t count = 0;
        uint32_t blackHoleIndex[2] = {};
        float initialBlackHoleMass[2] = {};
        double time = 0.0;
        uint64_t steps = 0;
        double mergeTime = -1.0;
        float softening = 0.05f;
        float sceneRadius = 10.0f;
        float bulgeParticleMass[2] = {};
        bool IsValid() const { return count != 0; }
    };

    class NBodySimulation
    {
    public:
        void Initialize(Renderer& renderer);
        void Shutdown();

        // Başlangıç koşullarını CPU'da üretir, GPU'ya yükler ve ilk ivmeleri GPU'da hesaplar.
        void Reset(const GalaxyCollisionSetup& setup);
        // Yerel Küme (MW + M31 + M33, karanlık madde halolarıyla); bkz. LocalGroupSetup.
        void ResetLocalGroup(const LocalGroupSetup& setup);
        void Step(const NBodyStepSettings& settings);
        // viewProjection: column-major 4x4 (OpenGL kuralı). Etkin render pass'e çizer.
        void Draw(const float* viewProjection, uint32_t viewportWidth, uint32_t viewportHeight, const NBodyRenderSettings& settings);
        // Kara delik konum işaretçileri; ton eşlemeden sonra ekran hedefine (HUD olarak) çizilir.
        void DrawMarkers(const float* viewProjection, uint32_t viewportWidth, uint32_t viewportHeight, const NBodyRenderSettings& settings);

        // Kara delik durumunu GPU'dan okur (eşzamanlı küçük okuma; panel için seyrek çağrılmalı).
        void UpdateBlackHoleInfo();
        // Eşzamansız sürüm (kare döngüsü için): Request okumayı GPU kuyruğuna ekler, Poll veri hazırsa durumu günceller.
        // Hiçbiri CPU'yu GPU'yu beklemeye zorlamaz; eşzamanlı okuma her çağrıda boru hattını boşaltıp takılma yapar.
        void RequestBlackHoleInfo();
        void PollBlackHoleInfo();
        // Galaksi merkezleri: tüm konum/hızlar eşzamansız okunur, daralan küre CPU'da (yalnızca panel tanısı) hesaplanır.
        void RequestGalaxyCenters();
        void PollGalaxyCenters();
        const GalaxyCenter& GetGalaxyCenter(int galaxy) const { return m_centers[galaxy]; }
        double GetCenterTime() const { return m_centerTime; }
        const BlackHoleState& GetBlackHole(int index) const { return m_blackHoles[index]; }
        double GetMergeTime() const { return m_mergeTime; } // < 0: birleşme henüz gözlenmedi
        float GetBulgeParticleMass(int galaxy) const { return m_bulgeParticleMass[galaxy]; }
        float GetSoftening() const { return m_softening; }

        NBodySnapshot Capture();
        void Restore(const NBodySnapshot& snapshot);

        uint32_t GetParticleCount() const { return m_count; }
        double GetSimulationTime() const { return m_time; }
        uint64_t GetStepCount() const { return m_steps; }
        float GetSceneRadius() const { return m_sceneRadius; }
        bool IsReady() const { return m_count != 0; }

        static constexpr uint32_t GroupSize = 256;

    private:
        void DispatchForces(float kickFactor);
        void CreateBuffers(const void* positions, const void* velocities, const void* accelerations, uint32_t count);

        Renderer* m_renderer = nullptr;
        std::shared_ptr<ComputeShader> m_forceShader;
        std::shared_ptr<ComputeShader> m_driftShader;
        std::shared_ptr<ComputeShader> m_accreteShader;
        std::shared_ptr<ComputeShader> m_mergeShader;
        std::shared_ptr<ComputeShader> m_lossConeShader;
        std::shared_ptr<Shader> m_drawShader;
        std::shared_ptr<GpuBuffer> m_positions;      // xyz = konum, w = kütle (0: yutulmuş)
        std::shared_ptr<GpuBuffer> m_velocities;     // xyz = hız,   w = etiket bitleri (1 galaksi, 2 kara delik, 4 bulge, 8 yutulmuş)
        std::shared_ptr<GpuBuffer> m_accelerations;  // xyz = ivme

        uint32_t m_count = 0;
        uint32_t m_blackHoleIndex[2] = {};
        BlackHoleState m_blackHoles[2];
        double m_mergeTime = -1.0;
        float m_softening = 0.05f;
        float m_bulgeParticleMass[2] = {};
        uint32_t m_centerTickets[2] = {};
        double m_centerRequestTime = 0.0, m_centerTime = 0.0;
        bool m_centerStale = false;
        GalaxyCenter m_centers[3];
        uint32_t m_infoTickets[4] = {};   // 2 kara delik × (konum, hız)
        float m_infoData[4][4] = {};
        double m_infoRequestTime = 0.0;
        bool m_infoStale = false;         // okuma sürerken simülasyon sıfırlandı: sonuç atılır
        double m_time = 0.0;
        uint64_t m_steps = 0;
        float m_sceneRadius = 10.0f;
    };
}
