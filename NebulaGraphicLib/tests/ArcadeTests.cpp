// Kaynak: NebulaTests (arcade). Savaş bölümlerinin kurgu sistemleri, gerçek oyun yolundan (SceneRuntime, KeyLayout tuşları, arayüz istekleri):
//   silahların enerji bedeli ve etkisi, savunma yetenekleri ve bekleme süreleri, uçuş yardımı, istasyon hizmeti, refakatçi dronlar,
//   görev hedefleri zinciri, sonsuz dalga, pilot profili (satın alma, kayıt), sentezlenmiş sesler, gövde teması.
#include "TestRegistry.h"
#define NOMINMAX
#include <windows.h>
#include "Engine/Control/KeyLayout.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Runtime/Audio/SynthAudio.h"
#include "Runtime/Scene/SceneRuntime.h"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>

namespace
{
using namespace Nebula;
int fails = 0;
void Check(bool ok, const std::string& what, double m, double e)
{
    std::printf("  %s: %s  (ölçülen %.6g, sınır/beklenen %.6g)\n", ok ? "tamam" : "HATA", what.c_str(), m, e);
    if (!ok) ++fails;
}
EntityId Named(const Scene& s, const std::string& n)
{
    for (const Entity& e : s.Entities()) if (e.name == n) return e.id;
    return InvalidEntity;
}
double Speed(const Entity& a, const Entity& b)
{
    double v = 0.0;
    for (int k = 0; k < 3; ++k) { const double d = a.rigidBody->velocity[k] - b.rigidBody->velocity[k]; v += d * d; }
    return std::sqrt(v);
}
double Distance(const Entity& a, const Entity& b)
{
    const double x = a.transform.position.x - b.transform.position.x, y = a.transform.position.y - b.transform.position.y, z = a.transform.position.z - b.transform.position.z;
    return std::sqrt(x * x + y * y + z * z);
}

struct Game
{
    Scene s;
    NebulaApp::SceneRuntime rt;
    NebulaApp::FrameInput input;
    EntityId player = InvalidEntity;
    std::vector<CombatSystem::Event> events;
    bool Load(const char* file, bool encounter)
    {
        std::string err;
        if (!SceneSerializer::Load(s, file, &err)) { std::printf("yük: %s\n", err.c_str()); ++fails; return false; }
        if (!encounter) s.environment.encounter.clear();
        rt.Reset();
        player = Named(s, "Muhafız");
        rt.pilot.vehicle = player;
        return player != InvalidEntity;
    }
    Entity& P() { return *s.Find(player); }
    void Run(double seconds, const std::function<void(int)>& before = nullptr)
    {
        const int n = int(seconds * 60.0 + 0.5);
        for (int i = 0; i < n; ++i)
        {
            input.keys = ScriptInputState{};
            if (before) before(i);
            rt.Update(s, input, 1.0f / 60.0f, nullptr);
            for (const CombatSystem::Event& e : rt.combat.Events()) events.push_back(e);
        }
    }
    // Aracı bir varlığın yanına koyar (varlığın hızıyla).
    void Place(Entity& e, const Entity& by, double gap)
    {
        const double r = CombatSystem::BoundingRadius(by) + gap;
        e.transform.position = { by.transform.position.x, by.transform.position.y + r, by.transform.position.z };
        for (int k = 0; k < 3; ++k) e.rigidBody->velocity[k] = by.rigidBody->velocity[k];
        for (double& p : e.rigidBody->simPosition) p = 0.0;
        e.rigidBody->simSynced = false;
        if (e.vehicle) e.vehicle->initialized = false;
    }
    // Hareketsiz hedef: oyuncunun burnunun önünde.
    EntityId Dummy(double ahead, double shield)
    {
        const EntityId id = s.Duplicate(Named(s, "Şablon Bombardıman"));
        Entity& d = *s.Find(id);
        d.name = "Hedef";
        d.active = true;
        double R[9];
        RotationMatrix(P().transform, R);
        const Entity& p = P();
        d.transform.position = { p.transform.position.x + R[1] * ahead, p.transform.position.y + R[4] * ahead, p.transform.position.z + R[7] * ahead };
        for (int k = 0; k < 3; ++k) d.rigidBody->velocity[k] = p.rigidBody->velocity[k];
        d.combat->autonomy = CombatAutonomy::None;
        d.combat->hullMax = 1.0e9; d.combat->shieldMax = shield; d.combat->shieldRegen = 0.0; d.combat->jamRadius = 0.0;
        return id;
    }
};

// Tuş yönleri kameranın gördüğü eksenlere göre: A burnu sola, W aşağı, D sağa, S yukarı; Ctrl geri.
void Controls()
{
    std::printf("[0] Kontroller: yönler takip kamerasıyla aynı\n");
    struct Case { GameAction key; int axis; double sign; const char* what; };
    const Case cases[] = { { GameAction::RollLeft, 0, -1, "A: burun sola" }, { GameAction::RollRight, 0, 1, "D: burun sağa" },
        { GameAction::NoseUp, 1, 1, "S: burun yukarı" }, { GameAction::NoseDown, 1, -1, "W: burun aşağı" },
        { GameAction::TranslateRight, 2, 1, "sağ ok: sağa öteleme" }, { GameAction::TranslateUp, 3, 1, "yukarı ok: yukarı öteleme" },
        { GameAction::Reverse, 4, -1, "Ctrl: geri" } };
    for (const Case& c : cases)
    {
        Game g;
        if (!g.Load("Scenes/IssSavunma/IssSavunma.nscene", false)) return;
        g.P().transform.position.y += 3000.0;
        g.rt.flightAssist = false;
        g.Run(0.1);
        double R0[9], R1[9];
        RotationMatrix(g.P().transform, R0);
        const VehicleComponent& v = *g.P().vehicle;
        double F[3], U[3], S[3];
        for (int i = 0; i < 3; ++i)
        {
            F[i] = U[i] = 0.0;
            for (int j = 0; j < 3; ++j) { F[i] += R0[i * 3 + j] * v.chaseForward[j]; U[i] += R0[i * 3 + j] * v.chaseUp[j]; }
        }
        S[0] = F[1] * U[2] - F[2] * U[1]; S[1] = F[2] * U[0] - F[0] * U[2]; S[2] = F[0] * U[1] - F[1] * U[0];
        const Entity station = *g.s.Find(Named(g.s, "ISS"));
        double r0[3], r1[3];
        const auto rel = [&](double o[3]) { const Entity& i = *g.s.Find(station.id); for (int k = 0; k < 3; ++k) o[k] = g.P().rigidBody->velocity[k] - i.rigidBody->velocity[k]; };
        rel(r0);
        g.Run(0.5, [&](int i) { KeyLayout::Press(g.input.keys, c.key, i == 0); });
        rel(r1);
        RotationMatrix(g.P().transform, R1);
        double nose[3] = { 0, 0, 0 }, m = 0.0;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) nose[i] += R1[i * 3 + j] * v.chaseForward[j];
        const double* axis = c.axis == 0 || c.axis == 2 ? S : c.axis == 1 || c.axis == 3 ? U : F;
        for (int k = 0; k < 3; ++k) m += axis[k] * (c.axis < 2 ? nose[k] : r1[k] - r0[k]);
        Check(m * c.sign > (c.axis < 2 ? 0.02 : 0.2), c.what, m * c.sign, c.axis < 2 ? 0.02 : 0.2);
    }
    std::printf("    Nişan yardımı elle dönüşle çekişmez\n");
    Game g;
    if (!g.Load("Scenes/IssSavunma/IssSavunma.nscene", false)) return;
    g.P().transform.position.y += 3000.0;
    const EntityId dummy = g.Dummy(500.0, 0.0);
    g.Run(0.1);
    g.rt.uiCommand.aimAssist = 1;
    g.Run(0.5, [&](int) { g.rt.pilot.target = dummy; });
    g.Run(2.0, [&](int i) { g.rt.pilot.target = dummy; KeyLayout::Press(g.input.keys, GameAction::RollLeft, i == 0); });
    double R0[9], R1[9];
    g.Run(0.8, [&](int) { g.rt.pilot.target = dummy; });
    RotationMatrix(g.P().transform, R0);
    g.Run(3.0, [&](int) { g.rt.pilot.target = dummy; });
    RotationMatrix(g.P().transform, R1);
    const double same = R0[1] * R1[1] + R0[4] * R1[4] + R0[7] * R1[7];
    Check(same > 0.995, "burun bırakılan yönde kaldı (kosinüs)", same, 0.995);
    for (const GameAction key : { GameAction::RollLeft, GameAction::NoseUp, GameAction::YawRight })
    {
        g.rt.uiCommand.aimAssist = 0;
        g.Run(1.5, [&](int i) { KeyLayout::Press(g.input.keys, key, i == 0); });
        g.Run(1.5);
        const VehicleState& vs = g.P().vehicle->state;
        const double w = std::sqrt(vs.omega[0] * vs.omega[0] + vs.omega[1] * vs.omega[1] + vs.omega[2] * vs.omega[2]);
        Check(w < 0.03, "tuş bırakılınca dönme durdu (rad/s)", w, 0.03);
    }
}

