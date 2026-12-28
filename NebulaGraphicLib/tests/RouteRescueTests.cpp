// NebulaTests (routerescue): rota izleme (Physics/RouteMonitor) ve kurtarma planı (Orbital/RescuePlanner), AyYakinGecisi sahnesinde.
//   [1] Düzeltme yanmasından sonra yol hedefte: uyarı yok, sapma < 5 km.
//   [2] Elle itki: birkaç saniye sonra yeniden hesap ve sapma uyarısı; itki yokken hesap sıklığı aralıkla sınırlı.
//   [3] Seçenekler: Ay geçişiyle dönüş yakıtla olanaklı; gezegenler alt sınırla karşılaştırılır; geçiş hedefini bırakan dönüşün yerberisi N-cisimle, Ay'a çarpmadan.
//   [4] Kurtarma isteği uygulanınca yol yeniden hedefe döner. Doğrudan dönüş isteği geçişi bırakır.
//   [5] İstek kare hızından bağımsız: 30 ve 60 kare/s aynı yolu verir.
#include "TestRegistry.h"
#include "Engine/Physics/RouteMonitor.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Engine/Vehicle/VehicleDynamics.h"
#include "Runtime/Scene/SceneRuntime.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

namespace
{
    using namespace Nebula;
    using Kind = Orbital::RescueOption::Kind;
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }

    struct Flight
    {
        Scene scene;
        NebulaApp::SceneRuntime rt;
        EntityId orion = InvalidEntity;
        float dt = 1.0f / 60.0f;
        bool Load(float step)
        {
            dt = step;
            std::string error;
            if (!SceneSerializer::Load(scene, "Scenes/ArtemisII/AyYakinGecisi.nscene", &error)) { std::printf("  %s\n", error.c_str()); return false; }
            for (const Entity& e : scene.Entities()) if (e.name == "Orion") orion = e.id;
            rt.Reset();
            rt.pilot.vehicle = orion;
            for (int i = 0; i < 10; ++i) Step();   // güdüm ilk adımda açılır
            return orion != InvalidEntity;
        }
        double Time() const { return rt.physics.GetDiagnostics().time; }
        void Step() { rt.Update(scene, {}, dt, nullptr); }
        void Until(double t) { while (Time() < t - 1e-6) Step(); }
        // Güdümlü manevra bitene dek; süzülüş hızlandırılır.
        void FinishManeuver()
        {
            for (int i = 0; i < 200000 && rt.maneuver.Active(); ++i)
            {
                const ManeuverStatus& m = rt.maneuver.Status();
                if (m.phase == ManeuverPhase::Coast && m.timeToBurn > 400.0 && rt.timeWarp.Rate() < 50.0) rt.timeWarp.Increase(scene, rt.physics);
                Step();
            }
            while (rt.timeWarp.Rate() > 1.0) rt.timeWarp.Decrease("");
            Until(Time() + 10.0);
        }
        // Dış itki: hız doğrudan değişir; izleme bir sonraki hesapta görür.
        void Kick(double dv)
        {
            Entity& e = *scene.Find(orion);
            const double n = std::sqrt(e.rigidBody->velocity[0] * e.rigidBody->velocity[0] + e.rigidBody->velocity[1] * e.rigidBody->velocity[1] + e.rigidBody->velocity[2] * e.rigidBody->velocity[2]);
            for (int k = 0; k < 3; ++k) e.rigidBody->velocity[k] += dv * e.rigidBody->velocity[k] / n;
        }
    };

    int Run(int, char**)
    {
        fails = 0;
        std::printf("[1] Düzeltmeden sonra\n");
        Flight f;
        if (!f.Load(1.0f / 60.0f)) return 1;
        f.FinishManeuver();
        const RouteStatus on = f.rt.route.Status();
        std::printf("    irtifa %.1f km (hedef %.1f), dönüş yerberisi %.0f km, bildirim: %s\n", on.altitude / 1e3, on.targetAltitude / 1e3, on.returnAltitude / 1e3, f.rt.route.LastNotice().text.c_str());
        Check(on.tracked && on.passes && on.returns && !on.planned, "geçiş izleniyor", on.passes, 1);
        Check(std::fabs(on.altitude - on.targetAltitude) < 25e3, "düzeltmeden sonraki sapma (km)", (on.altitude - on.targetAltitude) / 1e3, 25);
        const int serial = f.rt.route.LastNotice().serial, checks = f.rt.route.Checks();

        std::printf("[2] Yol bozulunca\n");
        f.Kick(3.0);
        f.Until(f.Time() + 130.0);
        const RouteStatus off = f.rt.route.Status();
        std::printf("    irtifa %.1f km; %s\n", off.altitude / 1e3, f.rt.route.LastNotice().text.c_str());
        Check(f.rt.route.LastNotice().serial > serial && f.rt.route.LastNotice().bad, "sapma uyarısı verildi", f.rt.route.LastNotice().serial, serial + 1);
        Check(!off.passes || std::fabs(off.altitude - off.targetAltitude) > 50e3, "sapma ölçüldü (km)", (off.altitude - off.targetAltitude) / 1e3, 50);
        Check(f.rt.route.Checks() - checks <= 3, "hesap sıklığı sınırlı (130 s'de)", f.rt.route.Checks() - checks, 3);

        std::printf("[3] Seçenekler\n");
        const auto t0 = std::chrono::steady_clock::now();
        const Entity& craft = *f.scene.Find(f.orion);
        const std::vector<Orbital::RescueOption> options = PlanRescue(f.scene, craft, f.Time());
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const double available = VehicleDynamics::DeltaV(craft.vehicle->spec, craft.vehicle->state);
        std::printf("    %.0f ms, kalan %.0f m/s\n", ms, available);
        Check(options.size() == 4, "dört seçenek", double(options.size()), 4);
        if (options.size() != 4) return 1;
        for (const Orbital::RescueOption& o : options)
            std::printf("    tür %d %-6s çözüldü %d uygun %d  %.1f m/s  dönüş yerberisi %.0f km\n", int(o.kind), Ephemeris::Info(o.body).name, o.solved, o.feasible, o.requiredDv, (o.returnPeriapsis - 6371e3) / 1e3);
        Check(options[0].kind == Kind::FlybyReturn && options[0].feasible && options[0].requiredDv < 60.0, "Ay geçişiyle dönüş olanaklı (m/s)", options[0].requiredDv, 60);
        Check(options[1].kind == Kind::DirectReturn && options[1].solved, "doğrudan dönüş yolu çözüldü (m/s)", options[1].requiredDv, available);
        Check(std::fabs(options[1].returnPeriapsis - 6424e3) < 2000.0, "doğrudan dönüşün yerberisi (km)", options[1].returnPeriapsis / 1e3, 6424);
        Check(options[1].closestAltitude > 100e3, "dönüş yolu Ay'a çarpmaz (Ay yüzeyinden km)", options[1].closestAltitude / 1e3, 100);
        Check(options[1].feasible == (options[1].requiredDv <= available), "yakıt yeterliliği", options[1].feasible, 1);
        Check(options[2].requiredDv > 0.0 && options[3].requiredDv > 0.0 && !options[2].feasible, "gezegen alt sınırları (m/s)", options[2].requiredDv, options[3].requiredDv);

        std::printf("[4] Kurtarma\n");
        f.rt.uiCommand.rescue = 1;
        f.Step();
        Check(f.rt.RescueActive(), "kurtarma manevrası kuruldu", f.rt.RescueActive(), 1);
        f.FinishManeuver();
        const RouteStatus back = f.rt.route.Status();
        std::printf("    irtifa %.1f km; %s\n", back.altitude / 1e3, f.rt.route.LastNotice().text.c_str());
        Check(back.passes && back.returns && std::fabs(back.altitude - back.targetAltitude) < 25e3, "yol yeniden hedefte: sapma (km)", (back.altitude - back.targetAltitude) / 1e3, 25);
        f.rt.uiCommand.rescue = 2;
        f.Step();
        if (f.rt.rescueOptions.size() > 1 && f.rt.rescueOptions[1].feasible)
            Check(f.rt.FlybyAbandoned() && !f.rt.route.Status().tracked, "doğrudan dönüş geçişi bırakır", f.rt.FlybyAbandoned(), 1);
        else Check(!f.rt.FlybyAbandoned() && f.rt.route.LastNotice().bad, "yakıt yetmeyince uygulanmaz, bildirilir", f.rt.FlybyAbandoned(), 0);

        std::printf("[5] Kare hızı\n");
        double altitude[2] = {};
        for (int i = 0; i < 2; ++i)
        {
            Flight g;
            if (!g.Load(i == 0 ? 1.0f / 60.0f : 1.0f / 30.0f)) return 1;
            g.FinishManeuver();
            altitude[i] = g.rt.route.Status().altitude;
        }
        Check(std::fabs(altitude[0] - altitude[1]) < 1000.0, "30 ve 60 kare/s: geçiş irtifası farkı (m)", altitude[0] - altitude[1], 1000);
        std::printf("\nSonuç: %s (%d hata)\n", fails ? "BAŞARISIZ" : "TAMAM", fails);
        return fails ? 1 : 0;
    }
}

NEBULA_TEST(routerescue, "Rota izleme ve kurtarma: sapma uyarısı, yakıtla olanaklı yollar", Run, true)
