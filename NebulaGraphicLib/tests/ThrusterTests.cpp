// NebulaTests (thrusters): itici alevleri (Engine/Vehicle/Thrusters). Seçici komutla aynı yönde kuvvet/tork veren
// iticileri yakar; alev döndürülmüş araçta ağıza oturur ve egzoz yönüne bakar; serileştirme korunur.
#include "TestRegistry.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Engine/Vehicle/Thrusters.h"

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
        std::printf("[1] Seçici: öteleme ve dönme\n");
        {
            const double none[3] = { 0, 0, 0 };
            // +X ötelemesi: egzozu −X'e bakan itici yanar, +X'e bakan yanmaz.
            const double tx[3] = { 1, 0, 0 };
            Check(Thrusters::Level(Jet(1, 0, 0, -1, 0, 0), tx, none) == 1.0f && Thrusters::Level(Jet(-1, 0, 0, 1, 0, 0), tx, none) == 0.0f,
                "+X ötelemesinde yalnız −X egzozlu itici");
            // +Y etrafında dönme (sapma): (1, 0, 0)'daki itici −Z itkiyle τ = m × f = (1,0,0) × (0,0,−1) = (0, 1, 0).
            const double ry[3] = { 0, 1, 0 };
            Check(Thrusters::Level(Jet(1, 0, 0, 0, 0, 1), none, ry) == 1.0f && Thrusters::Level(Jet(1, 0, 0, 0, 0, -1), none, ry) == 0.0f,
                "+Y dönmesinde tork yönü doğru itici");
            // Merkezden geçen itki tork vermez: yalnız ötelemeyle yanar.
            Check(Thrusters::Level(Jet(0, 1, 0, 0, 1, 0), none, ry) == 0.0f, "torksuz itici dönmede yanmaz");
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