// Enkaz: hedefin hızıyla sürüklenir, döner, süresi dolunca kaybolur; oyuncuya çarpan parça seker.
void Debris()
{
    std::printf("[0b] Enkaz: sekme, takla, ömür\n");
    Game g;
    if (!g.Load("Scenes/IssSavunma/IssSavunma.nscene", false)) return;
    g.P().transform.position.y += 3000.0;
    const EntityId dummy = g.Dummy(14.0, 0.0);
    g.s.Find(dummy)->combat->hullMax = 1.0e4;
    g.Run(0.1);
    g.Run(1.0, [&](int i) { g.rt.pilot.target = dummy; KeyLayout::Press(g.input.keys, GameAction::Fire, i == 0); });
    // Oyuncuya doğru fırlatılan kıvılcımlar (rastgele saçılmaya bağlı kalmadan).
    {
        const Entity& p = g.P();
        for (int i = 0; i < 20; ++i)
        {
            Particle q;
            q.position[0] = p.transform.position.x + 6.0; q.position[1] = p.transform.position.y; q.position[2] = p.transform.position.z;
            for (int k = 0; k < 3; ++k) q.air[k] = float(p.rigidBody->velocity[k]);
            q.velocity[0] = -20.0f - i; q.tau = 1.0e3f; q.life = 3.0f; q.kind = ParticleKind::Glow; q.solid = true;
            q.birth = g.rt.physics.GetDiagnostics().time;
            g.s.particles.Emit(q);
        }
        g.Run(1.0);
    }
    Check(!g.P().combat->destroyed, "14 m'deki patlamadan sağ çıktı (gövde, J)", g.P().combat->hull, 0.0);
    int hits = 0, sparks = 0, visuals = 0;
    double spin = 0.0;
    for (const auto& e : g.events)
    {
        if (e.target != g.player) continue;
        if (e.debris && e.type != CombatSystem::EventType::SparkHit) ++hits;
        if (e.type == CombatSystem::EventType::SparkHit) ++sparks;
    }
    for (const auto& p : g.rt.combat.Projectiles())
        if (p.debris && p.visual != InvalidEntity) { ++visuals; spin = std::max(spin, std::sqrt(p.omega[0] * p.omega[0] + p.omega[1] * p.omega[1] + p.omega[2] * p.omega[2])); }
    Check(hits > 0, "yakın patlamanın enkazı oyuncuya çarptı", hits, 1);
    Check(sparks >= 20, "kıvılcımlar gövdeden sekti", sparks, 20);
    Check(visuals > 0, "büyük parçalar sahnede", visuals, 1);
    Check(spin > 0.1 && spin < 30.0, "parçalar dönüyor (rad/s)", spin, 30.0);
    g.Run(95.0);
    int left = 0, entities = 0;
    for (const auto& p : g.rt.combat.Projectiles()) if (p.debris) ++left;
    for (const Entity& e : g.s.Entities()) if (e.name.rfind("Enkaz ", 0) == 0) ++entities;
    Check(left == 0 && entities == 0, "süresi dolan enkaz temizlendi (parça + varlık)", left + entities, 0);
}

