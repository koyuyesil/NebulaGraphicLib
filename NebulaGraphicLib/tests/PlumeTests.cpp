// NebulaTests (plume): roket egzoz jetinin gaz dinamiği (Engine/Effects/RocketPlume). İzantropik bağıntıların tersinirliği,
// RS-25 (ε = 69,5, p₀ = 20,75 MPa, γ = 1,2) için deniz seviyesinde çıkış Mach sayısı ve aşırı genişleme, tam genişlemiş
// jet Mach sayısı ve Prandtl–Pack şok hücresi aralığı (elle hesapla karşılaştırma), yükseldikçe jetin genişlemesi.
#include "TestRegistry.h"
#include "Engine/Effects/RocketPlume.h"

#include <cmath>
#include <cstdio>

namespace
{
    using namespace Nebula;
    int failures = 0;
    void Check(bool ok, const char* what, double measured = 0, double limit = 0)
    {
        std::printf("  %s: %s  (ölçülen %.5g, beklenen/sınır %.5g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }

    int Run(int, char**)
    {
        failures = 0;
        std::printf("[1] İzantropik bağıntılar\n");
        Check(std::fabs(RocketPlume::AreaRatio(1.0, 1.4) - 1.0) < 1e-12, "A/A*(M = 1) = 1", RocketPlume::AreaRatio(1.0, 1.4), 1.0);
        // Anderson Tablo A.1 (γ = 1,4): M = 3 → A/A* = 4,235, p₀/p = 36,73
        Check(std::fabs(RocketPlume::AreaRatio(3.0, 1.4) - 4.2346) < 1e-3, "A/A*(M = 3, γ = 1,4)", RocketPlume::AreaRatio(3.0, 1.4), 4.2346);
        Check(std::fabs(RocketPlume::StagnationPressureRatio(3.0, 1.4) - 36.733) < 1e-2, "p₀/p(M = 3, γ = 1,4)",
            RocketPlume::StagnationPressureRatio(3.0, 1.4), 36.733);
        Check(std::fabs(RocketPlume::SupersonicMach(4.2346, 1.4) - 3.0) < 1e-3, "süpersonik dal tersi", RocketPlume::SupersonicMach(4.2346, 1.4), 3.0);

        std::printf("[2] RS-25 jeti (ε 69,5, p₀ 20,75 MPa, γ 1,2, r_e 1,15 m)\n");
        RocketPlume::Nozzle n;
        n.chamberPressure = 20.75e6; n.areaRatio = 69.5; n.gamma = 1.2; n.exitRadius = 1.15;
        const RocketPlume::JetShape sea = RocketPlume::Compute(n, 101325.0);
        Check(std::fabs(sea.exitMach - 4.629) < 1e-2, "çıkış Mach sayısı", sea.exitMach, 4.629);
        Check(sea.exitPressure < 101325.0, "deniz seviyesinde aşırı genişlemiş (p_e < p_a, Pa)", sea.exitPressure, 101325.0);
        Check(std::fabs(sea.jetMach - 3.779) < 1e-2, "tam genişlemiş jet Mach sayısı", sea.jetMach, 3.779);
        Check(sea.jetRadius < n.exitRadius, "aşırı genişlemiş jet daralır (m)", sea.jetRadius, n.exitRadius);
        Check(std::fabs(sea.cellSpacing - 5.958) < 0.02, "şok hücresi aralığı (m)", sea.cellSpacing, 5.958);

        std::printf("[3] Yükseklikle genişleme\n");
        const RocketPlume::JetShape high = RocketPlume::Compute(n, 5000.0);   // ~20 km
        Check(high.jetRadius > n.exitRadius, "az genişlemiş jet açılır (m)", high.jetRadius, n.exitRadius);
        Check(high.cellSpacing > sea.cellSpacing, "hücre aralığı büyür (m)", high.cellSpacing, sea.cellSpacing);
        const RocketPlume::JetShape vac = RocketPlume::Compute(n, 0.0);
        Check(std::fabs(vac.jetRadius - 8.0 * n.exitRadius) < 1e-9 && vac.cellSpacing == 0.0, "boşlukta sınır yarıçap, şok hücresi yok",
            vac.jetRadius, 8.0 * n.exitRadius);

        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(plume, "Egzoz jeti: izantropik lüle, tam genişlemiş jet, Prandtl–Pack şok hücreleri", Run, false)
