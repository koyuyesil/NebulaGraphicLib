// NebulaTests (geodesy): WGS 84 jeodezi (Engine/Math/Geodesy). Jeodezik (φ, h) → kartezyen (NIMA TR8350.2 Denk. 4-14)
// → jeodezik gidiş-dönüşü; LC-39B'nin jeosentrik enlemi; kutupta ve yörünge yüksekliğinde yükseklik; normalin birim oluşu.
#include "TestRegistry.h"
#include "Engine/Math/Geodesy.h"

#include <cmath>
#include <cstdio>

namespace
{
    using namespace Nebula;
    int failures = 0;
    void Check(bool ok, const char* what, double measured = 0, double limit = 0)
    {
        std::printf("  %s: %s  (ölçülen %.6g, beklenen/sınır %.6g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }
    constexpr double Deg = 3.14159265358979323846 / 180.0;

    // Jeodezik → kartezyen (kutup +Z): N = a/√(1 − e² sin²φ); x = (N + h) cos φ, z = (N(1 − e²) + h) sin φ.
    void ToCartesian(double phi, double h, double r[3])
    {
        const double a = Geodesy::Wgs84A, b = Geodesy::Wgs84B, e2 = 1.0 - b * b / (a * a);
        const double N = a / std::sqrt(1.0 - e2 * std::sin(phi) * std::sin(phi));
        r[0] = (N + h) * std::cos(phi); r[1] = 0.0; r[2] = (N * (1.0 - e2) + h) * std::sin(phi);
    }

    int Run(int, char**)
    {
        failures = 0;
        const double pole[3] = { 0, 0, 1 };
        std::printf("[1] Sabitler\n");
        Check(std::fabs(Geodesy::Wgs84B - 6356752.314245) < 1e-5, "WGS 84 kutup yarıçapı (m)", Geodesy::Wgs84B, 6356752.314245);
        std::printf("[2] Gidiş-dönüş (φ, h) → r → (φ, h)\n");
        double worstH = 0.0, worstPhi = 0.0;
        for (double lat : { -89.9, -60.0, -28.6272, 0.0, 28.6272, 45.0, 75.0, 89.9 })
            for (double h : { -100.0, 0.0, 15.0, 10e3, 200e3, 2000e3, 400000e3 })
            {
                double r[3];
                ToCartesian(lat * Deg, h, r);
                const Geodesy::Geodetic g = Geodesy::FromCartesian(r, pole, Geodesy::Wgs84A, Geodesy::Wgs84B);
                worstH = std::fmax(worstH, std::fabs(g.height - h));
                worstPhi = std::fmax(worstPhi, std::fabs(g.latitude - lat * Deg));
            }
        Check(worstH < 1e-3, "en büyük yükseklik hatası (m)", worstH, 1e-3);
        Check(worstPhi < 1e-9, "en büyük enlem hatası (rad)", worstPhi, 1e-9);
        std::printf("[3] LC-39B ve kutup\n");
        const double psi = Geodesy::GeocentricFromGeodetic(28.6272 * Deg, Geodesy::Wgs84A, Geodesy::Wgs84B) / Deg;
        Check(std::fabs(psi - 28.4656) < 1e-3, "LC-39B jeosentrik enlem (°), tan ψ = (b/a)² tan φ", psi, 28.4656);
        double r[3];
        ToCartesian(28.6272 * Deg, 15.0, r);
        const Geodesy::Geodetic g = Geodesy::FromCartesian(r, pole, Geodesy::Wgs84A, Geodesy::Wgs84B);
        const double n = std::sqrt(g.up[0] * g.up[0] + g.up[1] * g.up[1] + g.up[2] * g.up[2]);
        Check(std::fabs(n - 1.0) < 1e-12, "yerel düşey birim vektör", n, 1.0);
        Check(std::fabs(std::asin(g.up[2]) / Deg - 28.6272) < 1e-6, "yerel düşeyin eğimi = jeodezik enlem (°)", std::asin(g.up[2]) / Deg, 28.6272);
        const double top[3] = { 0, 0, Geodesy::Wgs84B + 500.0 };
        Check(std::fabs(Geodesy::FromCartesian(top, pole, Geodesy::Wgs84A, Geodesy::Wgs84B).height - 500.0) < 1e-6, "kutupta yükseklik (m)",
            Geodesy::FromCartesian(top, pole, Geodesy::Wgs84A, Geodesy::Wgs84B).height, 500.0);
        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(geodesy, "Jeodezi: WGS 84 jeodezik yükseklik ve enlem, gidiş-dönüş", Run, false)