void Weapons()
{
    std::printf("[1] Silahlar: her biri ateşlenir, enerji harcar, hedefe zarar verir\n");
    for (int slot = 0; slot < int(WeaponKind::Count); ++slot)
    {
        Game g;
        if (!g.Load("Scenes/IssSavunma/IssSavunma.nscene", false)) return;
        // İstasyon ateş hattında kalmasın: oyuncu 3 km yana alınır.
        g.P().transform.position.y += 3000.0;
        const WeaponKind kind = g.P().combat->weapons[size_t(slot)].kind;
        const EntityId dummy = g.Dummy(kind == WeaponKind::Net ? 60.0 : 500.0, kind == WeaponKind::Emp ? 1.0e6 : 0.0);
        g.Run(0.1);
        g.rt.pilot.target = dummy;
        g.rt.uiCommand.selectWeapon = slot;
        g.Run(0.05);
        Check(g.P().combat->selected == slot, std::string(WeaponKindName(kind)) + ": yuva seçimi", g.P().combat->selected, slot);
        const double energy = g.P().combat->energy;
        double low = energy;
        g.Run(kind == WeaponKind::Interceptor || kind == WeaponKind::Swarm ? 9.0 : 4.0, [&](int i) {
            g.rt.pilot.target = dummy;
            if (i < 60) KeyLayout::Press(g.input.keys, GameAction::Fire, i == 0);
            low = std::min(low, g.P().combat->energy);
        });
        int fired = 0;
        for (const auto& e : g.events) if (e.type == CombatSystem::EventType::Fired && e.source == g.player && e.kind == kind) ++fired;
        const Entity& d = *g.s.Find(dummy);
        const double damage = (d.combat->hullMax - d.combat->hull) + (d.combat->shieldMax - d.combat->shield);
        if (kind == WeaponKind::Net) Check(d.combat->captured || fired > 0, "net: atıldı", fired, 1);
        else Check(damage > 1.0, std::string(WeaponKindName(kind)) + ": hedefe zarar (J)", damage, 1.0);
        if (g.P().combat->weapons[size_t(slot)].energyCost > 0.0) Check(low < energy - 2.0, std::string(WeaponKindName(kind)) + ": enerji harcadı (EN)", energy - low, 2.0);
        if (kind == WeaponKind::Emp) Check(d.combat->stunnedFor > 0.0, "emp: hedefin sistemleri kapandı (s)", d.combat->stunnedFor, 0.0);
    }
}

