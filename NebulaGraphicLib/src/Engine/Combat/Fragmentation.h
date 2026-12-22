#pragma once

// Uydu parçalanması: NASA standart parçalanma modeli (NASA Standard Breakup Model, EVOLVE 4.0).
// Kaynaklar: N. L. Johnson, P. H. Krisko, J.-C. Liou, P. D. Anz-Meador, "NASA's new breakup model of EVOLVE 4.0",
// Adv. Space Res. 28(9), 1377–1384 (2001); P. Krisko, "Proper implementation of the 1998 NASA breakup model", NASA Orbital
// Debris Quarterly News 15(4), 4–5 (2011). Katsayılar ESA/TUM açık uygulamasıyla karşılaştırıldı (esa/NASA-breakup-model-cpp).
//
//  - Çarpışma: özgül enerji E_p/M_t = ½ m_p v² / M_t ≥ 40 J/g yıkıcıdır, kopan kütle M = M_t + M_p; değilse krater, M = m_p v²
//    (v km/s). Boyu Lc veya büyük parça sayısı N(Lc) = 0,1 M^0,75 Lc^−1,71 (Lc m, M kg). Patlama: N = 6 S Lc^−1,6.
//  - Alan/kütle (χ = log₁₀ A/m, m²/kg), uzay aracı parçası: Lc > 11 cm iki tepeli α N(μ₁, σ₁) + (1 − α) N(μ₂, σ₂), Lc < 8 cm
//    tek normal N(μ_soc, σ_soc), aradaki bölgede iki dağılımın doğrusal geçişi; katsayılar λ_c = log₁₀ Lc'nin parçalı doğrusal
//    işlevleri (Johnson 2001 denk. 6–7).
//  - Ortalama kesit alanı: A = 0,540424 Lc² (Lc < 1,67 mm), A = 0,556945 Lc^2,0047077; kütle m = A / (A/m).
//  - Ayrılma hızı: log₁₀ Δv ~ N(0,9 χ + 2,9; 0,4) çarpışmada, N(0,2 χ + 1,85; 0,4) patlamada (Δv m/s); yön eş yönlü (izotrop).
//  - Kütle korunumu (Krisko 2011): parçalar 1 mm'den 1 m'ye güç yasasıyla dağılır, kalan kütle 1 m üstü birkaç büyük parçaya
//    verilir. Burada Lc_min (benzetilen en küçük parça) bir kesme sınırıdır: [Lc_min, 1 m] aralığı tek tek çekilir; [1 mm, Lc_min]
//    aralığının kütlesi izlenmez ama beklenen değeriyle (E[m | Lc] = A(Lc) E[10^−χ], normal χ için 10^(−μ + σ² ln10 / 2)) toplamdan
//    düşülür; kalan kütle büyük parçalara. Böylece büyük parçaların kütlesi kesmeden bağımsızdır.
// Rastgelelik tohumludur (xorshift64*, Vigna 2016): aynı tohum aynı parça bulutunu verir.

#include <cstdint>
#include <vector>

namespace Nebula
{
    namespace Fragmentation
    {
        struct Fragment
        {
            double lc = 0.0;          // m: karakteristik boy
            double area = 0.0;        // m²
            double mass = 0.0;        // kg
            double areaToMass = 0.0;  // m²/kg
            double dv[3] = { 0, 0, 0 };   // m/s: ana cisme göre ayrılma hızı
        };

        struct Rng
        {
            uint64_t state = 0x9E3779B97F4A7C15ull;
            double Uniform();         // [0, 1)
            double Normal();          // N(0, 1), Box–Muller
        };

        // Katsayı işlevleri (uzay aracı parçası; λ = log₁₀ Lc).
        double Alpha(double lambda);
        double Mu1(double lambda);
        double Sigma1(double lambda);
        double Mu2(double lambda);
        double Sigma2(double lambda);
        double MuSmall(double lambda);
        double SigmaSmall(double lambda);
        double Area(double lc);
        // Lc_min'den büyük parça sayısı (çarpışma).
        double CollisionCount(double fragmentMass, double lcMin);
        // Çarpışmada kopan kütle: yıkıcıysa M_t + M_p, değilse m_p v² (v km/s). catastrophic çıktısı isteğe bağlı.
        double CollisionMass(double targetMass, double projectileMass, double impactSpeed, bool* catastrophic = nullptr);
        // χ = log₁₀(A/m) örneği.
        double SampleChi(double lc, Rng& rng);

        struct Settings
        {
            double lcMin = 0.1;       // m
            double lcMax = 1.0;       // m: dağılımın üst ucu (üstündeki kütle büyük parçalara)
            size_t maxCount = 600;    // izlenen en çok parça (sayı aşarsa Lc_min yükseltilir)
            int largePieces = 4;      // kalan kütlenin bölüneceği büyük parça sayısı
            bool collision = true;    // false: patlama Δv dağılımı
        };
        // [lo, hi] aralığındaki parçaların beklenen toplam kütlesi (kg): ∫ E[m | Lc] |dN/dLc| dLc, log aralıklı orta nokta toplamı.
        double ExpectedMass(double fragmentMass, double lo, double hi);
        // Kopan kütle M'yi parçalara böler: [Lc_min, Lc_max] tek tek, 1 m üstü büyük parçalar (kalan kütle). İzlenmeyen küçük
        // parçaların beklenen kütlesi (1 mm–Lc_min) dönen parçalarda yoktur.
        std::vector<Fragment> Breakup(double fragmentMass, const Settings& settings, Rng& rng);
    }
}
