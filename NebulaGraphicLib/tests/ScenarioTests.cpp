// Kaynak: NebulaTests (scenarios). Orion bölümleri: sahne kararlılığı ve gerçek sahnede plan
#include "TestRegistry.h"
// Senaryo sahneleri (betiksiz fizik) ve gerçek sahnede transfer planı.
#define NOMINMAX
#include <windows.h>
#include "Engine/Vehicle/PilotAssist.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Editor/ScenePresets.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

namespace
{
using namespace Nebula;
static int g_fail = 0;
static void Check(bool ok, const char* what, double got = 0, double lim = 0)
{ std::printf("  %s: %s  (%.4g, sınır %.4g)\n", ok ? "tamam" : "HATA", what, got, lim); if (!ok) ++g_fail; }
static double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static const Entity* Named(const Scene& s, const char* n) { for (const Entity& e : s.Entities()) if (e.name == n) return &e; return nullptr; }
static double Dist(const Entity* a, const Entity* b)
{ const double d[3] = { a->transform.position.x-b->transform.position.x, a->transform.position.y-b->transform.position.y, a->transform.position.z-b->transform.position.z };
  return std::sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]); }
static void Run(Scene& s, PhysicsWorld& w, double seconds)
{
    const int steps = int(seconds / s.environment.fixedTimeStep + 0.5);
    for (int i = 0; i < steps; ++i)
    {
        if (i % 240 == 0) CelestialFrame::Update(s, CelestialFrame::JulianDate(s.environment, w.GetDiagnostics().time));
        w.Step(s);
    }
}

int Run(int, char**)
{
    setvbuf(stdout, nullptr, _IONBF, 0); SetConsoleOutputCP(CP_UTF8);
    const double R = 1737400.0;
    std::printf("[1] Orion'la buluşma sahnesi: 2 dk itkisiz\n");
    {
        Scene s; NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::OrionRendezvous);
        const Entity *lm = Named(s, "Ay modülü"), *orion = Named(s, "Orion"), *moon = Named(s, "Ay");
        Check(lm && orion && moon && lm->script && lm->script->className == "OrionBulusma", "araç, Orion, Ay ve betik OrionBulusma");
        const double d0 = Dist(lm, orion);
        PhysicsWorld w; Run(s, w, 120.0);
        const double d1 = Dist(s.Find(lm->id), s.Find(orion->id));
        std::printf("    uzaklık %.2f → %.2f m, araç irtifası %.3f km\n", d0, d1, (Dist(s.Find(lm->id), moon) - R) / 1e3);
        Check(std::fabs(d0 - 5000.0) < 1.0 && std::fabs(d1 - d0) < 5.0, "aynı yörüngede 5 km arayla kalır (m)", d1 - d0, 5);
    }
    std::printf("[2] Ay'dan Orion'a sahnesi: araç pistte durur (10 s)\n");
    {
        Scene s; NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::MoonAscentToOrion);
        const Entity* lm = Named(s, "Ay modülü");
        Check(lm && lm->script && lm->script->className == "AydanOrion", "betik AydanOrion");
        const Geometry::DVec3 p0 = lm->transform.position;
        PhysicsWorld w; Run(s, w, 10.0);
        const Entity* l = s.Find(lm->id);
        const double move = std::sqrt(std::pow(l->transform.position.x-p0.x,2)+std::pow(l->transform.position.y-p0.y,2)+std::pow(l->transform.position.z-p0.z,2));
        const double v = std::sqrt(l->rigidBody->velocity[0]*l->rigidBody->velocity[0]+l->rigidBody->velocity[1]*l->rigidBody->velocity[1]+l->rigidBody->velocity[2]*l->rigidBody->velocity[2]);
        std::printf("    yer değiştirme %.3f m, hız %.2e m/s, duruyor: %s\n", move, v, w.IsResting(lm->id) ? "evet" : "hayır");
        Check(move < 0.2 && v < 0.01 && w.IsResting(lm->id), "pistte durur");
    }
    std::printf("[3] Orion'dan Ay'a sahnesi: 2 dk itkisiz, Orion'a 60 m\n");
    {
        Scene s; NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::OrionToMoon);
        const Entity *lm = Named(s, "Ay modülü"), *orion = Named(s, "Orion");
        Check(lm && lm->script && lm->script->className == "OriondanAy", "betik OriondanAy");
        PhysicsWorld w; Run(s, w, 120.0);
        const double d = Dist(s.Find(lm->id), s.Find(orion->id));
        Check(std::fabs(d - 60.0) < 2.0, "Orion'a uzaklık (m)", d, 60);
    }
    std::printf("[4] Gerçek sahnede plan (gelgit dahil, h = 1/30 s): Δv anlık, varışa dek fizik\n");
    {
        Scene s; NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::OrionRendezvous);
        s.environment.fixedTimeStep = 1.0 / 30.0;
        const Entity* lm = Named(s, "Ay modülü"); const Entity* orion = Named(s, "Orion");
        const EntityId lid = lm->id, oid = orion->id;
        PilotAssist p; p.vehicle = lid; p.target = oid;
        p.Update(s, 0.0);
        const bool ok = p.MakePlan(s, 0.0);
        Check(ok, ("plan " + p.Notice()).c_str());
        if (ok)
        {
            const TransferPlan plan = p.Plan();
            const double dv = std::sqrt(plan.dv[0]*plan.dv[0]+plan.dv[1]*plan.dv[1]+plan.dv[2]*plan.dv[2]);
            std::printf("    Δv1 %.3f m/s, uçuş %.0f s\n", dv, plan.arrivalTime);
            Entity* c = s.Find(lid); for (int k=0;k<3;++k) c->rigidBody->velocity[k] += plan.dv[k];
            PhysicsWorld w; double minD = 1e30, tMin = 0; const double t0 = Now();
            const int steps = int((plan.arrivalTime + 300.0) * 30.0);
            for (int i = 0; i < steps; ++i)
            {
                if (i % 30 == 0) CelestialFrame::Update(s, CelestialFrame::JulianDate(s.environment, w.GetDiagnostics().time));
                w.Step(s);
                if (i % 3 == 0) { const double d = Dist(s.Find(lid), s.Find(oid)); if (d < minD) { minD = d; tMin = w.GetDiagnostics().time; } }
            }
            std::printf("    en yakın %.1f m, t = %.0f s (%.0f s hesap)\n", minD, tMin, Now() - t0);
            Check(minD < 500.0, "iki cisim planı gerçek sahnede (gelgit, 85 cisim) 500 m içinde tutar; kalan sapma düzeltme Δv'siyle giderilir", minD, 500);
        }
    }
    std::printf("[5] ISS→Ay sahnesi: ISS yörünge koridoru\n");
    {
        Scene s; NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::IssToMoon);
        const Entity* iss = Named(s, "ISS");
        Check(iss && iss->orbitLine && iss->orbitLine->tunnelHalfWidth > 0.0, "ISS yörünge koridoru tanımlı", iss && iss->orbitLine ? iss->orbitLine->tunnelHalfWidth : 0.0, 0.0);
    }
    std::printf("\nSonuç: %s (%d hata)\n", g_fail == 0 ? "TAMAM" : "BAŞARISIZ", g_fail);
    return g_fail ? 1 : 0;
}
}

NEBULA_TEST_LEGACY(scenarios, "Orion bölümleri: sahne kararlılığı ve gerçek sahnede plan", Run, true)
