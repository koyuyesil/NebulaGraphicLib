// Kaynak: NebulaTests (issdefense). ISS savunması bölümü uçtan uca (SceneRuntime, insan girdisi yolu):
//   - dalga yöneticisi şablonları ISS'nin LVLH çerçevesinde doğurur;
//   - avcılar duruş uzaklığına gelip ISS'ye ateş eder, dronlar ISS'ye çarpar (ISS dayanımı azalır);
//   - oyuncu Tab hedefi + U nişan yardımı + Enter ile kinetik topla avcıları vurur (ControlChannel → CombatSystem);
//   - parçalanan araçların enkazı yörüngede yayılır; benzetim belirlenimcidir (iki koşu aynı sonuç).
// "issdefense --seconds 600" ile süre değiştirilir.
#include "TestRegistry.h"
#include "../src/Engine/Control/KeyLayout.h"
#define NOMINMAX
#include <windows.h>
#include "Editor/ScenePresets.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Runtime/Scene/SceneRuntime.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
using namespace Nebula;
static int fails = 0;
static void Check(bool ok, const char* what, double m, double e)
{
    std::printf("  %s: %s  (ölçülen %.6g, sınır/beklenen %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
    if (!ok) ++fails;
}
static EntityId Named(const Scene& s, const std::string& n)
{
    for (const Entity& e : s.Entities()) if (e.name == n) return e.id;
    return InvalidEntity;
}
static double Dist(const Entity& a, const Entity& b)
{
    const double dx = a.transform.position.x - b.transform.position.x, dy = a.transform.position.y - b.transform.position.y,
        dz = a.transform.position.z - b.transform.position.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

struct Result
{
    int hunterKills = 0, droneKills = 0, protectHits = 0, debrisHits = 0, waves = 0, debris = 0, shotsFired = 0;
    double issHull = 0.0, closestHunter = 1e9, fuel = 0.0;
    double checksum = 0.0;
};

static Result Play(double seconds, bool verbose)
{
    Result r;
    Scene s;
    std::string err;
    if (!SceneSerializer::Load(s, "Scenes/IssSavunma/IssSavunma.nscene", &err)) NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::IssDefense);
    const EntityId player = Named(s, "Muhafız"), iss = Named(s, "ISS");
    NebulaApp::SceneRuntime rt;
    rt.Reset();
    rt.pilot.vehicle = player;
    NebulaApp::FrameInput input;
    const float dt = 1.0f / 60.0f;
    bool assisted = false;
    int lastWave = 0;
    const int frames = int(seconds * 60.0);
    for (int f = 0; f < frames; ++f)
    {
        input.keys = ScriptInputState{};
        const double t = rt.physics.GetDiagnostics().time;
        // Oyuncu: en yakın canlı avcıyı hedefle (Tab yerine doğrudan), nişan yardımını bir kez aç, hizalanınca ateş et.
        const Entity* me = s.Find(player);
        if (me && me->active)
        {
            const Entity* best = nullptr;
            double bd = 1e18;
            for (const Entity& e : s.Entities())
                if (e.active && e.combat && e.combat->team == 2 && !e.combat->disabled && e.combat->autonomy == CombatAutonomy::Hunter)
                {
                    const double d = Dist(e, *me);
                    if (d < bd) { bd = d; best = &e; }
                }
            rt.pilot.target = best ? best->id : InvalidEntity;
            if (best && !assisted) { KeyLayout::Press(input.keys, GameAction::AimAssist); assisted = true; }
            if (best && bd < 2500.0)
            {
                VehicleObservation o;
                rt.combat.Observe(s, *me, o);
                double R[9];
                RotationMatrix(me->transform, R);
                const double nose[3] = { R[1], R[4], R[7] };
                const double c = nose[0] * o.leadDirection[0] + nose[1] * o.leadDirection[1] + nose[2] * o.leadDirection[2];
                if (o.hasLead && c > std::cos(2.5 * 3.14159265358979 / 180.0)) KeyLayout::Press(input.keys, GameAction::Fire, false);
            }
        }
        rt.Update(s, input, dt, nullptr);
        for (const CombatSystem::Event& e : rt.combat.Events())
        {
            const Entity* tg = s.Find(e.target);
            if (e.type == CombatSystem::EventType::Fired && e.source == player) ++r.shotsFired;
            if (e.type == CombatSystem::EventType::Destroyed && tg && tg->combat && tg->combat->team == 2)
            {
                if (tg->combat->autonomy == CombatAutonomy::Drone) ++r.droneKills; else ++r.hunterKills;
                if (verbose) std::printf("    t=%6.1f s: %s parçalandı (%s)\n", t, tg->name.c_str(), e.source == player ? "oyuncu" : "çarpma");
            }
            if (e.type == CombatSystem::EventType::Hit && e.target == iss) { ++r.protectHits; if (e.debris) ++r.debrisHits; }
        }
        const auto& st = rt.encounter.State();
        if (st.wave != lastWave)
        {
            lastWave = st.wave;
            if (verbose) std::printf("    t=%6.1f s: %s (canlı %d, puan %d)\n", t, st.banner.c_str(), st.alive, st.score);
        }
        for (const Entity& e : s.Entities())
            if (e.active && e.combat && e.combat->autonomy == CombatAutonomy::Hunter && s.Find(iss))
                r.closestHunter = std::min(r.closestHunter, Dist(e, *s.Find(iss)));
        if (rt.gameplay.Ended()) { if (verbose) std::printf("    t=%6.1f s: bitti: %s\n", t, rt.gameplay.State().message.c_str()); break; }
    }
    r.waves = rt.encounter.State().wave;
    if (const Entity* i = s.Find(iss)) r.issHull = i->combat->hull;
    for (const CombatSystem::Projectile& p : rt.combat.Projectiles()) if (p.debris) { ++r.debris; r.checksum += p.x[0] + p.v[1]; }
    if (const Entity* me = s.Find(player)) { r.fuel = me->vehicle->state.fuel; r.checksum += me->transform.position.x; }
    if (verbose)
    {
        const auto& st = rt.encounter.State();
        std::printf("    son: dalga %d/%d, puan %d, ISS dayanımı %.2f MJ, ISS isabeti %d (enkaz %d), oyuncu atışı %d, enkaz %d, yakıt %.0f kg\n",
            st.wave, st.waveCount, st.score, r.issHull / 1e6, r.protectHits, r.debrisHits, r.shotsFired, r.debris, r.fuel);
    }
    return r;
}

int Run(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    fails = 0;
    SetCurrentDirectoryA(argv[1]);
    double seconds = 300.0;
    for (int i = 2; i + 1 < argc; ++i) if (std::string(argv[i]) == "--seconds") seconds = std::atof(argv[i + 1]);
    std::printf("[1] %.0f s oyun (oyuncu: otomatik nişan + kinetik top)\n", seconds);
    const Result a = Play(seconds, true);
    Check(a.waves >= 1, "dalga yöneticisi en az bir dalga başlattı", a.waves, 1);
    Check(a.protectHits - a.debrisHits > 0, "düşmanlar ISS'yi vurdu (mermi/çarpma)", a.protectHits - a.debrisHits, 1);
    Check(a.shotsFired > 0, "oyuncu ateş tuşuyla ateş etti (atış)", a.shotsFired, 1);
    Check(a.hunterKills >= 1, "oyuncu en az bir avcıyı parçaladı", a.hunterKills, 1);
    Check(a.debris > 0, "enkaz yörüngede yayılıyor (parça)", a.debris, 1);
    std::printf("[2] Belirlenimcilik: aynı koşu (60 s)\n");
    const Result b = Play(60.0, false), c = Play(60.0, false);
    Check(b.checksum == c.checksum && b.shotsFired == c.shotsFired, "iki koşuda aynı durum", b.checksum, c.checksum);
    std::printf(fails ? "\nBAŞARISIZ: %d\n" : "\nTümü başarılı.\n", fails);
    return fails ? 1 : 0;
}
}

NEBULA_TEST(issdefense, "ISS savunması: dalgalar, düşman otonomisi, oyuncu ateşi (insan girdisi yolu), enkaz, belirlenimcilik", Run, true)
