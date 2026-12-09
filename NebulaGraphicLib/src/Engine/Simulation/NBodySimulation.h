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

#include "../Graphics/Renderer/Renderer.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace Nebula
{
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

    struct NBodyStepSettings
    {
        float timeStep = 0.004f;         // dt (simülasyon birimi)
        int stepsPerFrame = 3;
        bool paused = false;
        bool blackHoleSinks = true;      // yutma ve kara delik birleşmesi
        float accretionRadius = 0.04f;   // yutak yarıçapı
        float mergeRadius = 0.1f;        // kara delik birleşme yarıçapı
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
        float speedScale = 1.5f;         // BySpeed: bu hız ve üstü colorB
        bool showBlackHoleMarkers = true; // kara delik konum işaretçisi (ışık yaymaz; yalnızca konum gösterir)
        float markerSizePx = 9.0f;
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
        bool IsValid() const { return count != 0; }
    };

    class NBodySimulation
    {
    public:
        void Initialize(Renderer& renderer);
        void Shutdown();

        // Başlangıç koşullarını CPU'da üretir, GPU'ya yükler ve ilk ivmeleri GPU'da hesaplar.
        void Reset(const GalaxyCollisionSetup& setup);
        void Step(const NBodyStepSettings& settings);
        // viewProjection: column-major 4x4 (OpenGL kuralı). Etkin render pass'e çizer.
        void Draw(const float* viewProjection, uint32_t viewportWidth, uint32_t viewportHeight, const NBodyRenderSettings& settings);
        // Kara delik konum işaretçileri; ton eşlemeden sonra ekran hedefine (HUD olarak) çizilir.
        void DrawMarkers(const float* viewProjection, uint32_t viewportWidth, uint32_t viewportHeight, const NBodyRenderSettings& settings);

        // Kara delik durumunu GPU'dan okur (eşzamanlı küçük okuma; panel için seyrek çağrılmalı).
        void UpdateBlackHoleInfo();
        const BlackHoleState& GetBlackHole(int index) const { return m_blackHoles[index]; }
        double GetMergeTime() const { return m_mergeTime; } // < 0: birleşme henüz gözlenmedi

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
        std::shared_ptr<Shader> m_drawShader;
        std::shared_ptr<GpuBuffer> m_positions;      // xyz = konum, w = kütle (0: yutulmuş)
        std::shared_ptr<GpuBuffer> m_velocities;     // xyz = hız,   w = etiket bitleri (1 galaksi, 2 kara delik, 4 bulge, 8 yutulmuş)
        std::shared_ptr<GpuBuffer> m_accelerations;  // xyz = ivme

        uint32_t m_count = 0;
        uint32_t m_blackHoleIndex[2] = {};
        BlackHoleState m_blackHoles[2];
        double m_mergeTime = -1.0;
        float m_softening = 0.05f;
        double m_time = 0.0;
        uint64_t m_steps = 0;
        float m_sceneRadius = 10.0f;
    };
}
