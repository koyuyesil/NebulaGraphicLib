// NebulaTests (coast): yanmalar arası süzülüş yönelimi (PilotAssist AttitudeMode::Coast). Artemis I yörünge denetimi raporu
// (Richardson vd., AAS 2024): Orion süzülüşte "kuyruk Güneş'e" eylemsiz tutuşta kalır; yönelim manevraları 0,5°/s, tutuş ölü
// bandı yaklaşık yuvarlanma 6°, yunuslama 2°, sapma 4°. Ay'a Geçiş bölümü (Orion serbest, ICPS yok) yüklenir:
//  [1] Pilot bağlanınca kip Coast, gösterge "süzülüş: kuyruk Güneş'e".
//  [2] Başlangıçtaki (hız yönündeki) yönelimden dönüş en çok 0,5°/s ile; 900 s içinde kuyruk–Güneş açısı ölü bant içinde.
//  [3] Tutuşta iticiler yalnız bant aşılınca ateşlenir: ateşleme oranı düşük.
#include "TestRegistry.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Engine/Vehicle/PilotAssist.h"
#include "Engine/Vehicle/VehicleDynamics.h"
#include "Runtime/Scene/SceneRuntime.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
    using namespace Nebula;
    int failures = 0;
    constexpr double Pi = 3.14159265358979323846;
    void Check(bool ok, const char* what, double measured, double limit)
    {
        std::printf("  %s: %s  (ölçülen %.6g, beklenen/sınır %.6g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }

    // Kuyruk (gövde −Y) ile Güneş yönü arasındaki açı (°).
    double TailSunAngle(const Scene& scene, const VehicleState& st)
    {
        double R[9];
        VehicleDynamics::BodyToWorld(st, R);
        const double tail[3] = { -R[1], -R[4], -R[7] };
        const double az = scene.environment.sunAzimuthDeg * Pi / 180.0, el = scene.environment.sunElevationDeg * Pi / 180.0;
        const double s[3] = { std::cos(el) * std::sin(az), std::sin(el), std::cos(el) * std::cos(az) };
        const double c = std::clamp(tail[0] * s[0] + tail[1] * s[1] + tail[2] * s[2], -1.0, 1.0);
        return std::acos(c) * 180.0 / Pi;
    }

    int Run(int, char**)
    {
        failures = 0;
        Scene scene;
        if (!SceneSerializer::Load(scene, "Scenes/ArtemisII/AyaGecis.nscene", nullptr)) { std::printf("  AyaGecis.nscene yok\n"); return 1; }
        NebulaApp::SceneRuntime rt;
        rt.Reset();
        NebulaApp::FrameInput input;
        const float dt = 0.05f;
        rt.Update(scene, input, dt, nullptr);
        const Entity* o = scene.Find(rt.pilot.vehicle);
        if (!o || o->name != "Orion" || !o->vehicle) { std::printf("  pilot Orion'a bağlanmadı\n"); return 1; }
        std::printf("[1] Kip\n");
        Check(rt.pilot.mode == AttitudeMode::Coast, "pilot bağlanınca süzülüş kipi (Coast)", double(rt.pilot.mode), double(AttitudeMode::Coast));
        Check(rt.pilot.DisplayMode(scene) == AttitudeMode::Coast, "gösterge kipi (kat bağlı değil: kuyruk Güneş'e etkin)",
            double(rt.pilot.DisplayMode(scene)), double(AttitudeMode::Coast));
        std::printf("    gösterge: %s — %s\n", AttitudeModeName(rt.pilot.DisplayMode(scene)), AttitudeModeDescription(rt.pilot.DisplayMode(scene)));

        std::printf("[2] Kuyruk Güneş'e dönüş\n");
        const double start = TailSunAngle(scene, o->vehicle->state);
        double peakRate = 0.0, alignedAt = -1.0;
        int firing = 0, holdFrames = 0;
        const int frames = int(1500.0 / dt);
        for (int i = 0; i < frames; ++i)
        {
            rt.Update(scene, input, dt, nullptr);
            const VehicleState& st = scene.Find(rt.pilot.vehicle)->vehicle->state;
            const double w = std::sqrt(st.omega[0] * st.omega[0] + st.omega[1] * st.omega[1] + st.omega[2] * st.omega[2]);
            peakRate = std::max(peakRate, w);
            const double ang = TailSunAngle(scene, st);
            if (alignedAt < 0.0 && ang < 5.0) alignedAt = i * dt;
            if (i * dt >= 900.0)
            {
                ++holdFrames;
                bool any = false;
                for (float l : st.rcsLevels) any = any || l > 0.0f;
                if (any) ++firing;
            }
            if (i % int(150.0 / dt) == 0)
                std::printf("    t+%4.0f s: kuyruk–Güneş %6.2f°, |ω| %.3f°/s\n", i * dt, ang, w * 180.0 / Pi);
        }
        const VehicleState& st = scene.Find(rt.pilot.vehicle)->vehicle->state;
        const double end = TailSunAngle(scene, st);
        std::printf("    başlangıç açısı %.1f°, 5°'ye iniş t+%.0f s\n", start, alignedAt);
        Check(peakRate <= 0.5 * Pi / 180.0 * 1.15, "en büyük dönme hızı (rad/s; komut 0,5°/s)", peakRate, 0.5 * Pi / 180.0 * 1.15);
        Check(alignedAt >= 0.0 && alignedAt < 900.0, "kuyruk Güneş'e 900 s içinde (s)", alignedAt, 900.0);
        // Yunuslama ±2°, sapma ±4° ölü bandı: eğiklik √(2² + 4²) ≈ 4,5°'yi aşmaz (bant aşımı payıyla 6°).
        Check(end < 6.0, "1500 s'de kuyruk–Güneş açısı (°)", end, 6.0);

        std::printf("[3] Tutuşta itici ateşleme oranı\n");
        const double duty = holdFrames ? double(firing) / holdFrames : 1.0;
        Check(duty < 0.2, "900–1500 s arası RCS ateşleyen kare oranı", duty, 0.2);

        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(coast, "Süzülüş yönelimi: Orion kuyruk Güneş'e, 0,5°/s manevra, ölü bantlı tutuş (Artemis I raporu)", Run, true)
