// NebulaTests (autonomytimeline): otonom görevlerin görev çizgisine yazılması (Gameplay/AutonomyTimeline).
//   - Yanma sırası: yönelim, ateşleme, motor kesme beklerken görünür; yapılınca o anda tamamlanır.
//   - Kuyruk Güneş'e dönüşü: açı büyükken görev, hizalanınca tamam; bir kez yazılır.
//   - Paketteki "ignition" aşaması yakınsa ateşleme ikinci kez yazılmaz ve aşama gerçek ateşlemeyle kapanır.
#include "TestRegistry.h"
#include "Engine/Gameplay/AutonomyTimeline.h"

#include <cstdio>
#include <string>

namespace
{
    using namespace Nebula;
    int fails = 0;
    void Check(bool ok, const char* what)
    {
        std::printf("  %s: %s\n", ok ? "tamam" : "HATA", what);
        if (!ok) ++fails;
    }
    const TimelineEvent* Labelled(const MissionTimeline& t, const std::string& part)
    {
        for (const TimelineEvent& e : t.Events()) if (e.label.find(part) != std::string::npos) return &e;
        return nullptr;
    }
    size_t Count(const MissionTimeline& t, const std::string& part)
    {
        size_t n = 0;
        for (const TimelineEvent& e : t.Events()) if (e.label.find(part) != std::string::npos) ++n;
        return n;
    }

    VehicleObservation Observe(double time)
    {
        VehicleObservation o;
        o.time = time;
        o.mass = 26000.0; o.fuel = 8000.0;
        o.engineThrust = 26700.0; o.engineMassFlow = 8.6;
        o.centerBody = 3; o.centerGm = 3.986004418e14;
        o.centerBody = 3; o.centerGm = 3.986004418e14; o.hasInertial = true; o.hasOrbit = true;
        o.inertialPosition[0] = 1.0e8; o.inertialVelocity[1] = 1500.0;
        return o;
    }

    void Fly(bool packaged)
    {
        std::printf("%s\n", packaged ? "[2] Pakette ateşleme aşaması var" : "[1] Yalnız otonom görevler");
        MissionTimeline line;
        TimelineEvent start, burn;
        start.label = "Kalkış"; start.plannedMet = 0.0;
        burn.label = "Aya geçiş"; burn.plannedMet = 1010.0; burn.detect = "ignition";
        line.SetEvents(packaged ? std::vector<TimelineEvent>{ start, burn } : std::vector<TimelineEvent>{ start });
        line.SetLaunchJd(2461132.4);
        ManeuverProgram program;
        ApsisBurn b;
        b.fixedImpulse = true; b.atTime = 1000.0; b.impulse[0] = 30.0;
        program.burns.push_back(b);
        ApsisManeuver maneuver;
        maneuver.Start(program, 0.0);
        AutonomyTimeline autonomy;
        double ignition = -1.0, cutoff = -1.0;
        for (int i = 0; i <= 11000; ++i)
        {
            const double t = i * 0.1;
            if (maneuver.Active()) maneuver.Update(Observe(t));
            if (ignition < 0.0 && maneuver.Status().phase == ManeuverPhase::Burn) ignition = t;
            if (cutoff < 0.0 && maneuver.Status().completedBurns == 1) cutoff = t;
            AutonomyTimelineInput in;
            in.time = in.met = t;
            in.maneuver = &maneuver;
            in.sunTail = maneuver.Status().phase == ManeuverPhase::Coast;
            in.tailAngleDeg = t < 200.0 ? 100.0 - 0.5 * t : 0.0;
            autonomy.Update(line, in);
            if (i == 100)
            {
                const TimelineEvent* turn = Labelled(line, "Kuyruk");
                Check(turn && turn->status == TimelineEvent::Status::Pending, "dönüş sürerken kuyruk görevi bekliyor");
                Check(Labelled(line, "Yanma yönelimi") && Labelled(line, "Motor kesme"), "yaklaşan yanmanın adımları görünür");
                Check(Count(line, "Ateşleme") == (packaged ? 0u : 1u), "ateşleme çizgide bir kez");
            }
        }
        Check(maneuver.Status().phase == ManeuverPhase::Done && ignition > 900.0 && cutoff > ignition, "sabit itkili yanma yapıldı");
        const TimelineEvent* fire = Labelled(line, packaged ? "Aya geçiş" : "Ateşleme");
        const TimelineEvent* stop = Labelled(line, "Motor kesme");
        const TimelineEvent* turn = Labelled(line, "Kuyruk");
        Check(fire && fire->status == TimelineEvent::Status::Done && std::fabs(fire->actualMet - ignition) < 0.2, "ateşleme gerçek anında tamamlandı");
        Check(stop && stop->status == TimelineEvent::Status::Done && std::fabs(stop->actualMet - cutoff) < 0.2, "motor kesme gerçek anında tamamlandı");
        Check(turn && turn->status == TimelineEvent::Status::Done && Count(line, "Kuyruk") == 1, "kuyruk Güneş'e dönüşü tamamlandı");
    }

    int Run(int, char**)
    {
        fails = 0;
        Fly(false);
        Fly(true);
        std::printf("\nSonuç: %s (%d hata)\n", fails ? "BAŞARISIZ" : "TAMAM", fails);
        return fails ? 1 : 0;
    }
}

NEBULA_TEST(autonomytimeline, "Otonom görevler görev çizgisinde: yanma adımları, kuyruk Güneş'e", Run, true)