// Güdümlü roketler tam menzilde, kendi otonomisiyle hareket eden gerçek avcıya karşı.
void LongRange()
{
    std::printf("[1b] Enerji roketleri: 3,2 km'deki avcı\n");
    Game g;
    if (!g.Load("Scenes/IssSavunma/IssSavunma.nscene", false)) return;
    g.P().transform.position.y += 3000.0;
    const EntityId id = g.s.Duplicate(Named(g.s, "Şablon Avcı"));
    {
        double R[9];
        RotationMatrix(g.P().transform, R);
        Entity& d = *g.s.Find(id);
        const Entity& p = g.P();
        d.name = "Avcı"; d.active = true;
        d.transform.position = { p.transform.position.x + R[1] * 3200.0, p.transform.position.y + R[4] * 3200.0, p.transform.position.z + R[7] * 3200.0 };
        for (int k = 0; k < 3; ++k) d.rigidBody->velocity[k] = p.rigidBody->velocity[k];
    }
    g.Run(0.1);
    g.rt.uiCommand.selectWeapon = 6;
    g.Run(0.05);
    double nearest = 1e9;
    size_t most = 0;
    g.Run(26.0, [&](int i) {
        g.rt.pilot.target = id;
        if (i < 5) KeyLayout::Press(g.input.keys, GameAction::Fire, i == 0);
        size_t n = 0;
        for (const auto& p : g.rt.combat.Projectiles())
        {
            if (!p.alive || p.owner != g.player || p.kind != WeaponKind::Swarm) continue;
            ++n;
            const Entity& d = *g.s.Find(id);
            const double r[3] = { p.x[0] - d.transform.position.x, p.x[1] - d.transform.position.y, p.x[2] - d.transform.position.z };
            const double l = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
            nearest = std::min(nearest, l);
            if (i % 120 == 0 && n == 1) std::printf("  t=%.0f roket uzaklığı %.0f m, kalan delta-v %.0f m/s, hedef %d\n", i / 60.0, l, p.deltaV, int(p.target == id));
        }
        most = std::max(most, n);
    });
    const Entity& d = *g.s.Find(id);
    Check(most == 6, "bir salvoda altı roket", double(most), 6);
    Check(nearest < 20.0, "roketler hedefe ulaştı (en yakın, m)", nearest, 20.0);
    Check(d.combat->destroyed || d.combat->hull < d.combat->hullMax, "avcı zarar gördü (J)", d.combat->hullMax - d.combat->hull, 0.0);
}

// Aynı atış gerçek bölüm akışında (Sonsuz Nöbet, ilk dalganın avcısı).
void LongRangeWave()
{
    std::printf("[1c] Enerji roketleri: Sonsuz Nöbet'in ilk avcısı\n");
    Game g;
    if (!g.Load("Scenes/IssSavunma/SonsuzNobet.nscene", true)) return;
    g.Run(12.0);
    EntityId id = InvalidEntity;
    for (const Entity& e : g.s.Entities()) if (e.active && e.combat && e.combat->team == 2 && !e.combat->destroyed) { id = e.id; break; }
    if (id == InvalidEntity) { Check(false, "ilk dalga geldi", 0, 1); return; }
    g.rt.pilot.target = id;
    g.rt.uiCommand.aimAssist = 1;
    g.rt.uiCommand.selectWeapon = 6;
    g.Run(6.0);
    std::printf("  %s, %.0f m, hız farkı %.0f m/s, seçili yuva %d\n", g.s.Find(id)->name.c_str(), Distance(g.P(), *g.s.Find(id)), Speed(g.P(), *g.s.Find(id)), g.P().combat->selected);
    double nearest = 1e9;
    g.events.clear();
    g.Run(24.0, [&](int i) {
        if (i < 5) KeyLayout::Press(g.input.keys, GameAction::Fire, i == 0);
        const Entity& d = *g.s.Find(id);
        size_t n = 0;
        for (const auto& p : g.rt.combat.Projectiles())
        {
            if (!p.alive || p.owner != g.player || p.kind != WeaponKind::Swarm) continue;
            ++n;
            const double r[3] = { p.x[0] - d.transform.position.x, p.x[1] - d.transform.position.y, p.x[2] - d.transform.position.z };
            const double l = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
            nearest = std::min(nearest, l);
            if (i % 120 == 0 && n == 1) std::printf("  t=%.0f roket %.0f m, delta-v %.0f, hedef %d, yanıltıldı %d\n", i / 60.0, l, p.deltaV, int(p.target == id), int(p.enemyDecoyed));
        }
    });
    for (const auto& e : g.events) if (e.type != CombatSystem::EventType::Fired) std::printf("  olay %d tür %d hedef %u\n", int(e.type), int(e.kind), unsigned(e.target));
    const Entity& d = *g.s.Find(id);
    Check(nearest < 20.0, "roketler hedefe ulaştı (en yakın, m)", nearest, 20.0);
    Check(!d.active || d.combat->destroyed || d.combat->hull < d.combat->hullMax, "avcı zarar gördü (J)", d.combat->hullMax - d.combat->hull, 0.0);
}

