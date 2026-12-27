// NebulaTests (framerate): komut, fizik ve FPS ilişkisi. Aynı kalkış 120, 60, 40, 24 ve 15 kare/s'de, aynı fizik adımı sayısıyla
// koşulur: fizik sabit adımla ilerler, güdüm fizik saatinin ızgarasında çalışır (SceneRuntime::GuidanceStep); kat ayırma ve yön
// komutları kareye bağlı olmadığından araç aynı yere, aynı kalan yakıt ve kat sayısıyla varmalıdır.
#include "TestRegistry.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Runtime/Scene/SceneRuntime.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace
{
    using namespace Nebula;

    struct Result
    {
        bool ok = false;
        double x[3] = {}, fuel = 0.0;
        int attached = -1;
    };

    Result Fly(int stepsPerFrame)
    {
        constexpr long long Steps = 19200;   // 160 s (1/120 s adımla): yan iticilerin ayrılması ve yerçekimi dönüşü içinde
        Result out;
        Scene s;
        std::string error;
        if (!SceneSerializer::Load(s, "Scenes/ArtemisII/Kalkis.nscene", &error)) { std::printf("  %s\n", error.c_str()); return out; }
        const Entity* orion = nullptr;
        for (const Entity& e : s.Entities()) if (e.name == "Orion") orion = &e;
        if (!orion || !orion->vehicle) return out;
        const EntityId id = orion->id;
        NebulaApp::SceneRuntime rt;
        rt.Reset();
        rt.pilot.vehicle = id;
        // Küçük pay, float yuvarlamasında adım atlanmasını önler; toplam adım sayısı aşağıda denetlenir.
        const float dt = static_cast<float>(s.environment.fixedTimeStep * stepsPerFrame * (1.0 + 1e-6));
        for (long long i = 0; i < Steps / stepsPerFrame; ++i) rt.Update(s, NebulaApp::FrameInput{}, dt, nullptr);
        const Entity* v = s.Find(id);
        if (!v || !v->vehicle) return out;
        const double time = rt.physics.GetDiagnostics().time;
        out.ok = std::fabs(time - static_cast<double>(Steps) * s.environment.fixedTimeStep) < 1e-6;
        out.x[0] = v->transform.position.x; out.x[1] = v->transform.position.y; out.x[2] = v->transform.position.z;
        out.fuel = VehicleDynamics::TotalFuel(v->vehicle->spec, v->vehicle->state);
        out.attached = v->vehicle->state.firstAttached;
        return out;
    }

    int Run(int, char**)
    {
        int failures = 0;
        const Result base = Fly(1);
        std::printf("  120 kare/s: ayrılan kat %d, yakıt %.3f kg\n", base.attached, base.fuel);
        if (!base.ok || base.attached < 1) { std::printf("  BAŞARISIZ: başvuru uçuşu\n"); return 1; }
        for (int n : { 2, 3, 5, 8 })
        {
            const Result r = Fly(n);
            const double d = std::hypot(r.x[0] - base.x[0], r.x[1] - base.x[1], r.x[2] - base.x[2]), fuel = std::fabs(r.fuel - base.fuel);
            const bool ok = r.ok && r.attached == base.attached && d < 0.01 && fuel < 1e-3;
            std::printf("  %s: %d kare/s: konum farkı %.3g m (sınır 0.01), yakıt farkı %.3g kg, ayrılan kat %d\n", ok ? "tamam" : "BAŞARISIZ", 120 / n, d, fuel, r.attached);
            if (!ok) ++failures;
        }
        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(framerate, "Komut, fizik ve FPS: aynı kalkış beş kare hızında aynı duruma varır", Run, false)
