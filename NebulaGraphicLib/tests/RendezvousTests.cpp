// Kaynak: NebulaTests (rendezvous). Otonom yaklaşma ve kenetlenme, gerçek sahnede kapalı döngü
#include "TestRegistry.h"
#define NOMINMAX
#include <windows.h>
#include "Engine/Vehicle/PilotAssist.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Scene/SceneSerializer.h"
#include <chrono>
#include <cmath>
#include <cstdio>

namespace
{
using namespace Nebula;
static int fails = 0;
static void Check(bool ok, const char* what, double m, double e)
{
    std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
    if (!ok) ++fails;
}
int Run([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    SetCurrentDirectoryA(argv[1]);
    Scene s; std::string err;
    if (!SceneSerializer::Load(s, "Scenes/Test/OrionBulusma.nscene", &err)) { std::printf("yük: %s\n", err.c_str()); return 1; }
    EntityId craft = 0, orion = 0;
    for (const Entity& e : s.Entities()) { if (e.name == "Ay modülü") craft = e.id; if (e.name == "Orion") orion = e.id; }
    PhysicsWorld w;
    PilotAssist pilot;
    pilot.vehicle = craft;
    pilot.target = orion;
    CelestialFrame::Update(s, s.environment.epochJd);
    pilot.Update(s, 0.0);
    pilot.StartRendezvous(0.0);
    const double thrust = 1600.0, dt = 1.0 / 60.0;
    double dvTotal = 0.0, holdMiss = -1.0;
    RendezvousPhase last = RendezvousPhase::Transfer;
    const auto t0 = std::chrono::steady_clock::now();
    std::printf("Otonom yaklaşma, gerçek sahne (N-cisim, gelgit, dönen çerçeve): Orion'un 5 km gerisinden\n");
    for (int i = 0; i < 60 * 6000; ++i)
    {
        const double t = w.GetDiagnostics().time;
        CelestialFrame::Update(s, CelestialFrame::JulianDate(s.environment, t));
        w.Update(s, dt);
        const double tn = w.GetDiagnostics().time;
        CelestialFrame::Update(s, CelestialFrame::JulianDate(s.environment, tn));
        pilot.Update(s, tn);
        const RendezvousStatus& st = pilot.Rendezvous();
        if (st.phase != last)
        {
            std::printf("  t %6.0f s: %s → %s, LVLH (%.1f, %.1f, %.1f) m, göreli hız (%.3f, %.3f, %.3f) m/s, Δv %.2f m/s\n", tn,
                RendezvousPhaseName(last), RendezvousPhaseName(st.phase), st.relative[0], st.relative[1], st.relative[2],
                st.relativeVelocity[0], st.relativeVelocity[1], st.relativeVelocity[2], dvTotal);
            if (last == RendezvousPhase::Transfer && st.phase == RendezvousPhase::Glideslope)
                holdMiss = std::hypot(st.relative[0], st.relative[1] + 200.0, st.relative[2]);
            last = st.phase;
        }
        if (st.phase == RendezvousPhase::Docked || st.phase == RendezvousPhase::Failed) break;
        double g[3];
        if (pilot.RendezvousCommand(g))
        {
            Entity* c = s.Find(craft);
            const double gl = std::sqrt(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
            const double step = std::min(gl, thrust / c->rigidBody->mass * dt);
            for (int k = 0; k < 3; ++k) c->rigidBody->velocity[k] += g[k] / gl * step;
            dvTotal += step;
        }
        if (i % (60 * 300) == 0)
            std::printf("    t %6.0f s: %-14s menzil %8.1f m, ρ̇ %+.3f m/s, %s (%.0f s gerçek)\n", tn, RendezvousPhaseName(st.phase), st.range, st.rangeRate,
                st.message.c_str(), std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    }
    const RendezvousStatus& st = pilot.Rendezvous();
    std::printf("  son: %s (%s), menzil %.2f m, ρ̇ %.3f m/s, yanal %.3f m, toplam Δv %.2f m/s\n", RendezvousPhaseName(st.phase),
        st.message.c_str(), st.range, st.rangeRate, std::hypot(st.relative[0], st.relative[2]), dvTotal);
    Check(st.phase == RendezvousPhase::Docked, "kenetlendi", double(int(st.phase)), double(int(RendezvousPhase::Docked)));
    Check(holdMiss >= 0.0 && holdMiss < 20.0, "bekleme noktası ıskası (m), kapalı döngü CW", holdMiss, 20.0);
    Check(dvTotal < 15.0, "toplam Δv (m/s)", dvTotal, 15.0);
    std::printf("Sonuç: %s (%d hata)\n", fails ? "BAŞARISIZ" : "TAMAM", fails);
    return fails;
}
}

NEBULA_TEST(rendezvous, "Otonom yaklaşma ve kenetlenme, gerçek sahnede kapalı döngü", Run, true)