void Defense()
{
    std::printf("[2] Savunma: yetenekler, bekleme süresi, kalkan yenilenmesi\n");
    Game g;
    if (!g.Load("Scenes/IssSavunma/IssSavunma.nscene", false)) return;
    g.Run(0.1);
    const GameAction keys[4] = { GameAction::Absorber, GameAction::Flare, GameAction::Smoke, GameAction::Jammer };
    for (int i = 0; i < AbilityCount; ++i)
    {
        g.P().combat->energy = g.P().combat->energyMax;
        const double before = g.P().combat->energy;
        g.Run(0.05, [&](int f) { if (f == 0) KeyLayout::Press(g.input.keys, keys[i]); });
        const AbilityState& a = g.P().combat->abilityStates[i];
        const char* name = AbilityKindName(AbilityKind(i));
        Check(a.left > 0.0 && a.ready > 0.0, std::string(name) + ": etkin ve beklemede (s)", a.ready, g.P().combat->abilities[i].cooldown);
        const double used = before - g.P().combat->energy;
        Check(used > 0.5 * g.P().combat->abilities[i].energyCost, std::string(name) + ": enerji (EN)", used, g.P().combat->abilities[i].energyCost);
        const double left = a.left;
        g.Run(0.5, [&](int f) { if (f == 0) KeyLayout::Press(g.input.keys, keys[i]); });
        Check(g.P().combat->abilityStates[i].left < left, std::string(name) + ": beklemede yeniden başlamaz", g.P().combat->abilityStates[i].left, left);
    }
    CombatComponent& c = *g.P().combat;
    c.shield = 0.3 * c.shieldMax;
    c.lastHitTime = g.rt.physics.GetDiagnostics().time;
    g.Run(1.0);
    const double early = g.P().combat->shield;
    g.Run(6.0);
    Check(early < 0.35 * g.P().combat->shieldMax && g.P().combat->shield > 0.4 * g.P().combat->shieldMax, "kalkan gecikmeden sonra yenilenir (J)", g.P().combat->shield, early);
}

