// NebulaTests (flyby): "Ay yakın geçişi" bölümü (Scenes/ArtemisII/AyYakinGecisi.nscene), oyunun gerçek yolunda (SceneRuntime).
//   - Başlangıçtaki itkisiz yol Dünya'nın yanından geçer ama atmosfere girmez: düzeltme gerekir.
//   - Uçuş bilgisayarının yol düzeltmesi (ApsisManeuver, SolveFlybyReturn) hem geçiş yüksekliğini hem dönüş yerberisini tutturur;
//     sonuç zaman hızlandırmasından ve kare hızından bağımsızdır.
//   - Bölümün başarı aralığı: geçişten bir gün sonra en çok 5 m/s'lik dönüş düzeltmesiyle giriş koridoruna getirilebilen yollar.
#include "TestRegistry.h"
#include "Engine/Control/KeyLayout.h"
#include "Engine/Orbital/FlybyTargeter.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Physics/Ephemeris.h"
#include "Engine/Physics/TrajectoryForecast.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Engine/Vehicle/EntryTargeting.h"
#include "Runtime/Scene/SceneRuntime.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace
{
    using namespace Nebula;
    namespace CF = CelestialFrame;
    using Body = Ephemeris::Body;
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }
    constexpr double EarthRadius = 6378137.0, Day = 86400.0;
    // Scripts/ArtemisII.cpp ile aynı aralık (m)
    constexpr double ReturnMin = -250e3, ReturnMax = 350e3, ReturnTarget = 46e3;

    EntityId Orion(const Scene& s)
    {
        for (const Entity& e : s.Entities()) if (e.name == "Orion") return e.id;
        return InvalidEntity;
    }

    struct Flight { bool ok = false; double closest = 0.0, peri = 0.0, fuel = 0.0, burnStart = -1.0, burnEnd = -1.0; bool returns = false; };

    Flight Fly(int level, double fps)
    {
        Flight out;
        Scene s;
        std::string error;
        if (!SceneSerializer::Load(s, "Scenes/ArtemisII/AyYakinGecisi.nscene", &error)) { std::printf("  %s\n", error.c_str()); return out; }
        const EntityId id = Orion(s);
        if (!s.Find(id) || !s.Find(id)->vehicle->maneuvers) return out;
        NebulaApp::SceneRuntime rt;
        rt.Reset();
        rt.pilot.vehicle = id;
        const double fuel0 = s.Find(id)->vehicle->spec.fuel;
        const int press = std::max(2, int(0.25 * fps));
        for (int frame = 0; frame < 400000; ++frame)
        {
            NebulaApp::FrameInput input;
            if (frame % press == 0 && rt.timeWarp.Level() < level) KeyLayout::Press(input.keys, GameAction::WarpFaster);
            rt.Update(s, input, float(1.0 / fps), nullptr);
            const double t = rt.physics.GetDiagnostics().time;
            const ManeuverPhase phase = rt.maneuver.Status().phase;
            if (phase == ManeuverPhase::Failed) { std::printf("  düzeltme başarısız (t=%.0f s)\n", t); return out; }
            if (phase == ManeuverPhase::Burn && out.burnStart < 0.0) out.burnStart = t;
            if (phase == ManeuverPhase::Done && out.burnEnd < 0.0) out.burnEnd = t;
            if (out.burnEnd < 0.0 && t > 3000.0) return out;
            if (out.burnEnd < 0.0 || t < out.burnEnd + 300.0) continue;   // itkisiz yolda öngörü değişmez
            const TrajectoryForecast f = ForecastTrajectory(s, *s.Find(id), t);
            out.closest = f.closestDistance - f.bodyRadius;
            out.peri = f.returnPeriapsis - EarthRadius;
            out.returns = f.returns;
            out.fuel = fuel0 - s.Find(id)->vehicle->state.fuel;
            out.ok = f.valid;
            return out;
        }
        return out;
    }

    int Run(int, char**)
    {
        setvbuf(stdout, nullptr, _IONBF, 0);
        fails = 0;
        Scene s;
        std::string error;
        if (!SceneSerializer::Load(s, "Scenes/ArtemisII/AyYakinGecisi.nscene", &error)) { std::printf("yük: %s\n", error.c_str()); return 1; }
        const Entity* o = s.Find(Orion(s));
        const TrajectoryForecast f0 = o ? ForecastTrajectory(s, *o, 0.0) : TrajectoryForecast{};
        std::printf("  başlangıç: geçiş %.0f km, dönüş yerberisi %.0f km\n", (f0.closestDistance - f0.bodyRadius) / 1e3, (f0.returnPeriapsis - EarthRadius) / 1e3);
        Check(f0.valid && f0.returns, "başlangıçtaki yol Dünya yakınına döner", f0.returns, 1);
        Check(f0.returnPeriapsis - EarthRadius > ReturnMax, "düzeltme yapılmazsa atmosfere giremez (km)", (f0.returnPeriapsis - EarthRadius) / 1e3, ReturnMax / 1e3);
        if (!o || !f0.valid) return 1;

        const Flight a = Fly(6, 60.0), b = Fly(8, 24.0), c = Fly(4, 144.0);
        const char* names[3] = { "1000×, 60 kare/s", "100 000×, 24 kare/s", "düşük hız, 144 kare/s" };
        int i = 0;
        for (const Flight* f : { &a, &b, &c })
        {
            std::printf("  %s: yanma %.1f–%.1f s, yakıt %.1f kg; geçiş %.1f km, dönüş yerberisi %.1f km\n", names[i++], f->burnStart, f->burnEnd, f->fuel, f->closest / 1e3, f->peri / 1e3);
            Check(f->ok && f->returns, "düzeltmeden sonra Dünya'ya döner", f->returns, 1);
            Check(std::fabs(f->closest - 6544e3) < 20e3, "geçiş hedefte (km)", f->closest / 1e3, 6544);
            Check(f->peri > ReturnMin && f->peri < ReturnMax, "dönüş yerberisi başarı aralığında (km)", f->peri / 1e3, ReturnMax / 1e3);
            Check(std::fabs(f->fuel - a.fuel) < 2.0, "yakıt hızlandırmadan ve FPS'ten bağımsız (kg)", std::fabs(f->fuel - a.fuel), 2);
        }

        // Aralığın dayanağı: geçişten bir gün sonra 5 m/s dönüş yerberisini ne kadar değiştirir (en etkili yönde)?
        {
            const double jd0 = s.environment.epochJd;
            double r[3], v[3];
            Orbital::CartesianState x;
            CF::LocalState(s, *o, jd0, r, v);
            CF::LocalToInertial(CF::FrameAt(s.environment, jd0), r, v, x.r, x.v);
            Orbital::NBodyPropagator p(Body::Earth, { Body::Moon, Body::Sun }, 1e-9, 0.1);
            p.SetOblateness(true);
            const double gm = Ephemeris::Info(Body::Earth).gm;
            const Orbital::FlybyReturn fix = Orbital::SolveFlybyReturn(p, jd0, x, Body::Moon, gm, 1737400.0 + 6544e3, EarthRadius + ReturnTarget);
            Check(fix.ok, "iki hedefli düzeltme çözüldü (m/s)", std::sqrt(fix.dv[0] * fix.dv[0] + fix.dv[1] * fix.dv[1] + fix.dv[2] * fix.dv[2]), 33);
            Orbital::CartesianState q = fix.approach.state;
            const double jd1 = fix.approach.jd + 1.0;
            p.Propagate(fix.approach.jd, q, jd1);
            const auto perigee = [&](const double dv[3]) {
                Orbital::CartesianState y = q, last = q;
                for (int k = 0; k < 3; ++k) y.v[k] += dv[k];
                p.Propagate(jd1, y, jd1 + 8.0, [&](double, const Orbital::CartesianState& z) { last = z; return z.r[0] * z.r[0] + z.r[1] * z.r[1] + z.r[2] * z.r[2] > 36e14; });
                const EntryPrediction e = EntryTargeting::Predict(last.r, last.v, gm, EarthRadius + 121920.0);
                if (dv[0] == 0.0 && dv[1] == 0.0 && dv[2] == 0.0) Check(std::fabs(e.fpaDeg + 6.0) < 0.4, "düzeltmeden sonra giriş açısı koridorda (°)", e.fpaDeg, -6.0);
                if (dv[0] == 0.0 && dv[1] == 0.0 && dv[2] == 0.0) std::printf("  dönüş yerberisi +46 km hedefi: giriş açısı %.2f°, hız %.0f m/s\n", e.fpaDeg, e.speed);
                return Orbital::PeriapsisRadius(last, gm);
            };
            const double zero[3] = { 0, 0, 0 }, p0 = perigee(zero);
            double g[3];
            for (int k = 0; k < 3; ++k) { double d[3] = { 0, 0, 0 }; d[k] = 0.2; g[k] = (perigee(d) - p0) / 0.2; }
            const double slope = std::sqrt(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
            std::printf("  geçişten 1 gün sonra dönüş yerberisi duyarlığı %.0f km / (m/s): 5 m/s → ±%.0f km\n", slope / 1e3, 5.0 * slope / 1e3);
            Check(5.0 * slope > std::max(ReturnMax - ReturnTarget, ReturnTarget - ReturnMin), "başarı aralığı 5 m/s'lik dönüş düzeltmesinin içinde (km)", 5.0 * slope / 1e3, ReturnMax / 1e3);
        }
        std::printf("\nSonuç: %s (%d hata)\n", fails ? "BAŞARISIZ" : "TAMAM", fails);
        return fails ? 1 : 0;
    }
}

NEBULA_TEST(flyby, "Ay yakın geçişi bölümü: iki hedefli otonom yol düzeltmesi (geçiş yüksekliği ve Dünya'ya dönüş), hızlandırmadan ve FPS'ten bağımsız", Run, false)
