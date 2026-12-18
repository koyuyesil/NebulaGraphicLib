// NebulaTests (sky): gök küresi — yıldız özdevinimi, gök arka planı dokusunun koordinat kuralı ve kalibrasyonu.
//   - Arcturus (HR 5340): J2000 → sahne tarihi açısal yer değiştirmesi |μ|·t (μα* = −1,093″/yıl, μδ = −1,998″/yıl, BSC5).
//   - Kutup kapağı ortalaması: düzgün haritada 1.
//   - Samanyolu dokusu (Assets/Sky/milkyway_2020_4k.hdr, u = 0,5 − α/2π, v = 0,5 − δ/π): galaktik düzlem bandı
//     (|b| < 5°) galaktik kutuplardan (|b| > 60°) belirgin parlak; galaktik merkez yönü (l = 0) karşı yönden (l = 180°)
//     parlak. Ekvator → galaktik: IAU 1958 sistemi, J2000 matrisi (ESA Hipparcos Cilt 1 §1.5.3, Denk. 1.5.11).
#include "TestRegistry.h"
#define NOMINMAX
#include <windows.h>
#include "Engine/Assets/ImageLoader.h"
#include "Engine/Graphics/Pbr/StarField.h"
#include "Engine/Physics/Ephemeris.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Editor/ScenePresets.h"
#include <string>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
    using namespace Nebula;
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }
    constexpr double Pi = 3.14159265358979323846, Deg = Pi / 180.0;

    // ICRS (J2000 ekvator) → galaktik, A_G'nin devriği (Hipparcos Cilt 1, Denk. 1.5.11): r_gal = A_Gᵀ r_eq.
    const double AG[9] = { -0.0548755604, +0.4941094279, -0.8676661490,
                           -0.8734370902, -0.4448296300, -0.1980763734,
                           -0.4838350155, +0.7469822445, +0.4559837762 };
    void ToGalactic(const double eq[3], double& l, double& b)
    {
        double g[3];
        for (int i = 0; i < 3; ++i) g[i] = AG[i] * eq[0] + AG[3 + i] * eq[1] + AG[6 + i] * eq[2];
        l = std::atan2(g[1], g[0]);
        b = std::asin(std::fmax(-1.0, std::fmin(1.0, g[2])));
    }

    int Run([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
    {
        setvbuf(stdout, nullptr, _IONBF, 0);
        fails = 0;
        SetCurrentDirectoryA(argv[1]);
        using SF = Pbr::StarField;
        if (argc >= 3 && std::string(argv[2]) == "--generate-menu")
        {
            // Menü arka planı: Scenes/GunesSistemi.nscene (bölüm sahnelerine dokunmaz)
            Scene scene;
            NebulaApp::BuildScenePreset(scene, NebulaApp::ScenePreset::SolarSystem);
            scene.name = "Güneş sistemi";
            std::string err;
            if (!SceneSerializer::Save(scene, "Scenes/GunesSistemi.nscene", &err)) { std::printf("sahne: %s\n", err.c_str()); return 1; }
            std::printf("Scenes/GunesSistemi.nscene yazıldı\n");
            return 0;
        }

        // Güneş merkezli menü sahnesi: gezegenler efemeris konumunda, Güneş nokta ışık, yönlü güneş yok
        {
            Scene scene;
            NebulaApp::BuildScenePreset(scene, NebulaApp::ScenePreset::SolarSystem);
            const double jd = scene.environment.epochJd;
            double worst = 0.0;
            int planets = 0;
            bool light = false;
            for (const Entity& e : scene.Entities())
            {
                if (!e.celestial || !e.active) continue;
                const auto body = static_cast<Ephemeris::Body>(e.celestial->body);
                if (body == Ephemeris::Body::Sun) { light = e.light.has_value(); continue; }
                double eq[3];
                Ephemeris::Centric(Ephemeris::Body::Sun, body, jd, eq);
                const double want = std::sqrt(eq[0] * eq[0] + eq[1] * eq[1] + eq[2] * eq[2]);
                const auto& p = e.transform.position;
                const double got = std::sqrt(double(p.x) * p.x + double(p.y) * p.y + double(p.z) * p.z);
                worst = std::fmax(worst, std::fabs(got - want) / want);
                ++planets;
            }
            Check(planets == 8, "menü sahnesi: sekiz gezegen", planets, 8);
            Check(worst < 1e-6, "gezegen–Güneş uzaklığı efemerisle aynı (bağıl)", worst, 1e-6);
            Check(light, "Güneş nokta ışık", light ? 1 : 0, 1);
        }

        // Özdevinim
        {
            Pbr::StarRecord arcturus{ 213.91542f, 19.18241f, -0.04f, 1.23f, -1.093f, -1.998f };
            double a[3], b[3];
            SF::ApparentDirection(arcturus, 2451545.0, a);
            const double jd = 2461391.5;   // 2026-12-17
            SF::ApparentDirection(arcturus, jd, b);
            const double angle = std::acos(std::fmin(1.0, a[0] * b[0] + a[1] * b[1] + a[2] * b[2])) / Deg * 3600.0;
            const double expect = std::hypot(1.093, 1.998) * (jd - 2451545.0) / 365.25;
            Check(std::fabs(angle - expect) < 0.01 * expect, "Arcturus özdevinimi J2000 → 2026-12-17 (″)", angle, expect);
            // Galaktik kutup dönüşümünün sağlaması: kuzey galaktik kutup α = 192,85948°, δ = 27,12825° → b = 90°.
            const double ngp[3] = { std::cos(27.12825 * Deg) * std::cos(192.85948 * Deg), std::cos(27.12825 * Deg) * std::sin(192.85948 * Deg), std::sin(27.12825 * Deg) };
            double l, bb;
            ToGalactic(ngp, l, bb);
            Check(std::fabs(bb / Deg - 90.0) < 1e-3, "galaktik dönüşüm: kuzey galaktik kutbu b (°)", bb / Deg, 90.0);
        }

        // Kutup kapağı
        {
            std::vector<float> flat(64 * 32 * 3, 1.0f);
            const double y = SF::PolarCapLuminance(flat.data(), 64, 32);
            Check(std::fabs(y - 1.0) < 1e-6, "düzgün haritada kutup kapağı ışıklılığı", y, 1.0);
        }

        // Samanyolu dokusunun koordinat kuralı
        {
            uint32_t w = 0, h = 0;
            std::vector<float> rgb;
            std::string err;
            if (!Assets::LoadHdrFile("Assets/Sky/milkyway_2020_4k.hdr", w, h, rgb, &err)) { std::printf("  %s\n", err.c_str()); return 1; }
            double plane = 0, planeW = 0, pole = 0, poleW = 0, center = 0, centerW = 0, anti = 0, antiW = 0;
            for (uint32_t y = 0; y < h; y += 2)
            {
                const double dec = (0.5 - (y + 0.5) / h) * Pi;
                for (uint32_t x = 0; x < w; x += 2)
                {
                    const double u = (x + 0.5) / w;
                    const double ra = (0.5 - u) * 2.0 * Pi;   // u = 0,5 − α/2π
                    const double eq[3] = { std::cos(dec) * std::cos(ra), std::cos(dec) * std::sin(ra), std::sin(dec) };
                    double l, b;
                    ToGalactic(eq, l, b);
                    const float* c = &rgb[(size_t(y) * w + x) * 3];
                    const double Y = 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
                    const double wt = std::cos(dec);
                    if (std::fabs(b) < 5.0 * Deg) { plane += wt * Y; planeW += wt; }
                    if (std::fabs(b) > 60.0 * Deg) { pole += wt * Y; poleW += wt; }
                    if (std::fabs(b) < 10.0 * Deg && std::fabs(l) < 20.0 * Deg) { center += wt * Y; centerW += wt; }
                    if (std::fabs(b) < 10.0 * Deg && std::fabs(std::fabs(l) - Pi) < 20.0 * Deg) { anti += wt * Y; antiW += wt; }
                }
            }
            const double ratio = (plane / planeW) / (pole / poleW);
            const double gc = (center / centerW) / (anti / antiW);
            std::printf("  doku %u×%u: düzlem/kutup %.2f, merkez/karşı merkez %.2f\n", w, h, ratio, gc);
            Check(ratio > 4.0, "galaktik düzlem kutuplardan parlak (oran)", ratio, 4.0);
            Check(gc > 1.5, "galaktik merkez yönü karşı yönden parlak (oran)", gc, 1.5);
            const double ncp = SF::PolarCapLuminance(rgb.data(), int(w), int(h));
            Check(ncp > 0.0, "kuzey gök kutbu kalibrasyon ışıklılığı > 0", ncp, 0.0);
        }
        std::printf("\nSonuç: %s (%d hata)\n", fails == 0 ? "TAMAM" : "BAŞARISIZ", fails);
        return fails == 0 ? 0 : 1;
    }
}

NEBULA_TEST(sky, "Gök küresi: yıldız özdevinimi, Samanyolu dokusunun koordinat kuralı ve kalibrasyonu", Run, false)
