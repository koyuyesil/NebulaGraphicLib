// NebulaTests (transfer): Dünya'dan ayrılış (TLI) ve Ay'ın yanından geçiş, oyunun gerçek yolunda (SceneRuntime, F6 tuşu).
// Scenes/ArtemisII/AyaGecis.nscene hiç dokunulmadan açılır; oyuncu yalnız zamanı hızlandırır. Uçuş bilgisayarı (ApsisManeuver, yakın
// geçiş yanması) yanmaya yaklaşınca hızlandırmayı düşürmeli, yanmayı yapmalı ve araç Ay'ın yanından hedef yükseklikten geçmelidir.
// Sonuç, hızlandırma oranından ve kare hızından bağımsız olmalıdır.
#define _CRT_SECURE_NO_WARNINGS
#include "TestRegistry.h"
#include "Engine/Control/KeyLayout.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Physics/Ephemeris.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Runtime/Scene/SceneRuntime.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>

namespace
{
    using namespace Nebula;
    namespace CF = CelestialFrame;
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }

    constexpr double MoonRadius = 1737400.0, EarthRadius = 6378137.0, Day = 86400.0;

    struct Flight
    {
        bool loaded = false, burned = false;
        double burnStart = -1.0, burnEnd = -1.0, fuelUsed = 0.0;
        double predicted = 0.0;                      // m: yanma sonunda güdümün öngördüğü geçiş
        double closest = 1e30, closestTime = -1.0;   // m (yüzeyden), s
        double returnAltitude = 1e30, returnTime = -1.0;
        double refusedAt = -1.0;                     // s: yanmadan sonra ray kademesinin ilk reddi
        std::string refusal;
        int frames = 0;
    };

    // targetLevel: oyuncunun istediği hızlandırma kademesi (her 0,25 s'de bir F6'ya basar). finish: Ay'dan sonra Dünya'ya dönüşü de izle.
    Flight Fly(int targetLevel, double fps, bool finish)
    {
        Flight out;
        Scene s;
        std::string error;
        if (!SceneSerializer::Load(s, "Scenes/ArtemisII/AyaGecis.nscene", &error)) { std::printf("  %s\n", error.c_str()); return out; }
        const Entity *orion = nullptr;
        for (const Entity& e : s.Entities()) if (e.name == "Orion") orion = &e;
        if (!orion || !orion->vehicle || !orion->vehicle->maneuvers) return out;
        out.loaded = true;
        const EntityId id = orion->id;
        const double fuel0 = orion->vehicle->state.fuel > 0.0 ? orion->vehicle->state.fuel : orion->vehicle->spec.fuel;
        NebulaApp::SceneRuntime rt;
        rt.Reset();
        rt.pilot.vehicle = id;
        const float dt = float(1.0 / fps);
        const int press = std::max(2, int(0.25 * fps));
        double previous = 1e30, previousEarth = 0.0;
        for (int frame = 0; frame < 2000000; ++frame)
        {
            NebulaApp::FrameInput input;
            if (frame % press == 0 && rt.timeWarp.Level() < targetLevel)
            {
                const bool burned = out.burnEnd >= 0.0;
                KeyLayout::Press(input.keys, GameAction::WarpFaster);
                rt.Update(s, input, dt, nullptr);
                if (burned && out.refusedAt < 0.0 && rt.timeWarp.Level() == TimeWarp::FirstRailsLevel - 1 && !rt.timeWarp.Notice().empty())
                {
                    out.refusedAt = rt.physics.GetDiagnostics().time;
                    out.refusal = rt.timeWarp.Notice();
                }
            }
            else rt.Update(s, input, dt, nullptr);
            ++out.frames;
            const double t = rt.physics.GetDiagnostics().time;
            const ManeuverStatus& m = rt.maneuver.Status();
            static const bool trace = std::getenv("NEBULA_TRACE") != nullptr;
            if (trace && (frame < 400 ? frame % 20 : frame % 500) == 0) std::printf("    [iz] kare %d t=%.0f s düzey %d evre %d %.1f s\n", frame, t, rt.timeWarp.Level(), int(m.phase), double(std::clock()) / CLOCKS_PER_SEC);
            if (m.phase == ManeuverPhase::Burn && out.burnStart < 0.0) out.burnStart = t;
            if (m.phase == ManeuverPhase::Failed) { std::printf("  manevra başarısız (t=%.0f s)\n", t); return out; }
            if (m.phase == ManeuverPhase::Done && out.burnEnd < 0.0)
            {
                out.burnEnd = t;
                out.burned = true;
                out.predicted = m.flybyAltitude;
                out.fuelUsed = fuel0 - s.Find(id)->vehicle->state.fuel;
            }
            if (t > 3000.0 && out.burnEnd < 0.0) return out;
            const double jd = CF::JulianDate(s.environment, t);
            double r[3], v[3];
            if (!CF::LocalState(s, *s.Find(id), jd, r, v)) return out;
            const double earth = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
            for (const CF::Attractor& a : CF::Attractors(s, jd))
                if (a.body == static_cast<int>(Ephemeris::Body::Moon))
                {
                    const double d = std::hypot(r[0] - a.r[0], r[1] - a.r[1], r[2] - a.r[2]) - MoonRadius;
                    if (d < out.closest) { out.closest = d; out.closestTime = t; }
                    if (out.burned && t > 2.0 * Day && d > previous && !finish) return out;
                    previous = d;
                }
            if (finish && out.closestTime > 2.0 * Day && t > out.closestTime + Day)
            {
                if (earth < 1.3e7 && rt.timeWarp.Level() > 0) targetLevel = 0;
                if (earth - EarthRadius < out.returnAltitude) { out.returnAltitude = earth - EarthRadius; out.returnTime = t; }
                if ((previousEarth > 0.0 && earth > previousEarth) || earth - EarthRadius < 122e3) return out;
                previousEarth = earth;
            }
            if (t > 14.0 * Day) return out;
        }
        return out;
    }

    void Print(const char* name, const Flight& f)
    {
        std::printf("  %-26s yanma %.1f–%.1f s, yakıt %.1f kg; öngörü %.1f km, geçiş %.1f km (%.2f gün); %d kare\n", name, f.burnStart, f.burnEnd, f.fuelUsed,
            f.predicted / 1e3, f.closest / 1e3, f.closestTime / Day, f.frames);
        if (f.refusedAt >= 0.0) std::printf("    ray kademesi reddi t=%.2f gün: %s\n", f.refusedAt / Day, f.refusal.c_str());
    }

    int Run(int, char**)
    {
        setvbuf(stdout, nullptr, _IONBF, 0);
        fails = 0;
        const Flight a = Fly(6, 60.0, true);    // 1000×: Dünya'ya dönüşe dek
        Print("1000×, 60 kare/s", a);
        std::printf("    dönüş: %.0f km, %.2f gün\n", a.returnAltitude / 1e3, a.returnTime / Day);
        Check(a.loaded && a.burned, "1000× hızlandırırken yanma kendiliğinden yapıldı", a.burned, 1);
        if (!a.burned) return 1;
        Check(std::fabs(a.burnEnd - a.burnStart - 349.0) < 40.0, "yanma süresi NASA'ya yakın (s)", a.burnEnd - a.burnStart, 349);
        Check(std::fabs(a.closest - 6544e3) < 100e3, "Ay'ın yanından hedef yükseklikten geçti (km)", a.closest / 1e3, 6544);
        Check(a.refusedAt < 0.0 || a.refusedAt > a.closestTime + 2.0 * Day, "Ay yolunda ray kademesi reddedilmedi (gün)", a.refusedAt / Day, a.closestTime / Day);
        Check(a.returnTime > 0.0 && a.returnAltitude < 20000e3, "serbest dönüş: motorsuz Dünya'ya döndü (km)", a.returnAltitude / 1e3, 20000);
        const Flight b = Fly(7, 60.0, false), c = Fly(8, 60.0, false), d = Fly(6, 24.0, false);
        Print("10 000×, 60 kare/s", b);
        Print("100 000×, 60 kare/s", c);
        Print("1000×, 24 kare/s", d);
        for (const Flight* f : { &b, &c, &d })
        {
            Check(f->burned, "yanma yapıldı", f->burned, 1);
            Check(std::fabs(f->fuelUsed - a.fuelUsed) < 1.0, "yakıt hızlandırmadan ve FPS'ten bağımsız (kg)", std::fabs(f->fuelUsed - a.fuelUsed), 1.0);
            Check(std::fabs(f->closest - a.closest) < 50e3, "yakın geçiş hızlandırmadan ve FPS'ten bağımsız (km)", std::fabs(f->closest - a.closest) / 1e3, 50);
        }
        std::printf("\nSonuç: %s (%d hata)\n", fails ? "BAŞARISIZ" : "TAMAM", fails);
        return fails ? 1 : 0;
    }
}

NEBULA_TEST(transfer, "Dünya'dan ayrılış ve Ay geçişi: zaman 1000×–100 000× hızlandırılırken otonom yanma, aynı yakın geçiş, serbest dönüş", Run, false)
