// NebulaTests (dock): motorun sürdüğü araçla otonom yaklaşma ve kenetlenme, gerçek sahnede, tam yol:
// ControlChannel (otonomi kaynağı) → VehicleController → otomatik yönelim (Wie §7.3) + PWPF → öteleme iticileri, yakıt (Isp) →
// N-cisim fizik (PhysicsWorld::preStep ile her adımda). Sahne: Scenes/Test/KenetlenmeTesti.nscene (Orion'la buluşma
// sahnesinin görev kuralsız kopyası; Ay modülü betik yerine VehicleComponent taşır). Zaman hızlandırmalı (fiziksel 10×).
//   dock          kenetlenme ölçütleri
#include "TestRegistry.h"
#define NOMINMAX
#include <windows.h>
#include "Engine/Control/ControlChannel.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Engine/Vehicle/VehicleController.h"
#include "Engine/Vehicle/VehicleDynamics.h"
#include <algorithm>
#include "Runtime/Scene/SceneRuntime.h"
#include <chrono>
#include <cmath>
#include <cstdio>

namespace
{
    using namespace Nebula;
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }

    int Run([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
    {
        setvbuf(stdout, nullptr, _IONBF, 0);
        fails = 0;
        SetCurrentDirectoryA(argv[1]);
        Scene s;
        std::string err;
        if (!SceneSerializer::Load(s, "Scenes/Test/KenetlenmeTesti.nscene", &err)) { std::printf("yük: %s\n", err.c_str()); return 1; }
        EntityId craft = 0, orion = 0;
        for (const Entity& e : s.Entities()) { if (e.name == "Ay modülü") craft = e.id; if (e.name == "Orion") orion = e.id; }
        Check(craft && s.Find(craft)->vehicle && !s.Find(craft)->script, "araç motorun bileşeniyle, betiksiz", craft ? 1 : 0, 1);

        NebulaApp::SceneRuntime rt;
        rt.Reset();
        rt.pilot.vehicle = craft;
        rt.pilot.target = orion;
        NebulaApp::FrameInput input;
        const float dt = 1.0f / 60.0f;
        // İlk kare: otonomi kaynağı yaklaşmayı başlatır ve 10× hızlandırır (insanın O ve '.' tuşlarıyla aynı istekler).
        {
            VehicleCommand c;
            c.startRendezvous = true;
            rt.control.Submit(ControlSource::Autonomy, c);
            rt.Update(s, input, dt, nullptr);
            for (int i = 0; i < 3; ++i)
            {
                VehicleCommand w; w.timeWarpStep = +1;
                rt.control.Submit(ControlSource::Autonomy, w);
                rt.Update(s, input, dt, nullptr);
            }
        }
        const double fuel0 = s.Find(craft)->vehicle->state.fuel;
        RendezvousPhase last = rt.pilot.Rendezvous().phase;
        double maxAttitudeError = 0.0, holdMiss = -1.0, maxOrionError = 0.0;
        // Orion'un LVLH tutma hatası (°): yönelim ile kare başındaki referansın farkı (tr(RᵀR_ref) = 1 + 2 cos θ)
        auto orionError = [&]() {
            const Entity& o = *s.Find(orion);
            VehicleController::PrepareFrame(s, rt.physics.GetDiagnostics().time);
            double R[9];
            VehicleDynamics::BodyToWorld(o.vehicle->state, R);
            double tr = 0.0;
            for (int i = 0; i < 3; ++i) for (int k = 0; k < 3; ++k) tr += R[k * 3 + i] * o.vehicle->holdReference[k * 3 + i];
            return std::acos(std::clamp((tr - 1.0) / 2.0, -1.0, 1.0)) * 57.29577951;
        };
        const auto t0 = std::chrono::steady_clock::now();
        std::printf("Motor aracıyla otonom yaklaşma (zaman %gx): Orion'un 5 km gerisinden\n", rt.timeWarp.Rate());
        for (int frame = 0; frame < 60 * 3600; ++frame)
        {
            rt.Update(s, input, dt, nullptr);
            const double t = rt.physics.GetDiagnostics().time;
            const RendezvousStatus& st = rt.pilot.Rendezvous();
            if (st.phase != last)
            {
                std::printf("  t %6.0f s: %s → %s, LVLH (%.2f, %.2f, %.2f) m, göreli hız (%.3f, %.3f, %.3f) m/s\n", t,
                    RendezvousPhaseName(last), RendezvousPhaseName(st.phase), st.relative[0], st.relative[1], st.relative[2],
                    st.relativeVelocity[0], st.relativeVelocity[1], st.relativeVelocity[2]);
                if (last == RendezvousPhase::Transfer && st.phase == RendezvousPhase::Glideslope)
                    holdMiss = std::hypot(st.relative[0], st.relative[1] + 200.0, st.relative[2]);
                last = st.phase;
            }
            maxOrionError = std::max(maxOrionError, orionError());
            if (st.phase == RendezvousPhase::Docked || st.phase == RendezvousPhase::Failed) break;
            // Son yaklaşmada itki ekseni hedefe dönük kalmalı (yönelim "hedefe").
            if (st.phase == RendezvousPhase::Final || st.phase == RendezvousPhase::Glideslope)
            {
                const VehicleObservation o = VehicleController::Observe(s, *s.Find(craft), &rt.pilot, t);
                const double d = std::sqrt(o.targetRelative[0] * o.targetRelative[0] + o.targetRelative[1] * o.targetRelative[1]
                    + o.targetRelative[2] * o.targetRelative[2]);
                if (d > 1.0)
                {
                    const double c = (o.bodyToWorld[1] * o.targetRelative[0] + o.bodyToWorld[4] * o.targetRelative[1] + o.bodyToWorld[7] * o.targetRelative[2]) / d;
                    maxAttitudeError = std::max(maxAttitudeError, std::acos(std::fmin(1.0, std::fmax(-1.0, c))) * 57.29577951);
                }
            }
            if (frame % (60 * 30) == 0)
                std::printf("    t %6.0f s: %-14s menzil %8.1f m, ρ̇ %+.3f m/s (%.0f s gerçek)\n", t, RendezvousPhaseName(st.phase),
                    st.range, st.rangeRate, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        }
        const RendezvousStatus& st = rt.pilot.Rendezvous();
        const Entity& c = *s.Find(craft);
        const double used = fuel0 - c.vehicle->state.fuel;
        const double lateral = std::hypot(st.relative[0], st.relative[2]);
        std::printf("  son: %s, menzil %.2f m, ρ̇ %.3f m/s, yanal %.3f m, yakıt %.1f kg, son yaklaşmada en büyük yönelim hatası %.2f°\n",
            RendezvousPhaseName(st.phase), st.range, st.rangeRate, lateral, used, maxAttitudeError);
        Check(st.phase == RendezvousPhase::Docked, "kenetlendi", double(int(st.phase)), double(int(RendezvousPhase::Docked)));
        Check(-st.rangeRate <= 0.15, "temasta kapanma hızı (m/s)", -st.rangeRate, 0.15);
        Check(lateral <= 0.5, "temasta yanal sapma (m)", lateral, 0.5);
        Check(holdMiss >= 0.0 && holdMiss < 20.0, "bekleme noktası ıskası (m)", holdMiss, 20.0);
        Check(used > 0.0 && used < 60.0, "harcanan yakıt (kg; RCS Isp 290 s)", used, 60.0);
        Check(maxAttitudeError < 10.0, "kayma eğimi ve son yaklaşmada itki ekseni hedefe (°)", maxAttitudeError, 10.0);
        Check(maxOrionError < 2.0, "Orion LVLH yönelimini tutar (°)", maxOrionError, 2.0);

        // Temas: kapılar değince yakalama ve sert bağlantı; sonra 600 s birlikte uçuş (içiçe geçme yok).
        const double contact = VehicleController::PortContactDistance(*s.Find(craft), *s.Find(orion));
        int framesToCapture = -1;
        for (int frame = 0; frame < 60 * 120 && framesToCapture < 0; ++frame)
        {
            rt.Update(s, input, dt, nullptr);
            if (VehicleController::IsMated(*s.Find(craft))) framesToCapture = frame;
        }
        Check(framesToCapture >= 0, "kapılar değdi, yakalandı (kare)", framesToCapture, 7200);
        auto orionOwn = [&]() {
            const Entity& o = *s.Find(orion);
            return VehicleDynamics::TotalMass(o.vehicle->spec, o.vehicle->state) - o.vehicle->state.attachedMass;
        };
        const double massStack = s.Find(orion)->rigidBody->mass;
        Check(std::fabs(massStack - orionOwn() - s.Find(craft)->vehicle->mateMass) < 1e-6 && s.Find(craft)->vehicle->mateMass > 2000.0,
            "yığın kütlesi = Orion + araç (kg)", massStack, orionOwn() + s.Find(craft)->vehicle->mateMass);
        double maxGap = 0.0, maxRelSpeed = 0.0;
        auto distance = [&]() {
            const Entity& a = *s.Find(craft); const Entity& b = *s.Find(orion);
            const auto d = a.transform.position - b.transform.position;
            return std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        };
        const double t1 = rt.physics.GetDiagnostics().time;
        while (rt.physics.GetDiagnostics().time < t1 + 600.0)
        {
            rt.Update(s, input, dt, nullptr);
            maxGap = std::max(maxGap, std::fabs(distance() - contact));
            const Entity& a = *s.Find(craft); const Entity& b = *s.Find(orion);
            double dv = 0.0;
            for (int k = 0; k < 3; ++k) dv += (a.rigidBody->velocity[k] - b.rigidBody->velocity[k]) * (a.rigidBody->velocity[k] - b.rigidBody->velocity[k]);
            maxRelSpeed = std::max(maxRelSpeed, std::sqrt(dv));
            maxOrionError = std::max(maxOrionError, orionError());
        }
        std::printf("  bağlı 600 s: merkezler arası %.3f m (temas %.3f m), en büyük sapma %.2e m, göreli hız %.2e m/s, Orion yönelim hatası %.2f°\n",
            distance(), contact, maxGap, maxRelSpeed, maxOrionError);
        Check(VehicleController::IsMated(*s.Find(craft)), "600 s sonra hâlâ kenetli", 1, 1);
        Check(maxGap < 1e-3, "merkezler arası uzaklık temas uzaklığında sabit (içiçe geçme yok, m)", maxGap, 1e-3);
        Check(maxOrionError < 2.0, "yığın LVLH yönelimini tutar (°)", maxOrionError, 2.0);

        // Ayrılma (G): göreli hız 0,1 m/s kapı ekseni boyunca, kütle geri alınır.
        {
            VehicleCommand sep; sep.separateStage = true;
            rt.control.Submit(ControlSource::Autonomy, sep);
            rt.Update(s, input, dt, nullptr);
            const Entity& a = *s.Find(craft); const Entity& b = *s.Find(orion);
            double dv = 0.0;
            for (int k = 0; k < 3; ++k) dv += (a.rigidBody->velocity[k] - b.rigidBody->velocity[k]) * (a.rigidBody->velocity[k] - b.rigidBody->velocity[k]);
            Check(!VehicleController::IsMated(a), "ayrıldı", 0, 0);
            Check(std::fabs(std::sqrt(dv) - 0.1) < 0.01, "ayrılma hızı (m/s)", std::sqrt(dv), 0.1);
            for (int i = 0; i < 60 * 30; ++i) rt.Update(s, input, dt, nullptr);   // 300 s (10×): yeniden yakalama yok, açılır
            Check(!VehicleController::IsMated(*s.Find(craft)) && distance() > contact + 1.0, "ayrılınca uzaklaşır (m)", distance() - contact, 1.0);
            Check(std::fabs(b.rigidBody->mass - orionOwn()) < 1e-6 && b.vehicle->state.attachedMass == 0.0, "Orion kütlesi geri alındı (kg)", b.rigidBody->mass, orionOwn());
            Check(!VehicleController::IsMated(b), "Orion serbest (araca bağlanmadı)", 0, 0);
        }
        std::printf("\nSonuç: %s (%d hata)\n", fails == 0 ? "TAMAM" : "BAŞARISIZ", fails);
        return fails == 0 ? 0 : 1;
    }
}

NEBULA_TEST(dock, "Motor aracıyla otonom kenetlenme: ControlChannel → VehicleController → fizik (tam yol)", Run, true)
