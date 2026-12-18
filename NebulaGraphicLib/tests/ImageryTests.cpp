// NebulaTests (imagery): kademeli Dünya görüntüsü (Engine/Assets/ImageryPyramid, Assets/Earth/Paftalar).
//   - Piramit açılır; en ince düzey z12. Teksel açısı → düzey seçimi (yakında ince, uzakta kaba).
//   - Jeosentrik → jeodezik enlem (WGS 84): LC-39B jeosentrik 28,4529° → jeodezik 28,6272° (tan φ = tan ψ (a/b)²).
//   - Örnekleme: açık okyanusta (yalnız taban düzeyleri) ve kıyı açığında (ortofoto saydam, kaba düzeye inilir) mavi
//     baskın; saha içinde karada mavi baskın değil.
#include "TestRegistry.h"
#include "Engine/Assets/ImageryPyramid.h"
#include <cmath>
#include <cstdio>

namespace
{
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }
    constexpr double Pi = 3.14159265358979323846, Deg = Pi / 180.0;

    int Run(int, char**)
    {
        fails = 0;
        Nebula::ImageryPyramid p;
        std::string error;
        const bool open = p.Open("Assets/Earth/Paftalar", &error);
        Check(open, "pafta piramidi açılır", open ? 1.0 : 0.0, 1.0);
        if (!open) { std::printf("  %s\n", error.c_str()); return 1; }
        Check(p.MaxLevel() == 12, "en ince düzey z12", p.MaxLevel(), 12);
        // 1 m teksel → en ince; 0,0439° (8192 pikselli harita) → z3; 1° → z0.
        Check(p.LevelFor(1.0 / 6378137.0) == 12, "1 m teksel: z12", p.LevelFor(1.0 / 6378137.0), 12);
        Check(p.LevelFor(360.0 / 8192.0 * Deg) == 3, "8k harita tekseli: z3", p.LevelFor(360.0 / 8192.0 * Deg), 3);
        Check(p.LevelFor(1.0 * Deg) == 0, "1° teksel: z0", p.LevelFor(1.0 * Deg), 0);

        const double psi = std::atan(6356752.314245 * 6356752.314245 / (6378137.0 * 6378137.0) * std::tan(28.6272 * Deg));
        const double phi = p.GeodeticLatitude(psi) / Deg;
        Check(std::fabs(phi - 28.6272) < 1e-9, "jeosentrik → jeodezik (LC-39B)", phi, 28.6272);

        auto blue = [&](double latDeg, double lonDeg, double texelRad, float out[3]) {
            const bool ok = p.Sample(lonDeg * Deg, latDeg * Deg, texelRad, out);
            std::printf("  (%.4f, %.4f): %.3f %.3f %.3f\n", latDeg, lonDeg, out[0], out[1], out[2]);
            return ok && out[2] > out[0] + 0.02f;
        };
        float c[3];
        const double fine = 10.0 / 6378137.0;
        bool b = blue(0.0, -30.0, fine, c);
        Check(b, "Atlas okyanusu (taban düzeyi) mavi baskın", c[2] - c[0], 0.02);
        b = blue(28.62, -80.35, fine, c);
        Check(b, "LC-39B'nin ~26 km doğusu (kıyı açığı) mavi baskın", c[2] - c[0], 0.02);
        const bool land = p.Sample(-80.6620 * Deg, 28.5800 * Deg, fine, c);
        std::printf("  kara (28,58, −80,662): %.3f %.3f %.3f\n", c[0], c[1], c[2]);
        Check(land && !(c[2] > c[0] + 0.02f), "Merritt Adası iç kesimi mavi baskın değil", c[2] - c[0], 0.02);

        std::printf("\nSonuç: %s (%d hata)\n", fails == 0 ? "TAMAM" : "BAŞARISIZ", fails);
        return fails == 0 ? 0 : 1;
    }
}

NEBULA_TEST(imagery, "Kademeli Dünya görüntüsü: düzey seçimi, jeodezik enlem, kıyı geçişi", Run, false)
