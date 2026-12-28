// NebulaTests (incident): gelen ışık ölçümü ve lamba kısma (Runtime/Rendering/IncidentMeter).
//  [1] Güneş'in görünen payı: açıkta 1, tam gölgede 0, yarı gölgede arada ve gölgeye girerken sürekli azalan.
//  [2] Lamba kısma: gündüz 1; gölgede 75 cd/m² düzeyi (birim ışıma için).
//  [3] Gelen aydınlık: gündüz Güneş'inki; gölgede yalnız yakındaki lambanınki (E = I / d²).
#include "TestRegistry.h"

#include "Engine/Scene/Scene.h"
#include "Runtime/Rendering/IncidentMeter.h"

#include <cmath>
#include <cstdio>

namespace
{
    int g_fail = 0;
    void Check(bool ok, const char* what, double got, double expected)
    {
        std::printf("  %s: %s  (%.6g, beklenen %.6g)\n", ok ? "tamam" : "HATA", what, got, expected);
        if (!ok) ++g_fail;
    }

    int Run(int, char**)
    {
        using namespace NebulaApp;
        using Nebula::Math::DVec3;
        g_fail = 0;
        constexpr double R = 6371000.0, H = 400000.0;
        Nebula::Scene s;
        s.environment.celestialFrame = true;
        s.environment.sunAzimuthDeg = 90.0f;     // Güneş +X yönünde, ufukta
        s.environment.sunElevationDeg = 0.0f;
        s.environment.sunIlluminanceLux = 133800.0f;
        {
            Nebula::Entity& earth = s.CreateEntity("Dünya");
            earth.marker = Nebula::MarkerComponent{};
            earth.marker->bodyRadius = R;
        }
        const DVec3 day{ R + H, 0.0, 0.0 }, night{ -(R + H), 0.0, 0.0 };
        std::printf("[1] Güneş'in görünen payı\n");
        Check(SunVisibleFraction(s, day) == 1.0, "gündüz", SunVisibleFraction(s, day), 1.0);
        Check(SunVisibleFraction(s, night) == 0.0, "tam gölge", SunVisibleFraction(s, night), 0.0);
        double previous = 1.0, half = -1.0;
        bool monotonic = true;
        for (int i = 0; i <= 4000; ++i)
        {
            const double a = (90.0 + 30.0 * i / 4000.0) * 3.14159265358979323846 / 180.0;
            const double f = SunVisibleFraction(s, DVec3{ (R + H) * std::cos(a), (R + H) * std::sin(a), 0.0 });
            monotonic = monotonic && f <= previous + 1e-12;
            if (f > 0.0 && f < 1.0) half = f;
            previous = f;
        }
        Check(monotonic, "gölgeye girerken azalır", monotonic ? 1.0 : 0.0, 1.0);
        Check(half > 0.0 && half < 1.0, "yarı gölge var", half, 0.5);

        std::printf("[2] Lamba kısma\n");
        const double unit = s.environment.LuminanceScale();
        Check(LampDimming(s, day) == 1.0, "gündüz tam güç", LampDimming(s, day), 1.0);
        const double nits = LampDimming(s, night) * unit;
        Check(std::fabs(nits - NightLampLuminance) < 1e-3, "gece ışıklılığı (cd/m²)", nits, NightLampLuminance);

        std::printf("[3] Gelen aydınlık\n");
        Check(std::fabs(IncidentIlluminance(s, day) - 133800.0) < 0.1, "gündüz (lx)", IncidentIlluminance(s, day), 133800.0);
        Check(IncidentIlluminance(s, night) == 0.0, "gölgede lambasız (lx)", IncidentIlluminance(s, night), 0.0);
        Nebula::Entity& lamp = s.CreateEntity("lamba");
        lamp.transform.position = { night.x - 2.0, 0.0, 0.0 };
        lamp.light = Nebula::LightComponent{};
        lamp.light->color[0] = lamp.light->color[1] = lamp.light->color[2] = 1.0f;
        lamp.light->intensity = float(40.0 / unit);   // 40 cd
        lamp.light->range = 1000.0f;
        const double lux = IncidentIlluminance(s, night);
        Check(std::fabs(lux - 10.0) < 0.01, "40 cd, 2 m: 10 lx", lux, 10.0);
        s.environment.celestialFrame = false;
        Check(IncidentIlluminance(s, night) == -1.0, "gök çerçevesiz sahnede ölçüm yok", IncidentIlluminance(s, night), -1.0);
        std::printf("%s\n", g_fail ? "BAŞARISIZ" : "TAMAM");
        return g_fail ? 1 : 0;
    }
}

NEBULA_TEST(incident, "Gelen ışık ölçümü: yarı gölge, gece lamba kısma, yakındaki lambalar", Run, false)
