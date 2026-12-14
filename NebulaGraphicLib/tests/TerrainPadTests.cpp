// NebulaTests (terrainpad): arazi tesviye bölgesi (CraterTerrain, TerrainPad). Bölge içinde yükseklik sabit ve eğim
// sıfır; geçişte yükseklik ve eğim sürekli (C¹); analitik eğim merkezi farkla karşılaştırılır; serileştirme korunur.
#include "TestRegistry.h"
#include "Engine/Physics/CraterTerrain.h"
#include "Engine/Scene/SceneSerializer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace
{
    using namespace Nebula;
    int failures = 0;
    void Check(bool ok, const char* what, double measured = 0, double limit = 0)
    {
        std::printf("  %s: %s  (ölçülen %.3g, sınır %.3g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }

    // Kuzey kutbundan (0, 1, 0) +X yönünde s metre (R yarıçaplı kürede) birim yön.
    void Direction(double R, double s, double u[3]) { const double a = s / R; u[0] = std::sin(a); u[1] = std::cos(a); u[2] = 0.0; }

    int Run(int, char**)
    {
        failures = 0;
        const double R = 1737400.0;
        ColliderComponent c;
        c.radius = float(R);
        // Pist yakınında eğim üreten bir krater (merkez 60 m ötede, Rc 25 m) ve pist (merkez kutup, düz 8 m, geçiş 12 m).
        CraterFeature k;
        Direction(R, 60.0, k.direction);
        k.radius = 25.0;
        c.craters.push_back(k);
        TerrainPad pad;
        pad.radius = 8.0; pad.blend = 12.0; pad.height = 0.4;
        c.pads.push_back(pad);
        const CraterTerrain::Shape shape = CraterTerrain::MakeShape(c, R);

        std::printf("[1] Bölge içinde yükseklik sabit, eğim sıfır\n");
        {
            double worstH = 0.0, worstG = 0.0;
            for (double s = 0.0; s <= 8.0; s += 0.5)
            {
                double u[3], g[3];
                Direction(R, s, u);
                const double h = CraterTerrain::Height(shape, u, g);
                worstH = std::max(worstH, std::fabs(h - 0.4));
                worstG = std::max(worstG, std::sqrt(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]));
            }
            Check(worstH < 1e-12, "h = 0,4 m", worstH, 1e-12);
            Check(worstG < 1e-12, "|∇h| = 0", worstG, 1e-12);
        }
        std::printf("[2] Geçişte analitik eğim = merkezi fark; sınırlarda süreklilik\n");
        {
            double worst = 0.0, jump = 0.0;
            const double e = 1e-3;
            for (double s = 7.0; s <= 22.0; s += 0.25)
            {
                double u[3], g[3], a[3], b[3];
                Direction(R, s, u);
                CraterTerrain::Height(shape, u, g);
                Direction(R, s + e, a);
                Direction(R, s - e, b);
                const double fd = (CraterTerrain::Height(shape, a) - CraterTerrain::Height(shape, b)) / (2.0 * e);
                const double t[3] = { std::cos(s / R), -std::sin(s / R), 0.0 };   // artan s yönü
                const double an = g[0] * t[0] + g[1] * t[1] + g[2] * t[2];
                worst = std::max(worst, std::fabs(an - fd));
            }
            for (double edge : { 8.0, 20.0 })
            {
                double a[3], b[3];
                Direction(R, edge - 1e-6, a);
                Direction(R, edge + 1e-6, b);
                jump = std::max(jump, std::fabs(CraterTerrain::Height(shape, a) - CraterTerrain::Height(shape, b)));
            }
            Check(worst < 1e-5, "eğim farkı (m/m)", worst, 1e-5);
            Check(jump < 1e-6, "kenarlarda yükseklik sıçraması (m)", jump, 1e-6);
        }
        std::printf("[3] Bölge dışında arazi değişmez\n");
        {
            ColliderComponent bare = c;
            bare.pads.clear();
            const CraterTerrain::Shape plain = CraterTerrain::MakeShape(bare, R);
            double u[3];
            Direction(R, 20.5, u);
            const double d = std::fabs(CraterTerrain::Height(shape, u) - CraterTerrain::Height(plain, u));
            Check(d == 0.0, "s = 20,5 m'de fark", d, 0);
            Check(shape.maxHeight >= 0.4 && shape.minHeight <= 0.4, "hmin ≤ hp ≤ hmax");
        }
        std::printf("[4] Dönen cisim (CraterTerrain::SetOrientation): h(R u) = h₀(u), eğim R ile döner\n");
        {
            // Gövde → dünya: z çevresinde 37°, sonra x çevresinde 23° (keyfi dik matris)
            const double a = 37.0 * 3.14159265358979323846 / 180.0, bb = 23.0 * 3.14159265358979323846 / 180.0;
            const double Rz[9] = { std::cos(a), -std::sin(a), 0, std::sin(a), std::cos(a), 0, 0, 0, 1 };
            const double Rx[9] = { 1, 0, 0, 0, std::cos(bb), -std::sin(bb), 0, std::sin(bb), std::cos(bb) };
            double Rm[9];
            for (int r = 0; r < 3; ++r)
                for (int q = 0; q < 3; ++q) Rm[r * 3 + q] = Rx[r * 3] * Rz[q] + Rx[r * 3 + 1] * Rz[3 + q] + Rx[r * 3 + 2] * Rz[6 + q];
            CraterTerrain::Shape turned = shape;
            CraterTerrain::SetOrientation(turned, Rm);
            double worstH = 0.0, worstG = 0.0;
            for (double s0 : { 0.0, 5.0, 14.0, 20.5, 31.0 })
            {
                double u[3], w[3], g0[3], g1[3];
                Direction(R, s0, u);
                for (int q = 0; q < 3; ++q) w[q] = Rm[q * 3] * u[0] + Rm[q * 3 + 1] * u[1] + Rm[q * 3 + 2] * u[2];
                const double h0 = CraterTerrain::Height(shape, u, g0), h1 = CraterTerrain::Height(turned, w, g1);
                worstH = std::max(worstH, std::fabs(h1 - h0));
                for (int q = 0; q < 3; ++q)
                    worstG = std::max(worstG, std::fabs(g1[q] - (Rm[q * 3] * g0[0] + Rm[q * 3 + 1] * g0[1] + Rm[q * 3 + 2] * g0[2])));
            }
            Check(turned.oriented && worstH < 1e-9, "yükseklik farkı (m)", worstH, 1e-9);
            Check(worstG < 1e-10, "eğim farkı (m/m)", worstG, 1e-10);
        }
        std::printf("[5] Serileştirme gidiş-dönüşü\n");
        {
            Scene s;
            Entity& e = s.CreateEntity("Arazi");
            e.collider = c;
            const std::string path = (std::filesystem::temp_directory_path() / "NebulaTests_pad.nscene").u8string();
            std::string err;
            Scene back;
            const bool ok = SceneSerializer::Save(s, path, &err) && SceneSerializer::Load(back, path, &err);
            const Entity* b = back.Entities().empty() ? nullptr : &back.Entities()[0];
            Check(ok && b && b->collider && b->collider->pads.size() == 1 && b->collider->pads[0].radius == 8.0 &&
                b->collider->pads[0].blend == 12.0 && b->collider->pads[0].height == 0.4, "pist alanları korunur");
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(terrainpad, "Arazi tesviye bölgesi: düz iç, C¹ geçiş, serileştirme", Run, false)
