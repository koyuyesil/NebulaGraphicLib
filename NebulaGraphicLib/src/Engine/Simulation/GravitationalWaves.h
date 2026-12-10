#pragma once

// Sarmal ikili kara delikten yayılan kütleçekim dalgaları: uzay-zaman metriği pertürbasyonu 3D ızgarada,
// tamamen GPU compute shader'ında evrilir; dalgalanma 3D bir test kafesinin öz uzunluk değişimiyle çizilir.
//
// Fizik (birimler G = c = 1, toplam kütle M = 1):
//  - Doğrusallaştırılmış Einstein denklemleri, Lorenz (harmonik) ayarında:
//        □ h̄_ij = -16π T_ij    ->    ∂²_t h̄_ij = ∇² h̄_ij + 16π T_ij
//    (Carroll 2004, "Spacetime and Geometry", §7.1-7.4; Maggiore 2008, "Gravitational Waves Vol. 1", §1.1-1.2).
//    Uzak bölgede h̄_ij = (2/r) d²I_ij/dt² verir (kuadrupol formülü, Maggiore §3.1); burada formül kullanılmaz,
//    dalga denklemi ızgarada doğrudan çözülür ve formül yalnızca panelde doğrulama için gösterilir.
//  - Kaynak: kütleçekimsel olarak bağlı bir ikilinin etkin enerji-momentum tensörü
//        T^ij = Σ_k (ρ_k v_k^i v_k^j + p_k δ^ij) + (1/4π)(∂_iΦ ∂_jΦ - ½ δ_ij |∇Φ|²)
//    Son terim Newton kütleçekim alanının gerilmesidir (Landau & Lifshitz, "Classical Theory of Fields", §96;
//    Maggiore §3.1.2): onsuz ∂_μ T^μν ≠ 0 olur ve dalga yanlış çıkar. Kara delikler ızgarada çözülebilmeleri için
//    R yarıçaplı, kendi çekimiyle hidrostatik dengede n = 1 politrop küreleridir (Lane-Emden analitik çözümü;
//    Chandrasekhar 1939, "An Introduction to the Study of Stellar Structure", bölüm IV):
//        ρ = (π m / 4R³) sin ξ / ξ,  ξ = π r / R;   p = (2R²/π) ρ²;   Φ_iç = -(m/R)(1 + sin ξ / ξ),  Φ_dış = -m / r.
//    Kompakt destek önemlidir: kürenin dışında potansiyel tam olarak -m/r olduğundan (Newton kabuk teoremi) iki küre
//    örtüşmedikçe aralarındaki kuvvet tam Kepler kuvvetidir ve kaynak, yörüngeyle tutarlı olarak korunur.
//    (Plummer küresi bu nedenle uygun değildir: r⁻⁵ kuyruğu karşılıklı gerilmeyi ~%50 zayıflatır.)
//  - Yörünge: dairesel Kepler yörüngesi + kuadrupol ışınım tepkisi (Peters 1964, Phys. Rev. 136, B1224):
//        da/dt = -(64/5) μ M² / a³   ->   a(t) = (a0⁴ - (256/5) μ M² t)^(1/4)
//        φ(t)  = 8 √M / (5k) · (a0^(5/2) - a^(5/2)),  k = (256/5) μ M²   (ω = √(M/a³) integrali, kapalı biçim)
//  - YAKLAŞIK YÖNTEM (kullanıcı onaylı): zayıf alan (doğrusal teori) ve 2.5PN mertebesinde ışınım tepkisi.
//    Kaynak, toplam kütlenin Schwarzschild ISCO'sunda (a = 6M, test kütle limiti) susar; birleşme ve sönümlenme
//    doğrusal teoride hesaplanamaz. ISCO'dan sonra nedensel olarak bu evreden etkilenen bölge (r < t - t_ISCO)
//    "geçersiz" olarak soluk çizilir.
//  - Sayısal yöntem: ikinci mertebe merkezi farklar (7 noktalı Laplace), zamanda leapfrog, CFL dt = 0,5 dx
//    (kararlılık sınırı dx/√3). Dış sınır: Sommerfeld giden dalga koşulu ∂_t f + (x^i/r) ∂_i f + f/r = 0,
//    ileri Euler + rüzgâr yönlü farklar (Alcubierre 2008, "Introduction to 3+1 Numerical Relativity",
//    giden dalga sınır koşulu).
//  - Görselleştirme: TT ayarında serbest test kütleleri koordinatta durur, aralarındaki öz uzunluk değişir:
//        δL / L = ½ h^TT_ij n^i n^j,   h^TT = Λ(n̂) h̄   (Maggiore §1.2-1.3; Schutz 2009, §9.1)
//    Kafes, uzayın bu metriğe göre ölçülen öz uzunluklarını düz 3B'de gösterir: düğüm yer değiştirmeleri u,
//    her kenarın (6 eksen + 12 yüz köşegeni) uzunluk değişimi metrikten gelen öz uzunluk değişimine en küçük
//    kareler anlamında en iyi uyacak biçimde çözülür (doğrusal elastik gömme; kenar uzunluğu = yay dinlenme boyu):
//        min_u Σ_kenar ( ê·(u_b - u_a) - |ab| · ½ A ê·h^TT·ê )²  +  κ Σ |u|²
//    GPU'da her karede Jacobi yinelemeleriyle (önceki karenin çözümünden başlayarak) çözülür. Kenarlar düğümleri
//    paylaştığı için kafes hiçbir yerde kopmaz.
//    YAKLAŞIK YÖNTEM (görselleştirme): dalga uzayı eğer (Riemann ~ k² h), eğri bir 3B uzay düz 3B'ye uzunlukları
//    tam koruyarak gömülemez; kalan uyumsuzluk en küçük kareler ile kenarlara dağıtılır. κ küçük bir sabitleme
//    terimidir (katı öteleme/dönmeyi sabitler). A, panelde etiketli görsel büyütmedir (fiziğe dokunmaz).
//    Çizim iki yolla yapılabilir: (1) kenarlar çizgi olarak (vertex shader); (2) piksel shader: kafes, deforme
//    edilmiş ince bölünmüş yapraklar olarak çizilir, çizgiler ve gerilme rengi piksel başına referans koordinattan
//    üretilir (ekran-uzayı türeviyle sabit piksel kalınlığı ve kenar yumuşatma).