void Flight()
{
    std::printf("[3] Uçuş: hızlanma, uçuş yardımı, gövde teması\n");
    double final[2] = {};
    for (int assist = 0; assist < 2; ++assist)
    {
        Game g;
        if (!g.Load("Scenes/IssSavunma/IssSavunma.nscene", false)) return;
        const EntityId iss = Named(g.s, "ISS");
        g.P().transform.position.y += 2000.0;
        g.Run(0.1);
        g.rt.uiCommand.flightAssist = assist;
        g.Run(0.1);
        g.Run(1.5, [&](int i) { KeyLayout::Press(g.input.keys, GameAction::Forward, i == 0); });
        const double fast = Speed(g.P(), *g.s.Find(iss));
        if (assist) Check(fast > 8.0, "1,5 s ileri: göreli hız (m/s)", fast, 8.0);
        g.Run(9.0, [&](int i) { if (i == 0) KeyLayout::Press(g.input.keys, GameAction::ThrottleCut); });
        final[assist] = Speed(g.P(), *g.s.Find(iss));
    }
    Check(final[1] < 2.0, "uçuş yardımı açık: durur (m/s)", final[1], 2.0);
    Check(final[0] > 5.0, "uçuş yardımı kapalı: sürüklenir (m/s)", final[0], 5.0);
    Game g;
    if (!g.Load("Scenes/IssSavunma/IssSavunma.nscene", false)) return;
    const EntityId wall = g.Dummy(60.0, 0.0);
    double R[9];
    RotationMatrix(g.P().transform, R);
    g.Run(0.05);
    g.rt.uiCommand.flightAssist = 0;
    for (int k = 0; k < 3; ++k) g.P().rigidBody->velocity[k] += 25.0 * R[k * 3 + 1];
    const double hull = g.P().combat->hull + g.P().combat->shield;
    double nearest = 1e9;
    g.Run(5.0, [&](int) { nearest = std::min(nearest, Distance(g.P(), *g.s.Find(wall))); });
    Check(nearest > 1.0, "çarpışmada içinden geçmedi (m)", nearest, 1.0);
    Check(g.P().combat->hull + g.P().combat->shield < hull, "çarpışma zararı (J)", hull - g.P().combat->hull - g.P().combat->shield, 0.0);

    // Takip kamerası: araç dönünce burnun arkasına yerleşir ve yuvarlanmayı izler.
    NebulaApp::OrbitCamera cam;
    const auto align = [&](bool roll) {
        double M[9];
        RotationMatrix(g.P().transform, M);
        const NebulaApp::Vec3 a = roll ? cam.Up() : cam.Forward();
        const float s = roll ? -1.0f : 1.0f;
        const int k = roll ? 2 : 1;   // burun +Y, üst −Z
        return double(s * (a.x * float(M[k]) + a.y * float(M[3 + k]) + a.z * float(M[6 + k])));
    };
    for (int i = 0; i < 5; ++i) NebulaApp::SceneRuntime::FollowCamera(g.s, cam, 1.0f / 60.0f, &g.rt.gameplay);
    g.P().transform.rotationDeg.x += 70.0f;
    g.P().transform.rotationDeg.z += 130.0f;
    NebulaApp::SceneRuntime::FollowCamera(g.s, cam, 1.0f / 60.0f, &g.rt.gameplay);
    const double lag = align(false);
    for (int i = 0; i < 180; ++i) NebulaApp::SceneRuntime::FollowCamera(g.s, cam, 1.0f / 60.0f, &g.rt.gameplay);
    Check(align(false) > 0.95 && align(false) > lag, "takip kamerası burnu izler (cos)", align(false), 0.95);
    Check(align(true) > 0.95, "takip kamerası yuvarlanmayı izler (cos)", align(true), 0.95);
}

void Stations()
{
    std::printf("[4] İstasyon hizmeti ve refakatçi dronlar\n");
    Game g;
    NebulaApp::PilotProfile profile;
    profile.levels[int(NebulaApp::Upgrade::DroneCount)] = 1;
    g.rt.encounter.profile = &profile;
    if (!g.Load("Scenes/IssSavunma/IssSavunma.nscene", true)) return;
    g.Run(0.2);
    Check(g.P().combat->weapons.size() == 5, "kilitli silahlar yüklenmedi (açık silah)", double(g.P().combat->weapons.size()), 5);
    for (int i = 0; i < int(WeaponKind::Count); ++i) profile.unlocked[i] = true;
    profile.ApplyTo(*g.P().combat);
    Check(g.P().combat->weapons.size() == 9, "hangarda açılan silahlar geldi", double(g.P().combat->weapons.size()), 9);
    g.Place(g.P(), *g.s.Find(Named(g.s, "ISS")), 60.0);
    CombatComponent& c = *g.P().combat;
    c.hull = 0.4 * c.hullMax; c.energy = 5.0; c.states[0].ammo = 10;
    const double hull = c.hull;
    g.Run(6.0);
    Check(g.P().combat->hull > hull + 2.0e5, "ISS yakınında gövde onarımı (J)", g.P().combat->hull - hull, 2.0e5);
    Check(g.P().combat->energy > 60.0, "enerji yenilendi (EN)", g.P().combat->energy, 60.0);
    Check(g.P().combat->states[0].ammo > 100, "cephane yenilendi (atım)", g.P().combat->states[0].ammo, 100);
    Check(g.rt.encounter.State().radioCount >= 2, "telsiz: istasyon ve dron", g.rt.encounter.State().radioCount, 2);
    g.Run(45.0, [&](int) { g.P().combat->hull = g.P().combat->hullMax; });
    Check(g.rt.encounter.State().dronesMax == 3, "dron sınırı yükseltmeyle 3", g.rt.encounter.State().dronesMax, 3);
    Check(g.rt.encounter.State().drones >= 2, "ISS'den dron doğuşu", g.rt.encounter.State().drones, 2);
    // Dronlar öndeki düşmana ateş eder.
    const EntityId prey = g.Dummy(700.0, 0.0);
    g.Run(12.0);
    Check(g.s.Find(prey)->combat->hull < g.s.Find(prey)->combat->hullMax, "refakatçiler düşmana zarar verdi (J)",
        g.s.Find(prey)->combat->hullMax - g.s.Find(prey)->combat->hull, 0.0);
    double farthest = 0.0;
    int shots = 0;
    for (const Entity& e : g.s.Entities())
        if (e.active && e.combat && e.combat->autonomy == CombatAutonomy::Escort && !e.combat->destroyed) farthest = std::max(farthest, Distance(e, g.P()));
    for (const auto& e : g.events) if (const Entity* q = g.s.Find(e.source)) if (e.type == CombatSystem::EventType::Fired && q->combat && q->combat->autonomy == CombatAutonomy::Escort) ++shots;
    Check(farthest < 400.0, "dronlar oyuncuyu izliyor (en uzak, m)", farthest, 400.0);
    std::printf("    refakatçi atışı: %d, seri en iyi %d, puan %d\n", shots, g.rt.encounter.State().bestCombo, g.rt.encounter.State().score);
}

