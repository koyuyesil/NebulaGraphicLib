// Kaynak: NebulaTests (combat). Savaş fiziği: NASA standart parçalanma modeli, kesit–kutu isabeti, Gauss ışını, orantılı seyir,
// mermi isabetinde momentum korunumu, lazer ısıl modeli, parçalanma ve belirlenimcilik.
#include "TestRegistry.h"
#define NOMINMAX
#include <windows.h>
#include "Engine/Combat/Ballistics.h"
#include "Engine/Combat/CombatSystem.h"
#include "Engine/Combat/Fragmentation.h"
#include "Engine/Physics/PhysicsWorld.h"
#include <cmath>
#include <cstdio>

namespace
{
using namespace Nebula;
static int fails = 0;
static void Check(bool ok, const char* what, double m, double e)
{
    std::printf("  %s: %s  (ölçülen %.6g, sınır/beklenen %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
    if (!ok) ++fails;
}

// İki cisimli boş sahne: atıcı (orijinde, +Y'ye bakar) ve hedef (+Y'de d metrede). Çekim yok.
struct Range
{
    Scene scene;
    PhysicsWorld physics;
    CombatSystem combat;
    EntityId shooter = InvalidEntity, target = InvalidEntity;
    Range(double d, WeaponSpec w, double targetHull)
    {
        scene.environment.gravity[0] = scene.environment.gravity[1] = scene.environment.gravity[2] = 0.0;
        scene.environment.fixedTimeStep = 1.0 / 60.0;
        scene.environment.mode = SimulationMode::Physics;
        {
            Entity& e = scene.CreateEntity("Atıcı");
            RigidBodyComponent rb; rb.mass = 2000.0; rb.useGravity = false; rb.mutualGravity = false;
            e.rigidBody = rb;
            CombatComponent c; c.team = 1; c.hullMax = 1e6;
            HitBox b; b.half[0] = b.half[1] = b.half[2] = 1.0f; c.hitboxes.push_back(b);
            w.mount[1] = 1.5f;
            c.weapons.push_back(w);
            e.combat = c;
            shooter = e.id;
        }
        {
            Entity& e = scene.CreateEntity("Hedef");
            e.transform.position = { 0.0, d, 0.0 };
            RigidBodyComponent rb; rb.mass = 800.0; rb.useGravity = false; rb.mutualGravity = false;
            e.rigidBody = rb;
            CombatComponent c; c.team = 2; c.hullMax = targetHull;
            HitBox b; b.half[0] = 1.0f; b.half[1] = 1.0f; b.half[2] = 1.0f; c.hitboxes.push_back(b);
            e.combat = c;
            target = e.id;
        }
        physics.postStep = [this](Scene& s, double t, double h) { combat.PostStep(s, physics, t, h); };
        physics.preStep = [this](Scene& s, double t, double h) { combat.PreStep(s, physics, t, h); };
        combat.Reset();
    }
    void Frame(bool fire)
    {
        combat.BeginFrame(scene, physics.GetDiagnostics().time);
        VehicleCommand c; c.fire = fire;
        combat.ApplyCommand(scene, *scene.Find(shooter), c);
        physics.Step(scene);
        combat.EndFrame(scene, physics.GetDiagnostics().time, 1.0f / 60.0f);
    }
    double Momentum(int k) const
    {
        double p = 0.0;
        for (const Entity& e : scene.Entities()) if (e.active && e.rigidBody) p += e.rigidBody->mass * e.rigidBody->velocity[k];
        for (const CombatSystem::Projectile& q : combat.Projectiles()) if (q.alive) p += q.mass * q.v[k];
        return p;
    }
};

int Run([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);

    std::printf("[1] NASA standart parçalanma modeli (Johnson 2001)\n");
    {
        using namespace Fragmentation;
        Check(std::fabs(CollisionCount(1000.0, 0.1) - 0.1 * std::pow(1000.0, 0.75) * std::pow(0.1, -1.71)) < 1e-9,
            "N(>Lc) = 0,1 M^0,75 Lc^-1,71", CollisionCount(1000.0, 0.1), 0.1 * std::pow(1000.0, 0.75) * std::pow(0.1, -1.71));
        bool cat = false;
        // 0,1 kg @ 1 km/s → 50 kJ; 800 kg hedefte 0,0625 J/g: yıkıcı değil, M = m v² (km/s) = 0,1 kg
        const double m1 = CollisionMass(800.0, 0.1, 1000.0, &cat);
        Check(!cat && std::fabs(m1 - 0.1) < 1e-12, "yıkıcı olmayan çarpışmada kopan kütle m v²", m1, 0.1);
        // 15 kg @ 3 km/s → 67,5 MJ; 800 kg hedefte 84 J/g ≥ 40: yıkıcı, M = M_t + m_p
        const double m2 = CollisionMass(800.0, 15.0, 3000.0, &cat);
        Check(cat && std::fabs(m2 - 815.0) < 1e-9, "yıkıcı çarpışmada kopan kütle M_t + m_p", m2, 815.0);
        Check(std::fabs(Area(0.001) - 0.540424e-6) < 1e-15 && std::fabs(Area(1.0) - 0.556945) < 1e-12, "ortalama kesit alanı A(Lc)", Area(1.0), 0.556945);
        Check(std::fabs(Alpha(-1.2) - 0.3) < 1e-12 && std::fabs(Mu1(-1.1) + 0.6) < 1e-12 && std::fabs(Mu2(0.0) + 2.0) < 1e-12 && std::fabs(SigmaSmall(-3.5) - 0.2) < 1e-12,
            "A/m katsayı işlevleri (uzay aracı)", Alpha(-1.2), 0.3);

        Settings s; s.lcMin = 0.05; s.maxCount = 100000;
        Rng a; a.state = 12345;
        const std::vector<Fragment> f = Breakup(800.0, s, a);
        double sum = 0.0, maxDv = 0.0;
        for (const Fragment& x : f) { sum += x.mass; maxDv = std::max(maxDv, std::sqrt(x.dv[0] * x.dv[0] + x.dv[1] * x.dv[1] + x.dv[2] * x.dv[2])); }
        const double untracked = ExpectedMass(800.0, 0.001, s.lcMin);
        Check(std::fabs(sum + untracked - 800.0) < 1e-6 * 800.0, "parça kütleleri + izlenmeyen beklenen kütle = M", sum + untracked, 800.0);
        const double n = CollisionCount(800.0, s.lcMin) - CollisionCount(800.0, s.lcMax);
        std::printf("    parça: %zu (beklenen güç yasası sayısı %.0f), izlenmeyen kütle %.2f kg, en büyük Δv %.0f m/s\n", f.size(), n, untracked, maxDv);
        Check(f.size() > 0.8 * n && f.size() <= size_t(n + s.largePieces + 1), "parça sayısı güç yasasıyla uyumlu", double(f.size()), n);

        // Δv dağılımı: log₁₀ Δv − (0,9 χ + 2,9) ortalaması 0, standart sapması 0,4
        double m = 0.0, m2s = 0.0; int k = 0;
        for (const Fragment& x : f)
        {
            const double dv = std::sqrt(x.dv[0] * x.dv[0] + x.dv[1] * x.dv[1] + x.dv[2] * x.dv[2]);
            const double z = std::log10(dv) - (0.9 * std::log10(x.areaToMass) + 2.9);
            m += z; m2s += z * z; ++k;
        }
        m /= k; const double sd = std::sqrt(m2s / k - m * m);
        Check(std::fabs(m) < 0.03 && std::fabs(sd - 0.4) < 0.03, "log Δv dağılımı N(0,9χ+2,9; 0,4)", sd, 0.4);

        Rng b; b.state = 12345;
        const std::vector<Fragment> g = Breakup(800.0, s, b);
        bool same = g.size() == f.size();
        for (size_t i = 0; same && i < f.size(); ++i) same = f[i].mass == g[i].mass && f[i].dv[0] == g[i].dv[0];
        Check(same, "aynı tohum aynı parça bulutu", double(g.size()), double(f.size()));
    }

    std::printf("[2] Geometri ve ışın\n");
    {
        const double c[3] = { 0, 10, 0 }, h[3] = { 1, 1, 1 };
        const double p0[3] = { 0, 0, 0 }, p1[3] = { 0, 20, 0 }, q1[3] = { 3, 20, 0 };
        double t = 0; int face = 0;
        const bool hit = Ballistics::SegmentBox(p0, p1, c, h, t, face);
        Check(hit && std::fabs(t - 0.45) < 1e-12 && face == -2, "kesit–kutu: giriş t = 0,45, alt Y yüzü", t, 0.45);
        Check(!Ballistics::SegmentBox(p0, q1, c, h, t, face), "kesit–kutu: ıska", 0, 0);
        const double w0 = 0.1, lam = 1.07e-6, m2 = 1.5, zr = 3.14159265358979323846 * w0 * w0 / (m2 * lam);
        const double w = Ballistics::BeamRadius(w0, lam, m2, zr);
        Check(std::fabs(w - w0 * std::sqrt(2.0)) < 1e-12, "Gauss ışını: w(z_R) = √2 w₀", w, w0 * std::sqrt(2.0));
        Check(std::fabs(Ballistics::ApertureFraction(w, w) - (1.0 - std::exp(-2.0))) < 1e-12, "a = w'de güç payı 1 − e⁻²", Ballistics::ApertureFraction(w, w), 1.0 - std::exp(-2.0));
    }

    std::printf("[3] Orantılı seyir: yan geçen hedefe önleme (N = 4)\n");
    {
        // Önleyici orijinde, 300 m/s hedefe; hedef 3 km uzakta 40 m/s yana gidiyor. a ≤ 30 m/s².
        double x[3] = { 0, 0, 0 }, v[3] = { 0, 300, 0 }, tx[3] = { 0, 3000, 0 }, tv[3] = { 40, 0, 0 };
        double miss = 1e9;
        const double h = 1.0 / 240.0;
        for (int i = 0; i < 240 * 30; ++i)
        {
            const double r[3] = { tx[0] - x[0], tx[1] - x[1], tx[2] - x[2] };
            const double vr[3] = { tv[0] - v[0], tv[1] - v[1], tv[2] - v[2] };
            double a[3], closing;
            Ballistics::ProportionalNavigation(r, vr, 4.0, a, closing);
            const double al = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
            if (al > 30.0) for (double& q : a) q *= 30.0 / al;
            for (int k = 0; k < 3; ++k) { v[k] += a[k] * h; x[k] += v[k] * h; tx[k] += tv[k] * h; }
            const double d = std::sqrt((tx[0] - x[0]) * (tx[0] - x[0]) + (tx[1] - x[1]) * (tx[1] - x[1]) + (tx[2] - x[2]) * (tx[2] - x[2]));
            miss = std::min(miss, d);
            if (closing < 0.0) break;
        }
        Check(miss < 1.5, "ıska uzaklığı (m)", miss, 1.5);
    }

    std::printf("[4] Kinetik isabet: momentum korunumu ve enerji\n");
    {
        WeaponSpec w; w.kind = WeaponKind::Kinetic; w.projectileMass = 0.1; w.muzzleSpeed = 1000.0; w.interval = 10.0; w.ammo = 10;
        Range r(500.0, w, 1e9);
        const double p0 = r.Momentum(1);
        double energy = 0.0;
        bool fired = false;
        for (int i = 0; i < 120; ++i)
        {
            r.Frame(i == 0);
            for (const CombatSystem::Event& e : r.combat.Events())
            {
                if (e.type == CombatSystem::EventType::Fired) fired = true;
                if (e.type == CombatSystem::EventType::Hit) energy = e.energy;
            }
            if (energy > 0.0) break;
        }
        Check(fired, "atış yapıldı", fired, 1);
        Check(std::fabs(energy - 0.5 * 0.1 * 1000.0 * 1000.0) < 1.0, "isabet enerjisi ½ m v_göreli² (J)", energy, 5e4);
        const Entity* s = r.scene.Find(r.shooter);
        const Entity* t = r.scene.Find(r.target);
        Check(std::fabs(s->rigidBody->velocity[1] + 0.1 * 1000.0 / 2000.0) < 1e-12, "geri tepme Δv = −m u / M", s->rigidBody->velocity[1], -0.05);
        Check(std::fabs(t->rigidBody->velocity[1] - 0.1 * (1000.0 + 0.0) / 800.0) < 1e-6, "hedefe aktarılan Δv = m v_göreli / M", t->rigidBody->velocity[1], 0.125);
        Check(std::fabs(r.Momentum(1) - p0) < 1e-9, "toplam momentum korunur (kg m/s)", r.Momentum(1), p0);
    }

    std::printf("[5] Parçalanma: dayanım bitince NASA modeliyle enkaz, belirlenimcilik\n");
    {
        WeaponSpec w; w.kind = WeaponKind::Kinetic; w.projectileMass = 0.1; w.muzzleSpeed = 1000.0; w.interval = 10.0; w.ammo = 10;
        auto run = [&](std::vector<double>& out) {
            Range r(300.0, w, 1e4);
            r.combat.fragmentation.lcMin = 0.1;
            bool destroyed = false;
            for (int i = 0; i < 180; ++i)
            {
                r.Frame(i == 0);
                for (const CombatSystem::Event& e : r.combat.Events()) if (e.type == CombatSystem::EventType::Destroyed) destroyed = true;
            }
            size_t n = 0; double mass = 0.0;
            for (const CombatSystem::Projectile& p : r.combat.Projectiles()) if (p.debris) { ++n; mass += p.mass; out.push_back(p.x[0]); }
            Check(destroyed && !r.scene.Find(r.target)->active, "hedef parçalandı ve devre dışı", destroyed, 1);
            std::printf("    enkaz: %zu parça, %.1f kg\n", n, mass);
            Check(n > 10 && mass <= 800.0 + 1e-6, "enkaz parçaları (kütle ≤ M)", double(n), 10);
        };
        std::vector<double> a, b;
        run(a); run(b);
        Check(a == b, "iki koşuda aynı enkaz konumları", double(a.size()), double(b.size()));
    }

    std::printf("[6] Lazer ısıl modeli: C dT/dt = P(1/η − 1) − εσA(T⁴ − T_y⁴)\n");
    {
        WeaponSpec w; w.kind = WeaponKind::Laser; w.laserPower = 100e3; w.efficiency = 0.35; w.heatCapacity = 2e4; w.radiatorArea = 20.0;
        w.emissivity = 0.85; w.temperatureLimit = 400.0; w.range = 5000.0; w.beamWaist = 0.1; w.beamQuality = 1.5;
        Range r(800.0, w, 1e12);
        r.Frame(true);
        const double T0 = r.scene.Find(r.shooter)->combat->states[0].temperature;
        r.Frame(true);
        const double T1 = r.scene.Find(r.shooter)->combat->states[0].temperature;
        const double waste = 100e3 * (1.0 / 0.35 - 1.0);
        const double rad = 0.85 * 5.670374419e-8 * 20.0 * (std::pow(T0, 4) - std::pow(233.0, 4));
        const double expect = (waste - rad) / 2e4 / 60.0;
        Check(std::fabs((T1 - T0) - expect) < 1e-9, "bir adımda sıcaklık artışı (K)", T1 - T0, expect);
        int steps = 2; bool over = false;
        while (steps < 60 * 60 && !over) { r.Frame(true); ++steps; over = r.scene.Find(r.shooter)->combat->states[0].overheated; }
        std::printf("    aşırı ısınma %.1f s sonra\n", steps / 60.0);
        Check(over, "sınırda lazer kesilir", steps / 60.0, 0);
        const double hull = r.scene.Find(r.target)->combat->hull;
        // Soğurulan güç α P (1 − e^{−2a²/w²}); a = √(4/π) m (2×2 m yüz), w ≈ w₀
        Check(hull < 1e12, "hedef ısıtıldı (dayanım azaldı)", 1e12 - hull, 0);
    }

    std::printf(fails ? "\nBAŞARISIZ: %d\n" : "\nTümü başarılı.\n", fails);
    return fails ? 1 : 0;
}
}

NEBULA_TEST(combat, "Savaş fiziği: NASA parçalanma modeli, isabet, Gauss ışını, orantılı seyir, momentum, lazer ısısı", Run, false)
