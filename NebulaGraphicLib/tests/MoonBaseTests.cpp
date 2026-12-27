// NebulaTests (moonbase): bölgesel yükseklik haritası (ReliefPatch) ve üssün gerçek zemine oturması. Karışım kuşağında yüzey C¹'dir,
// pencerenin dışında küresel harita bit düzeyinde aynıdır, analitik eğim merkezi farkla uyuşur; sahnedeki nesneler motorun hesapladığı
// zemine değer; serileştirme korunur.
#include "TestRegistry.h"
#include "Engine/Physics/CraterTerrain.h"
#include "Engine/Scene/SceneSerializer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

namespace
{
    using namespace Nebula;
    int failures = 0;
    void Check(bool ok, const char* what, double measured = 0, double limit = 0)
    {
        std::printf("  %s: %s  (ölçülen %.4g, sınır %.4g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }
    constexpr double Deg = 3.14159265358979323846 / 180.0;

    // Gövde çerçevesindeki enlem/boylam → yerel birim yön (Fᵀ b).
    void LocalDirection(const double F[9], double lat, double lon, double u[3])
    {
        const double b[3] = { std::cos(lat * Deg) * std::cos(lon * Deg), std::cos(lat * Deg) * std::sin(lon * Deg), std::sin(lat * Deg) };
        for (int k = 0; k < 3; ++k) u[k] = F[k] * b[0] + F[3 + k] * b[1] + F[6 + k] * b[2];
        const double l = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
        for (int k = 0; k < 3; ++k) u[k] /= l;
    }

    void TestScene(const char* path)
    {
        std::printf("%s\n", path);
        Scene scene;
        std::string error;
        if (!SceneSerializer::Load(scene, path, &error)) { std::printf("  %s\n", error.c_str()); Check(false, "sahne okunur"); return; }
        const Entity* moon = nullptr;
        for (const Entity& e : scene.Entities()) if (e.name == "Ay") moon = &e;
        if (!moon || !moon->collider) { Check(false, "Ay çarpıştırıcısı var"); return; }
        const ColliderComponent& c = *moon->collider;
        Check(c.craters.empty(), "elle konmuş krater yok: arazi yalnız ölçülmüş veriden", static_cast<double>(c.craters.size()), 0.0);
        const double R = c.radius;
        const CraterTerrain::Shape shape = CraterTerrain::MakeShape(c, R, &error);
        if (!shape.relief || !shape.patch) { std::printf("  %s\n", error.c_str()); Check(false, "küresel ve bölgesel harita yüklenir"); return; }

        // Yalnız topoğrafya (krater ve pist yok): pencereli ve penceresiz iki yüzey.
        ColliderComponent bare = c, global = c;
        bare.craters.clear(); bare.pads.clear();
        global.craters.clear(); global.pads.clear(); global.reliefPatch.clear();
        const CraterTerrain::Shape fine = CraterTerrain::MakeShape(bare, R), coarse = CraterTerrain::MakeShape(global, R);
        const double* w = c.reliefPatchWindow;
        double u[3];
        double outside = 0.0, edge = 0.0, slope = 0.0, difference = 0.0, low = 1e9, high = -1e9;
        for (int i = 0; i <= 40; ++i)
        {
            const double f = i / 40.0;
            const double lat = w[1] + (w[3] - w[1]) * f, lon = w[0] + (w[2] - w[0]) * f;
            const double points[4][2] = { { lat, w[0] }, { lat, w[2] }, { w[1], lon }, { w[3], lon } };
            for (int side = 0; side < 4; ++side)
                for (double step : { -1e-3, 1e-7 })   // pencerenin 30 m dışı; kenarın hemen içi
                {
                    double la = points[side][0], lo = points[side][1];
                    if (side == 0) lo += step; else if (side == 1) lo -= step; else if (side == 2) la += step; else la -= step;
                    LocalDirection(c.reliefFrame, la, lo, u);
                    const double d = std::fabs(CraterTerrain::Height(fine, u) - CraterTerrain::Height(coarse, u));
                    (step < 0.0 ? outside : edge) = std::max(step < 0.0 ? outside : edge, d);
                }
        }
        Check(outside == 0.0, "pencerenin dışında küresel harita aynen", outside, 0.0);
        Check(edge < 1e-6, "kenarda sıçrama yok (m)", edge, 1e-6);
        for (int i = 1; i < 60; ++i)
            for (int j = 1; j < 60; ++j)
            {
                LocalDirection(c.reliefFrame, w[1] + (w[3] - w[1]) * (i + 0.37) / 61.0, w[0] + (w[2] - w[0]) * (j + 0.19) / 61.0, u);
                double grad[3];
                const double h = CraterTerrain::Height(fine, u, grad);
                difference = std::max(difference, std::fabs(h - CraterTerrain::Height(coarse, u)));
                low = std::min(low, h); high = std::max(high, h);
                // Teğet yönlerde merkezi fark: ±1 m.
                const double a[3] = { std::fabs(u[0]) < 0.6 ? 1.0 : 0.0, std::fabs(u[0]) < 0.6 ? 0.0 : 1.0, 0.0 };
                double e[3] = { a[1] * u[2] - a[2] * u[1], a[2] * u[0] - a[0] * u[2], a[0] * u[1] - a[1] * u[0] };
                const double l = std::sqrt(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
                double plus[3], minus[3];
                for (int k = 0; k < 3; ++k) { e[k] /= l; plus[k] = u[k] + e[k] / R; minus[k] = u[k] - e[k] / R; }
                const double numeric = 0.5 * (CraterTerrain::Height(fine, plus) - CraterTerrain::Height(fine, minus));
                slope = std::max(slope, std::fabs(numeric - (grad[0] * e[0] + grad[1] * e[1] + grad[2] * e[2])));
            }
        Check(slope < 1e-3, "analitik eğim = merkezi fark", slope, 1e-3);
        Check(difference > 50.0 && difference < 3000.0, "ince harita kaba haritanın kaçırdığı şekli taşır (m)", difference, 3000.0);
        Check(low >= fine.minHeight && high <= fine.maxHeight, "yükseklik sınırların içinde", high, fine.maxHeight);

        // Fizik adımı başına maliyet (bilgi): şekil her adımda yeniden kurulur.
        for (const ColliderComponent* which : { &global, &bare })
        {
            const auto start = std::chrono::steady_clock::now();
            double sum = 0.0;
            for (int i = 0; i < 20000; ++i) sum += CraterTerrain::MakeShape(*which, R).maxHeight;
            const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / 20000.0;
            std::printf("  bilgi: MakeShape (%s) %.2f us%s\n", which == &bare ? "bölgeli" : "küresel", us, sum > 0.0 ? "" : "!");
        }

        // Üs: nesnelerin tabanı motorun zemininde. Modellerin sıfırı tabandadır; kayalar kısmen gömülüdür.
        double worst = 0.0;
        int checked = 0;
        for (const Entity& e : scene.Entities())
        {
            const bool base = e.name == "Yaşam modülü" || e.name == "Güneş paneli" || e.name == "Haberleşme anteni" || e.name == "Gezgin" || e.name == "Kargo"
                || e.name == "İniş pisti" || e.name == "İşaret direği";
            if (!base && e.name != "Kaya") continue;
            const double p[3] = { e.transform.position.x - moon->transform.position.x, e.transform.position.y - moon->transform.position.y,
                e.transform.position.z - moon->transform.position.z };
            const double r = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]), d[3] = { p[0] / r, p[1] / r, p[2] / r };
            const double gap = r - R - CraterTerrain::Height(shape, d), limit = base ? 0.4 : 1.6 * e.transform.scale.x;
            worst = std::max(worst, std::fabs(gap) / limit);
            if (std::fabs(gap) > limit) std::printf("    %s: zeminden %.3f m\n", e.name.c_str(), gap);
            ++checked;
        }
        Check(checked >= 60 && worst <= 1.0, "üs nesneleri zemine oturur (en büyük fark / pay)", worst, 1.0);

        const std::filesystem::path copy = std::filesystem::temp_directory_path() / "nebula_moonbase_test.nscene";
        Scene again;
        const bool ok = SceneSerializer::Save(scene, copy.u8string(), &error) && SceneSerializer::Load(again, copy.u8string(), &error);
        std::error_code ec;
        std::filesystem::remove(copy, ec);
        const Entity* m = nullptr;
        for (const Entity& e : again.Entities()) if (e.name == "Ay") m = &e;
        Check(ok && m && m->collider && m->collider->reliefPatch == c.reliefPatch && std::equal(w, w + 4, m->collider->reliefPatchWindow)
            && m->collider->reliefPatchBlend == c.reliefPatchBlend, "bölgesel harita kaydedilip okunur");
    }

    int Run(int, char**)
    {
        failures = 0;
        TestScene("Scenes/Test/OrionBulusma.nscene");
        TestScene("Scenes/Test/KenetlenmeTesti.nscene");
        std::printf(failures ? "Sonuç: %d BAŞARISIZ\n" : "Sonuç: hepsi geçti\n", failures);
        return failures;
    }
}

NEBULA_TEST(moonbase, "Ay üssü: bölgesel ince yükseklik haritası, üssün gerçek zemine oturması", Run, false)
