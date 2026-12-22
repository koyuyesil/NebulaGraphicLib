// NebulaTests (thrusters): itici alevleri (Engine/Vehicle/Thrusters). Seçici komutla aynı yönde kuvvet/tork veren
// iticileri yakar; alev döndürülmüş araçta ağıza oturur ve egzoz yönüne bakar; serileştirme korunur.
#include "TestRegistry.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Engine/Vehicle/Thrusters.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>

namespace
{
    using namespace Nebula;
    int failures = 0;
    void Check(bool ok, const char* what, double measured = 0, double limit = 0)
    {
        std::printf("  %s: %s  (ölçülen %.3g, sınır %.3g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }

    ThrusterComponent Jet(float mx, float my, float mz, float dx, float dy, float dz)
    {
        ThrusterComponent t;
        t.vehicle = "Araç";
        t.mount[0] = mx; t.mount[1] = my; t.mount[2] = mz;
        t.direction[0] = dx; t.direction[1] = dy; t.direction[2] = dz;
        t.length = 1.0f; t.minLength = 0.0f; t.radius = 0.1f;
        return t;
    }

    int Run(int, char**)
    {
        failures = 0;
        std::printf("[1] Dağıtım: Ay modülünün 16 RCS iticisi, 12 komut (±öteleme, ±dönme)\n");
        {
            // MissionScenes.cpp ile aynı yerleşim: dörtlü merkezi (0,9 cos a, 0,72, 0,9 sin a), a = 45° + k·90°; nozullar
            // yukarı, aşağı ve iki teğet yönde, ağız merkezden 0,20 m.
            std::vector<ThrusterComponent> jets;
            for (int k = 0; k < 4; ++k)
            {
                const double a = (45.0 + 90.0 * k) * 3.14159265358979323846 / 180.0;
                const float cx = float(0.9 * std::cos(a)), cz = float(0.9 * std::sin(a)), tx = float(-std::sin(a)), tz = float(std::cos(a));
                const float dirs[4][3] = { { 0, 1, 0 }, { 0, -1, 0 }, { tx, 0, tz }, { -tx, 0, -tz } };
                for (const auto& d : dirs) jets.push_back(Jet(cx + 0.2f * d[0], 0.72f + 0.2f * d[1], cz + 0.2f * d[2], d[0], d[1], d[2]));
            }
            std::vector<const ThrusterComponent*> ptr;
            for (const ThrusterComponent& j : jets) ptr.push_back(&j);
            const char* names[6] = { "öteleme X", "öteleme Y", "öteleme Z", "dönme X (yunuslama)", "dönme Y (sapma)", "dönme Z (yatış)" };
            double worstCross = 0.0;
            bool allAligned = true, saturated = true;
            for (int axis = 0; axis < 6; ++axis)
                for (double sign : { 1.0, -1.0 })
                {
                    double t[3] = { 0, 0, 0 }, r[3] = { 0, 0, 0 };
                    (axis < 3 ? t : r)[axis % 3] = sign;
                    std::vector<float> levels;
                    Thrusters::Allocate(ptr, t, r, levels);
                    // Gerçek kuvvet ve tork (N, N·m; birim itki).
                    double F[3] = { 0, 0, 0 }, T[3] = { 0, 0, 0 };
                    float top = 0.0f;
                    for (size_t i = 0; i < jets.size(); ++i)
                    {
                        const double f[3] = { -jets[i].direction[0], -jets[i].direction[1], -jets[i].direction[2] };
                        const double mx = jets[i].mount[0], my = jets[i].mount[1], mz = jets[i].mount[2];
                        for (int k = 0; k < 3; ++k) F[k] += levels[i] * f[k];
                        T[0] += levels[i] * (my * f[2] - mz * f[1]);
                        T[1] += levels[i] * (mz * f[0] - mx * f[2]);
                        T[2] += levels[i] * (mx * f[1] - my * f[0]);
                        top = std::max(top, levels[i]);
                    }
                    const double* want = axis < 3 ? F : T;
                    const double along = sign * want[axis % 3];
                    double cross = 0.0;   // istenmeyen eksenlerdeki kuvvet ve tork (istenene oranla)
                    for (int k = 0; k < 3; ++k)
                    {
                        if (!(axis < 3 && k == axis)) cross = std::max(cross, std::fabs(F[k]));
                        if (!(axis >= 3 && k == axis - 3)) cross = std::max(cross, std::fabs(T[k]));
                    }
                    cross /= std::max(along, 1e-12);
                    int lit = 0;
                    for (float l : levels) lit += l > 0.0f;
                    std::printf("    %s %s: %d itici, istenen eksende %.3f, çapraz oran %.2e\n", sign > 0 ? "+" : "−", names[axis], lit, along, cross);
                    worstCross = std::max(worstCross, cross);
                    allAligned = allAligned && along > 0.0;
                    saturated = saturated && std::fabs(top - 1.0f) < 1e-6f;
                }
            Check(allAligned, "her komutta istenen yönde kuvvet/tork");
            Check(worstCross < 1e-3, "istenmeyen eksenlerde kuvvet/tork yok (oran)", worstCross, 1e-3);
            Check(saturated, "tam komutta en büyük düzey 1");
        }
        std::printf("[2] Yerleşim: 90° döndürülmüş araçta alev ağza oturur, egzoz yönüne bakar\n");
        {
            Scene s;
            Entity& v = s.CreateEntity("Araç");
            v.transform.position = Geometry::DVec3{ 100.0, 0.0, 0.0 };
            v.transform.rotationDeg = Geometry::Vec3{ 0.0f, 0.0f, 90.0f };   // +Z etrafında: gövde +X → dünya +Y, gövde −Y → dünya +X
            Entity& p = s.CreateEntity("Alev");
            p.meshRenderer = MeshRendererComponent{};
            p.thruster = Jet(0.0f, -1.0f, 0.0f, 0.0f, -1.0f, 0.0f);
            p.thruster->level = 1.0f;
            Thrusters::Update(s, 0.0);
            const Entity& q = *s.Find(p.id);
            // Ağız gövdede (0, −1, 0) → dünya (1, 0, 0); egzoz dünya +X; alev boyu L = titreşimli; merkez ağızdan L/2 ötede.
            const double L = 2.0 * q.transform.scale.y;
            const double ex = 100.0 + 1.0 + 0.5 * L;
            const double e = std::fabs(q.transform.position.x - ex) + std::fabs(q.transform.position.y) + std::fabs(q.transform.position.z);
            Check(q.meshRenderer->visible && e < 1e-5, "alev merkezi (m)", e, 1e-5);
            double M[9];
            RotationMatrix(q.transform, M);
            // Koninin +Y ekseni (M'nin 2. sütunu) dünya +X olmalı.
            const double axis = std::fabs(M[1] - 1.0) + std::fabs(M[4]) + std::fabs(M[7]);
            Check(axis < 1e-5, "koni ekseni egzoz yönünde", axis, 1e-5);
            Check(L > 0.9 && L <= 1.0, "boy titreşim payında (0,92–1)", L, 1.0);
            s.Find(p.id)->thruster->level = 0.0f;
            Thrusters::Update(s, 0.0);
            Check(!s.Find(p.id)->meshRenderer->visible, "düzey 0'da gizli");
        }
        std::printf("[3] Serileştirme\n");
        {
            Scene s;
            Entity& p = s.CreateEntity("Alev");
            p.thruster = Jet(0.1f, 0.2f, 0.3f, 0.0f, 0.0f, 1.0f);
            p.thruster->vehicle = "Ay modülü";
            p.thruster->group = 1;
            const std::string path = (std::filesystem::temp_directory_path() / "NebulaTests_thruster.nscene").u8string();
            std::string err;
            Scene back;
            const bool ok = SceneSerializer::Save(s, path, &err) && SceneSerializer::Load(back, path, &err);
            const Entity* b = back.Entities().empty() ? nullptr : &back.Entities()[0];
            Check(ok && b && b->thruster && b->thruster->vehicle == "Ay modülü" && b->thruster->group == 1 && b->thruster->mount[2] == 0.3f &&
                b->thruster->direction[2] == 1.0f, "alanlar korunur");
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(thrusters, "İtici alevleri: RCS seçimi, araca bağlı yerleşim, serileştirme", Run, false)