#include "../Graphics/Renderer/Renderer.h"

#include <cstdint>
#include <memory>

namespace Nebula
{
    struct GravitationalWaveSetup
    {
        uint32_t gridSize = 160;          // ızgara hücre sayısı (her eksende)
        float domainHalfSize = 128.0f;    // ızgara [-L, L]³, M biriminde
        float massRatio = 1.0f;           // q = m2 / m1 (m1 + m2 = 1)
        float initialSeparation = 12.0f;  // a0, M biriminde
        float sourceRadiusCells = 2.0f;   // politrop küre yarıçapı R = bu * dx (örtüşmeme: 2R < a_ISCO)
    };

    struct GravitationalWaveStepSettings
    {
        int stepsPerFrame = 1;
        bool paused = false;
    };

    enum class GravitationalWaveLatticeMode
    {
        Lines,        // kenarlar çizgi geometrisi (vertex shader)
        PixelShader   // deforme yapraklar, çizgiler piksel shader'da
    };

    struct GravitationalWaveRenderSettings
    {
        GravitationalWaveLatticeMode mode = GravitationalWaveLatticeMode::PixelShader;
        int relaxIterations = 48;         // kare başına Jacobi yinelemesi (kafes gömme)
        float lineWidthPx = 1.6f;         // piksel shader çizgi kalınlığı
        int sheetTessellation = 6;        // piksel shader: kafes hücresi başına yaprak bölünmesi
        int latticeNodes = 13;            // kafes düğümü (her eksende)
        float latticeHalfSize = 100.0f;   // kafes [-L, L]³, M biriminde
        bool orbitalPlaneOnly = false;    // yalnızca yörünge düzlemindeki kafes katmanı
        float amplification = 150.0f;     // görsel büyütme: çizilen gerilme = katsayı × gerçek gerilme
        float brightness = 1.0f;          // HDR
        float strainColorGain = 6.0f;     // gerilme renk doygunluğu (büyütülmüş gerilmeye göre)
        bool depthCue = true;             // uzak kenarları soldur (derinlik algısı)
        float bodySizePx = 7.0f;
    };