void KillAll(Game& g)
{
    for (Entity& e : g.s.Entities())
        if (e.active && e.combat && e.combat->team == 2 && !e.combat->destroyed) { e.combat->shield = 0.0; e.combat->hull = std::min(e.combat->hull, 1.0); }
}

void Missions()
{
    std::printf("[5] Devriye: hedef zinciri; sonsuz nöbet: büyüyen dalgalar\n");
    {
        Game g;
        NebulaApp::PilotProfile profile;
        profile.UnlockAll();
        g.rt.encounter.profile = &profile;
        if (!g.Load("Scenes/IssSavunma/Devriye.nscene", true)) return;
        g.Run(0.1);
        const auto& list = g.rt.encounter.Objectives();
        int done = 0;
        for (int step = 0; step < 14 && g.rt.encounter.State().objective >= 0; ++step)
        {
            const auto o = list[size_t(g.rt.encounter.State().objective)];
            if (o.type == NebulaApp::EncounterDirector::ObjectiveType::Kills)
            {
                // Dalganın doğmasını bekle, düşmanı zayıflat ve EMP dalgasıyla bitir.
                for (int k = 0; k < 40 && !list[size_t(g.rt.encounter.State().objective)].done; ++k)
                {
                    KillAll(g);
                    for (Entity& e : g.s.Entities())
                        if (e.active && e.combat && e.combat->team == 2 && !e.combat->destroyed) { g.Place(e, g.P(), 40.0); g.P().combat->energy = 100.0; }
                    for (size_t w = 0; w < g.P().combat->weapons.size(); ++w) if (g.P().combat->weapons[w].kind == WeaponKind::Emp) { g.rt.uiCommand.selectWeapon = int(w); g.P().combat->states[w].ready = 0.0; }
                    g.P().combat->hull = g.P().combat->hullMax;
                    g.Run(3.0, [&](int i) { if (i > 5 && i < 20) KeyLayout::Press(g.input.keys, GameAction::Fire, i == 6); });
                    if (g.rt.encounter.State().objective != 2) break;
                }
            }
            else
            {
                const std::string where = o.type == NebulaApp::EncounterDirector::ObjectiveType::Supply && !o.loaded ? o.from : o.target;
                g.Place(g.P(), *g.s.Find(Named(g.s, where)), 40.0);
                g.P().combat->hull = g.P().combat->hullMax;
                g.Run(o.loaded || o.type != NebulaApp::EncounterDirector::ObjectiveType::Supply ? o.hold + 1.0 : 0.5);
            }
        }
        for (const auto& o : list) done += o.done ? 1 : 0;
        Check(done == int(list.size()), "bütün hedefler sırayla tamamlandı", done, double(list.size()));
        Check(profile.xp > 0 && profile.credits > 0 && profile.Has("grid"), "deneyim, kredi ve başarım kazanıldı", profile.xp, 1);
        Check(!g.rt.gameplay.State().failed, "bölüm kaybedilmedi", g.rt.gameplay.State().failed, 0);
    }
    {
        Game g;
        if (!g.Load("Scenes/IssSavunma/SonsuzNobet.nscene", true)) return;
        int first = 0, last = 0;
        for (int k = 0; k < 45 && g.rt.encounter.State().wave < 7; ++k)
        {
            g.Run(1.5);
            const auto& st = g.rt.encounter.State();
            if (st.wave == 1 && !first) first = st.alive;
            last = std::max(last, st.alive);
            for (Entity& e : g.s.Entities()) if (e.active && e.combat && e.combat->team == 2) { e.combat->destroyed = true; e.active = false; }
        }
        Check(g.rt.encounter.State().wave >= 6 && last > first, "dalgalar sürüyor ve büyüyor (en çok düşman)", last, first);
        Check(!g.rt.gameplay.State().finished, "sonsuz kip kendiliğinden bitmez", g.rt.gameplay.State().finished, 0);
    }
}

