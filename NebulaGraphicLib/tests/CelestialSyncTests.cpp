// NebulaTests (celestialsync): raydaki gök cisimleri (ISS) ile fiziksel araç aynı anda mı?
// Fizik sabit adımlıdır, kare başına değişen sayıda adım atar. Sahne değişken kare süreleriyle (0–3 adım) koşturulur;
// her kare sonunda ISS'nin konumu fizik saatindeki Kepler konumuyla, ISS–Muhafız uzaklığının kareden kareye değişimi
// de yörüngedeki yavaş kaymayla karşılaştırılır. Raydaki cisim karenin başlangıç anında kalsaydı aralık her karede
// v·Δt (≈ 130 m) kadar oynardı ("ileri geri zıplama").
#include "TestRegistry.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Scene/Scene.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Runtime/Scene/SceneRuntime.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace
{
    using namespace Nebula;

    const Entity* Named(const Scene& s, const char* name)
    {
        for (const Entity& e : s.Entities())
            if (e.name == name) return &e;
        return nullptr;
    }

    double Distance(const Geometry::DVec3& a, const Geometry::DVec3& b)
    {
        const double dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    int Run(int, char**)
    {
        Scene scene;
        std::string err;
        if (!SceneSerializer::Load(scene, "Scenes/IssSavunma/IssSavunma.nscene", &err)) { std::printf("sahne: %s\n", err.c_str()); return 1; }
        NebulaApp::SceneRuntime runtime;
        runtime.Reset();
        // Değişken kare süreleri: 1/60 s fizik adımına göre 0, 1, 2 ve 3 adımlık kareler.
        const float frames[] = { 1.0f / 60.0f, 1.0f / 25.0f, 1.0f / 200.0f, 1.0f / 30.0f, 1.0f / 90.0f, 1.0f / 20.0f };
        double previous = -1.0, worstJump = 0.0, worstSync = 0.0;
        for (int i = 0; i < 600; ++i)
        {
            NebulaApp::FrameInput input;
            runtime.Update(scene, input, frames[i % 6], nullptr);
            const Entity* iss = Named(scene, "ISS");
            const Entity* orion = Named(scene, "Muhafız");
            if (!iss || !orion) { std::printf("ISS ya da Muhafız yok\n"); return 1; }
            // ISS fizik saatindeki konumunda mı: aynı an için gök çerçevesini yeniden kurup karşılaştır.
            const Geometry::DVec3 drawn = iss->transform.position;
            Scene copy = scene;
            CelestialFrame::Update(copy, CelestialFrame::JulianDate(copy.environment, runtime.physics.GetDiagnostics().time));
            worstSync = std::max(worstSync, Distance(drawn, Named(copy, "ISS")->transform.position));
            const double d = Distance(iss->transform.position, orion->transform.position);
            if (previous >= 0.0) worstJump = std::max(worstJump, std::fabs(d - previous));
            previous = d;
        }
        // Muhafız ISS'nin 400 m gerisinde aynı yörüngede: aralık 10 s'de metrelerce değişir, kare başına santimetreler.
        const bool syncOk = worstSync < 1e-3, jumpOk = worstJump < 1.0;
        std::printf("  %s: ISS fizik saatindeki konumunda (en büyük fark %.3g m, sınır 1e-3)\n", syncOk ? "tamam" : "BAŞARISIZ", worstSync);
        std::printf("  %s: ISS–Muhafız aralığı kareden kareye (en büyük sıçrama %.3g m, sınır 1)\n", jumpOk ? "tamam" : "BAŞARISIZ", worstJump);
        return syncOk && jumpOk ? 0 : 1;
    }
}

NEBULA_TEST(celestialsync, "Raydaki gök cisimleri fizik saatiyle eş (ISS titremesi)", Run, false)
