// NebulaTests (cockpit): araç içi görünüm (CockpitComponent, SceneRuntime::FollowCamera, OrbitCamera birinci şahıs kipi).
// Doğrulama: gövde → dünya dönmesi M = Rz(γ)·Ry(β)·Rx(α) (Scene.h RotationMatrix) ile gözün dünya konumu ve bakış yönü
// elle kurulan dönmelerle karşılaştırılır; serileştirme gidiş-dönüşü ve takip kamerasına geri dönüş denetlenir.
#include "TestRegistry.h"
#include "Engine/Scene/Scene.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Runtime/Scene/SceneRuntime.h"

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

    // Tek eksen dönmeleri (sağ el, satır düzeni) ve çarpım.
    void Rx(double a, double m[9]) { const double c = std::cos(a), s = std::sin(a); const double r[9] = { 1, 0, 0, 0, c, -s, 0, s, c }; for (int i = 0; i < 9; ++i) m[i] = r[i]; }
    void Ry(double a, double m[9]) { const double c = std::cos(a), s = std::sin(a); const double r[9] = { c, 0, s, 0, 1, 0, -s, 0, c }; for (int i = 0; i < 9; ++i) m[i] = r[i]; }
    void Rz(double a, double m[9]) { const double c = std::cos(a), s = std::sin(a); const double r[9] = { c, -s, 0, s, c, 0, 0, 0, 1 }; for (int i = 0; i < 9; ++i) m[i] = r[i]; }
    void Mul(const double a[9], const double b[9], double o[9])
    {
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) { o[i * 3 + j] = 0; for (int k = 0; k < 3; ++k) o[i * 3 + j] += a[i * 3 + k] * b[k * 3 + j]; }
    }

    int Run(int, char**)
    {
        failures = 0;
        constexpr double D = 3.14159265358979323846 / 180.0;
        std::printf("[1] RotationMatrix = Rz·Ry·Rx\n");
        {
            TransformComponent t;
            t.rotationDeg = Geometry::Vec3{ 20.0f, -35.0f, 110.0f };
            double m[9], x[9], y[9], z[9], zy[9], ref[9];
            RotationMatrix(t, m);
            Rx(20.0 * D, x); Ry(-35.0 * D, y); Rz(110.0 * D, z);
            Mul(z, y, zy); Mul(zy, x, ref);
            double worst = 0;
            for (int i = 0; i < 9; ++i) worst = std::max(worst, std::fabs(m[i] - ref[i]));
            Check(worst < 1e-6, "elle kurulan çarpımla aynı (float açı)", worst, 1e-6);
        }
        std::printf("[2] Kokpit kamerası döndürülmüş araçta\n");
        Scene s;
        Entity& v = s.CreateEntity("Araç");
        v.transform.position = Geometry::DVec3{ 1000.0, 2000.0, -500.0 };
        v.transform.rotationDeg = Geometry::Vec3{ 0.0f, 90.0f, 0.0f };   // +Y etrafında 90°: gövde −Z → dünya −X
        v.cockpit = CockpitComponent{};
        v.cockpit->eye[0] = 0.0f; v.cockpit->eye[1] = 0.7f; v.cockpit->eye[2] = -0.7f;
        const EntityId id = v.id;
        GameplaySystem gameplay;
        gameplay.SetCameraTarget(id);
        gameplay.SetCockpitView(true);
        NebulaApp::OrbitCamera cam;
        cam.yawDeg = 33.0f; cam.pitchDeg = 12.0f; cam.fovDeg = 50.0f; cam.distance = 30.0f;
        NebulaApp::SceneRuntime::FollowCamera(s, cam, 1.0f / 60.0f, &gameplay);
        {
            const Geometry::DVec3 eye = cam.EyeWorld();
            // Gövde göz (0, 0,7, −0,7) → dünya: Ry(90°)·(0, 0,7, −0,7) = (−0,7, 0,7, 0).
            const double e = std::fabs(eye.x - 999.3) + std::fabs(eye.y - 2000.7) + std::fabs(eye.z + 500.0);
            Check(cam.firstPerson && e < 1e-3, "göz dünya konumu (m)", e, 1e-3);
            const Geometry::Vec3 f = cam.Forward();
            Check(std::fabs(f.x + 1.0f) < 1e-5f && std::fabs(f.y) < 1e-5f && std::fabs(f.z) < 1e-5f, "bakış gövde −Z → dünya −X", std::fabs(f.x + 1.0f), 1e-5);
            Check(cam.fovDeg == 70.0f && cam.yawDeg == 0.0f && cam.pitchDeg == 0.0f, "görüş açısı kokpitten, baş açıları sıfırlandı", cam.fovDeg, 70);
        }
        std::printf("[3] Baş çevirme: 90° sapma gövde yukarı ekseni etrafında\n");
        {
            cam.yawDeg = 90.0f;
            NebulaApp::SceneRuntime::FollowCamera(s, cam, 1.0f / 60.0f, &gameplay);
            // Gövdede: f = −Z, u = +Y; u × f = (0,1,0) × (0,0,−1) = (−1, 0, 0); 90° sonra f₁ = −X (gövde) → dünya Ry(90°)(−1,0,0) = (0,0,1).
            const Geometry::Vec3 f = cam.Forward();
            Check(std::fabs(f.z - 1.0f) < 1e-5f, "bakış dünya +Z", std::fabs(f.z - 1.0f), 1e-5);
        }
        std::printf("[4] Takip kamerasına dönüş eski açıları geri getirir\n");
        {
            gameplay.SetCockpitView(false);
            NebulaApp::SceneRuntime::FollowCamera(s, cam, 1.0f / 60.0f, &gameplay);
            Check(!cam.firstPerson && cam.yawDeg == 33.0f && cam.pitchDeg == 12.0f && cam.fovDeg == 50.0f && cam.distance == 30.0f, "yaw 33°, pitch 12°, fov 50°, uzaklık 30 m");
        }
        std::printf("[5] Serileştirme gidiş-dönüşü\n");
        {
            const std::string path = (std::filesystem::temp_directory_path() / "NebulaTests_cockpit.nscene").u8string();
            std::string err;
            Check(SceneSerializer::Save(s, path, &err), "kaydedildi");
            Scene back;
            Check(SceneSerializer::Load(back, path, &err), "yüklendi");
            const Entity* b = back.Entities().empty() ? nullptr : &back.Entities()[0];
            Check(b && b->cockpit && b->cockpit->eye[1] == 0.7f && b->cockpit->eye[2] == -0.7f && b->cockpit->fovDeg == 70.0f, "kokpit alanları korunur");
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(cockpit, "Araç içi görünüm: kokpit kamerası, baş çevirme, serileştirme", Run, false)
