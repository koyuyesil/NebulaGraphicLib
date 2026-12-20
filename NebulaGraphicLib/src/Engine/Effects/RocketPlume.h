#pragma once

// Roket egzoz jetinin (plume) görünür yapısı için gaz dinamiği. Görsel efektin (Pbr/PlumeRenderer) girdisini hesaplar;
// fiziği etkilemez. Yeniden kullanılabilir: lülesi olan her motor (roket, iniş aracı, jet).
//  - Lüle çıkış Mach sayısı alan oranından, çıkış basıncı izantropik bağıntıdan (Anderson, "Modern Compressible Flow",
//    3. bs. §5.4: A/A* = (1/M)[(2/(γ+1))(1 + (γ−1)/2·M²)]^((γ+1)/(2(γ−1))), p₀/p = (1 + (γ−1)/2·M²)^(γ/(γ−1))).
//  - Tam genişlemiş jet: jet dış basınca (p_a) genişleyince Mach sayısı M_j = √(2/(γ−1)·((p₀/p_a)^((γ−1)/γ) − 1)),
//    çapı D_j kütle korunumundan (aynı boğaz, A_j/A* = A/A*(M_j)). Yükseldikçe p_a düşer, jet genişler.
//  - Şok hücresi aralığı (Prandtl–Pack): L_s = 1,306·√(M_j² − 1)·D_j (Tam & Tanna 1982, "Shock associated noise of
//    supersonic jets from convergent-divergent nozzles", J. Sound Vib. 81(3)). Mach diskleri (şok elmasları) bu aralıkla dizilir.

namespace Nebula::RocketPlume
{
    struct Nozzle
    {
        double chamberPressure = 0.0;   // Pa (p₀, durma basıncı)
        double areaRatio = 1.0;         // ε = A_çıkış / A_boğaz
        double gamma = 1.2;             // özgül ısı oranı (yanma ürünleri)
        double exitRadius = 1.0;        // m
    };

    struct JetShape
    {
        double exitMach = 1.0;
        double exitPressure = 0.0;      // Pa
        double jetMach = 1.0;           // tam genişlemiş jetin Mach sayısı
        double jetRadius = 0.0;         // m, tam genişlemiş jet yarıçapı
        double cellSpacing = 0.0;       // m, şok hücresi aralığı
    };

    double AreaRatio(double mach, double gamma);                 // A/A*
    double StagnationPressureRatio(double mach, double gamma);   // p₀/p
    double SupersonicMach(double areaRatio, double gamma);       // A/A*'dan süpersonik dal
    // ambientPressure ≤ 0 (boşluk) için jet sınırsız genişler; maxRadiusRatio ile çıkış yarıçapının katında sınırlanır.
    JetShape Compute(const Nozzle& nozzle, double ambientPressure, double maxRadiusRatio = 8.0);
}