    struct GravitationalWaveProbe
    {
        float radius = 0.0f;              // ölçüm noktası: +y ekseni (yörünge düzlemine dik), r = 0,75 L, M
        float simulatedAmplitude = 0.0f;  // √(h+² + h×²), ızgaradan
        float quadrupoleAmplitude = 0.0f; // 4 μ M / (a(t - r) r), kuadrupol formülü (yüzü dönük ikili)
        bool waveArrived = false;
    };

    class GravitationalWaveSimulation
    {
    public:
        void Initialize(Renderer& renderer);
        void Shutdown();
        void Reset(const GravitationalWaveSetup& setup);
        void Step(const GravitationalWaveStepSettings& settings);
        // cameraDistance: kameranın merkeze uzaklığı (derinlik soldurması için).
        void Draw(const float* viewProjection, uint32_t viewportWidth, uint32_t viewportHeight, float cameraDistance,
            const GravitationalWaveRenderSettings& settings);
        // Ölçüm noktasındaki h: Request okumayı GPU kuyruğuna ekler, Poll hazırsa sonucu alır (ikisi de beklemez).
        void RequestProbe();
        void PollProbe();

        bool IsReady() const { return m_gridSize != 0; }
        double GetTime() const { return m_time; }
        uint64_t GetStepCount() const { return m_steps; }
        float GetTimeStep() const { return m_dt; }
        float GetCellSize() const { return m_dx; }
        uint32_t GetGridSize() const { return m_gridSize; }
        const GravitationalWaveSetup& GetSetup() const { return m_setup; }
        const GravitationalWaveProbe& GetProbe() const { return m_probe; }

        // Peters 1964 yörüngesi (panel ve doğrulama için; GPU aynı kapalı biçimi kullanır).
        static constexpr double IscoSeparation = 6.0;  // toplam kütlenin Schwarzschild ISCO'su (test kütle limiti)
        double Separation(double t) const;
        double OrbitalFrequency(double t) const;      // ω = √(M / a³)
        double IscoTime() const;

    private:
        Renderer* m_renderer = nullptr;
        std::shared_ptr<ComputeShader> m_waveShader;
        std::shared_ptr<ComputeShader> m_nodeStrainShader;
        std::shared_ptr<ComputeShader> m_relaxShader;
        std::shared_ptr<Shader> m_drawShader;
        // Kafes: düğümlerdeki h^TT (A, B) ve düğüm yer değiştirmesi (ping-pong).
        std::shared_ptr<GpuBuffer> m_nodeStrain[2];
        std::shared_ptr<GpuBuffer> m_nodeDisplacement[2];
        uint32_t m_latticeNodes = 0;
        float m_latticeHalfSize = 0.0f;
        uint32_t m_probeTickets[2] = {};
        double m_probeRequestTime = 0.0;
        float m_probeRequestRadius = 0.0f;
        bool m_probeStale = false;
        void EnsureLattice(uint32_t nodes, float halfSize);
        // Her zaman seviyesi iki buffer: A = (h̄xx, h̄yy, h̄zz, h̄xy), B = (h̄xz, h̄yz, -, -).
        std::shared_ptr<GpuBuffer> m_current[2];
        std::shared_ptr<GpuBuffer> m_previous[2];

        GravitationalWaveSetup m_setup;
        GravitationalWaveProbe m_probe;
        uint32_t m_gridSize = 0;
        float m_dx = 1.0f;
        float m_dt = 0.5f;
        double m_time = 0.0;
        uint64_t m_steps = 0;
    };
}