void Profile()
{
    std::printf("[6] Pilot profili: satın alma, rütbe, kayıt\n");
    using NebulaApp::PilotProfile;
    using NebulaApp::Upgrade;
    PilotProfile p;
    Check(!p.Buy(Upgrade::Shield) && !p.Buy(WeaponKind::Railgun), "kredisiz satın alınamaz", p.credits, 0);
    p.AddReward(8000);
    Check(p.Rank() >= 3, "deneyim rütbe kazandırır", p.Rank(), 3);
    const int before = p.credits;
    Check(p.Buy(Upgrade::Shield) && p.Buy(WeaponKind::Railgun) && p.credits == before - 140 - 350, "yükseltme ve silah satın alındı (kredi)", p.credits, before - 490);
    Check(p.Unlock("boss") && !p.Unlock("boss") && !p.Unlock("yok"), "başarım bir kez kazanılır", double(p.achievements.size()), 1);
    const std::string file = (std::filesystem::temp_directory_path() / ("nebula_pilot_test_" + std::to_string(GetCurrentProcessId()) + ".json")).u8string();
    Check(p.Save(file), "kaydedildi", 1, 1);
    PilotProfile q;
    Check(q.Load(file) && q.xp == p.xp && q.credits == p.credits && q.Level(Upgrade::Shield) == 1 && q.unlocked[int(WeaponKind::Railgun)] && !q.unlocked[int(WeaponKind::Nova)] && q.Has("boss"),
        "geri okunan profil aynı (kredi)", q.credits, p.credits);
    std::filesystem::remove(std::filesystem::u8path(file));
}

void Audio()
{
    std::printf("[7] Sentezlenmiş sesler: hepsi sonlu, duyulur, kırpılmamış, birbirinden farklı\n");
    std::vector<double> prints;
    int bad = 0, count = 0;
    for (const auto& names : { NebulaApp::SynthAudio::CueNames(), NebulaApp::SynthAudio::LoopNames() })
        for (const std::string& n : names)
        {
            const std::vector<float> w = NebulaApp::SynthAudio::Render(n);
            double peak = 0.0, sum = 0.0, zero = 0.0;
            bool finite = !w.empty();
            for (size_t i = 0; i < w.size(); ++i)
            {
                finite = finite && std::isfinite(w[i]);
                peak = std::max(peak, double(std::fabs(w[i]))); sum += double(w[i]) * w[i];
                if (i && (w[i] > 0) != (w[i - 1] > 0)) zero += 1.0;
            }
            const double print = std::sqrt(sum / std::max<size_t>(1, w.size())) * 1000.0 + zero * 0.37 + double(w.size());
            for (double q : prints) if (std::fabs(q - print) < 1e-6) finite = false;
            prints.push_back(print);
            ++count;
            if (!finite || peak < 0.05 || peak > 1.0) { ++bad; std::printf("    %s: tepe %.3f\n", n.c_str(), peak); }
        }
    Check(bad == 0 && count >= 30, "ses sayısı / hatalı", count, bad);
}

int Start(char** argv, std::initializer_list<void (*)()> parts)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    fails = 0;
    SetCurrentDirectoryA(argv[1]);
    for (void (*part)() : parts) part();
    std::printf(fails ? "\nBAŞARISIZ: %d\n" : "\nTümü başarılı.\n", fails);
    return fails ? 1 : 0;
}
// Birbirinden bağımsız parçalar ayrı testtir: koşu aracı hepsini aynı anda çalıştırır.
int RunWeapons(int, char** argv) { return Start(argv, { Weapons, LongRange, LongRangeWave, Defense, Profile, Audio }); }
int RunFlight(int, char** argv) { return Start(argv, { Controls, Debris, Flight, Stations }); }
int RunMissions(int, char** argv) { return Start(argv, { Missions }); }
}

NEBULA_TEST(arcadeweapons, "Savaş bölümleri: kurgu silahlar, savunma yetenekleri, pilot profili, sentezlenmiş sesler", RunWeapons, true)
NEBULA_TEST(arcadeflight, "Savaş bölümleri: kontrol yönleri, enkaz, uçuş yardımı, gövde teması, istasyon hizmeti, refakatçi dronlar", RunFlight, true)
NEBULA_TEST(arcademissions, "Savaş bölümleri: devriye hedefleri, sonsuz nöbet", RunMissions, true)
