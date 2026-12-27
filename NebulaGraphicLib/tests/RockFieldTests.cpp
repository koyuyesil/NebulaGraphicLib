// NebulaTests (rockfield): kaya alanı (RockField) ve regolit ayrıntı dokusu. Sayı yoğunluğu ve kapladığı alan Golombek & Rapp 1997
// bağıntısına uyar; üretim belirlenimcidir; kayalar yüzeye oturur, kayasız bölgede kaya yoktur; hücreler küp yüzü kenarında da
// daireyi boşluksuz kaplar; serileştirme korunur.
#include "TestRegistry.h"
#include "Engine/Assets/ProceduralTextures.h"
#include "Engine/Graphics/Pbr/PbrRenderer.h"
#include "Engine/Physics/RockField.h"
#include "Engine/Scene/SceneSerializer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <set>
#include <tuple>

namespace
{
    using namespace Nebula;
    int failures = 0;
    void Check(bool ok, const char* what, double measured = 0, double limit = 0)
    {
        std::printf("  %s: %s  (ölçülen %.4g, sınır %.4g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }
    constexpr double Pi = 3.14159265358979323846;
    double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

    std::vector<RockField::Rock> Gather(const RockFieldComponent& field, const CraterTerrain::Shape& shape, const double dir[3], double reach, int c)
    {
        std::vector<RockField::Cell> cells;
        RockField::CellsAround(field, c, shape.radius, dir, reach, cells);
        std::vector<RockField::Rock> all, in;
        for (const RockField::Cell& cell : cells) RockField::Build(field, shape, cell, all);
        for (const RockField::Rock& r : all)
        {
            const double l = std::sqrt(Dot(r.position, r.position));
            if (std::acos(std::min(Dot(r.position, dir) / l, 1.0)) * shape.radius <= reach) in.push_back(r);
        }
        return in;
    }

    int Run(int, char**)
    {
        failures = 0;
        const double R = 1737400.0;
        ColliderComponent collider;
        collider.radius = float(R);
        CraterFeature k;
        k.radius = 25.0;
        k.direction[0] = std::sin(60.0 / R); k.direction[1] = std::cos(60.0 / R); k.direction[2] = 0.0;
        collider.craters.push_back(k);
        const CraterTerrain::Shape shape = CraterTerrain::MakeShape(collider, R);
        RockFieldComponent field;
        field.seed = 17;
        // Üç yer: yüz ortası, iki yüzün kenarı, üç yüzün köşesi.
        const double places[3][3] = { { 0, 1, 0 }, { std::sqrt(0.5), std::sqrt(0.5), 0 }, { std::sqrt(1.0 / 3), std::sqrt(1.0 / 3), std::sqrt(1.0 / 3) } };

        std::printf("[1] Dağılım: sayı yoğunluğu ve kaplanan alan\n");
        {
            const double q = RockField::DecayRate(field.coverage);
            Check(std::fabs(q - (1.79 + 0.152 / 0.02)) < 1e-12, "q(k) = 1,79 + 0,152/k", q, 9.39);
            for (const auto& place : places)
                for (int c = 0; c < RockField::ClassCount(field); ++c)
                {
                    double low, high;
                    RockField::ClassRange(field, c, low, high);
                    const double reach = c < 2 ? 60.0 : 200.0, area = Pi * reach * reach;
                    const std::vector<RockField::Rock> rocks = Gather(field, shape, place, reach, c);
                    const double expected = RockField::NumberDensity(field.coverage, low, high) * area;
                    // Poisson: 5 standart sapma.
                    Check(std::fabs(double(rocks.size()) - expected) < 5.0 * std::sqrt(expected), "sayı beklenenin 5σ içinde", double(rocks.size()), expected);
                    double covered = 0.0, smallest = 1e9, largest = 0.0;
                    for (const RockField::Rock& r : rocks)
                    {
                        covered += Pi * 0.25 * r.diameter * r.diameter;
                        smallest = std::min(smallest, double(r.diameter)); largest = std::max(largest, double(r.diameter));
                    }
                    const double fraction = field.coverage * (std::exp(-q * low) - std::exp(-q * high));
                    Check(std::fabs(covered / area - fraction) < 0.15 * fraction, "kaplanan alan F(low) − F(high)", covered / area, fraction);
                    Check(smallest >= low * 0.999999 && largest <= high * 1.000001, "çaplar sınıf aralığında", smallest, low);
                }
        }
        std::printf("[2] Belirlenimcilik ve hücre bağımsızlığı\n");
        {
            const auto start = std::chrono::steady_clock::now();
            const std::vector<RockField::Rock> a = Gather(field, shape, places[0], 30.0, 0);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            std::printf("  bilgi: %zu kaya %.2f ms\n", a.size(), ms);
            const double shifted[3] = { std::sin(20.0 / R), std::cos(20.0 / R), 0.0 };   // başka yerden bakınca aynı kayalar
            const std::vector<RockField::Rock> b = Gather(field, shape, shifted, 60.0, 0);
            std::set<std::tuple<double, double, double>> set;
            for (const RockField::Rock& r : b) set.insert({ r.position[0], r.position[1], r.position[2] });
            size_t missing = 0;
            for (const RockField::Rock& r : a) missing += set.count({ r.position[0], r.position[1], r.position[2] }) ? 0 : 1;
            Check(!a.empty() && missing == 0, "20 m öteden bakınca kayalar yerinde", double(missing), 0);
            RockFieldComponent other = field;
            other.seed = 18;
            const std::vector<RockField::Rock> d = Gather(other, shape, places[0], 30.0, 0);
            Check(!d.empty() && d.front().position[0] != a.front().position[0], "başka tohum başka alan verir");
        }
        std::printf("[3] Yerleşim: yüzey, duruş, kayasız bölge\n");
        {
            RockFieldComponent cleared = field;
            RockFieldComponent::Clearing clearing;
            clearing.radius = 12.0;
            cleared.clearings.push_back(clearing);
            double worstHeight = 0.0, worstUp = 1.0, worstUnit = 0.0, nearest = 1e9;
            for (const RockField::Rock& r : Gather(cleared, shape, places[0], 80.0, 0))
            {
                const double l = std::sqrt(Dot(r.position, r.position)), u[3] = { r.position[0] / l, r.position[1] / l, r.position[2] / l };
                double grad[3], n[3];
                const double h = CraterTerrain::Height(shape, u, grad);
                CraterTerrain::SurfaceNormal(shape, u, h, grad, n);
                worstHeight = std::max(worstHeight, std::fabs(l - R - h));
                const double x = r.rotation[0], y = r.rotation[1], z = r.rotation[2], w = r.rotation[3];
                worstUnit = std::max(worstUnit, std::fabs(x * x + y * y + z * z + w * w - 1.0));
                const double up[3] = { 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w) };
                worstUp = std::min(worstUp, Dot(up, n));
                nearest = std::min(nearest, std::acos(std::min(u[1], 1.0)) * R);
            }
            Check(worstHeight < 1e-6, "kaya çarpışma yüzeyinde (m)", worstHeight, 1e-6);
            Check(worstUnit < 1e-5, "dördey birim", worstUnit, 1e-5);
            Check(worstUp > std::cos(0.2) - 1e-5, "eğiklik ≤ 0,2 rad (krater duvarı dahil)", worstUp, std::cos(0.2));
            Check(nearest >= 12.0 - 1e-3 && nearest < 15.0, "kayasız bölge boş, çevresi dolu (m)", nearest, 12.0);
        }
        std::printf("[4] Serileştirme\n");
        {
            Scene s;
            Entity& e = s.CreateEntity("Yüzey");
            e.meshRenderer = MeshRendererComponent{};
            e.meshRenderer->material.detailMap = "builtin:regolith";
            e.meshRenderer->material.detailTile = 2.5f;
            e.meshRenderer->material.detailStrength = 0.75f;
            e.rockField = field;
            e.rockField->meshes = { "model:a b/tas.glb" };
            e.rockField->clearings.push_back({ { 0.0, 0.0, 1.0 }, 7.5 });
            const std::filesystem::path path = std::filesystem::temp_directory_path() / "nebula_rockfield_test.nscene";
            std::string error;
            Scene t;
            const bool ok = SceneSerializer::Save(s, path.u8string(), &error) && SceneSerializer::Load(t, path.u8string(), &error);
            std::error_code ec;
            std::filesystem::remove(path, ec);
            const Entity* o = ok && !t.Entities().empty() ? &t.Entities().front() : nullptr;
            Check(o && o->rockField && o->rockField->seed == 17 && o->rockField->meshes == e.rockField->meshes && o->rockField->clearings.size() == 1
                && o->rockField->clearings[0].radius == 7.5 && o->rockField->maxDiameter == field.maxDiameter, "kaya alanı korunur");
            Check(o && o->meshRenderer && o->meshRenderer->material.detailMap == "builtin:regolith" && o->meshRenderer->material.detailTile == 2.5f
                && o->meshRenderer->material.detailStrength == 0.75f, "yüzey ayrıntısı korunur");
        }
        std::printf("[5] Regolit dokusu: ortalama eğim ve albedo sapması sıfır, kenarlar sürekli\n");
        {
            Assets::Image image;
            Check(Assets::GenerateProceduralTexture("regolith", image) && image.width == 1024, "üretildi", double(image.width), 1024);
            double mean[3] = { 0, 0, 0 }, rms = 0.0, inside = 0.0, seam = 0.0;
            const size_t n = size_t(image.width) * image.height;
            for (size_t i = 0; i < n; ++i)
            {
                double v[3];
                for (int c = 0; c < 3; ++c) { v[c] = (image.rgba[i * 4 + size_t(c)] - 128.0) / 127.0; mean[c] += v[c] / double(n); }
                rms += (v[0] * v[0] + v[1] * v[1]) / double(n);
            }
            for (size_t y = 0; y < image.height; ++y)
            {
                auto at = [&](size_t x) { return double(image.rgba[(y * image.width + x) * 4]); };
                seam += std::fabs(at(0) - at(image.width - 1)); inside += std::fabs(at(500) - at(501));
            }
            Check(std::fabs(mean[0]) < 0.005 && std::fabs(mean[1]) < 0.005, "ortalama eğim (uzakta düz yüzey)", std::max(std::fabs(mean[0]), std::fabs(mean[1])), 0.005);
            Check(std::fabs(mean[2]) < 0.01, "ortalama albedo sapması", std::fabs(mean[2]), 0.01);
            Check(std::sqrt(rms) > 0.08 && std::sqrt(rms) < 0.35, "eğimin karekök ortalaması", std::sqrt(rms), 0.35);
            Check(seam < 2.0 * inside, "döşeme kenarında sıçrama yok", seam, 2.0 * inside);
        }
        std::printf("[6] Ayrıntı ölçeklerinin adreslenmesi: öbek sınırında süreklilik, bütün yarıçapta duyarlık\n");
        {
            constexpr double tile = 3.0, period = Pbr::DetailPeriod(tile), wrap = Pbr::DetailBlocks * period;
            double worst = 0.0;
            bool range = true;
            for (double at : { -1737400.0, -period, -0.001, 0.0, 0.001, period * 0.999999, 812345.678, 1737400.0 })
            {
                float origin = 0.0f, block = 0.0f;
                Pbr::SplitDetailOrigin(at, tile, origin, block);
                range = range && origin >= 0.0f && origin <= float(period) && block >= 0.0f && block < Pbr::DetailBlocks && block == std::floor(block);
                double d = double(origin) + period * double(block) - at;   // yalnız tam yineleme kadar fark olabilir
                d -= wrap * std::round(d / wrap);
                worst = std::max(worst, std::fabs(d));
            }
            Check(range, "başlangıç [0, 169 döşeme], blok tam sayı ve [0, 2197)");
            Check(worst < 1e-4, "konum geri kurulur (m)", worst, 1e-4);
        }
        std::printf(failures ? "Sonuç: %d BAŞARISIZ\n" : "Sonuç: hepsi geçti\n", failures);
        return failures;
    }
}

NEBULA_TEST(rockfield, "Ay zemini: kaya alanı dağılımı ve yerleşimi, regolit ayrıntı dokusu", Run, false);
