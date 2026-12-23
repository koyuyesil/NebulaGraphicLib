// Kaynak: NebulaTests (j2). J2 çekimi, düğüm kayması, çizelgeli uydu ve N-cisim hızlandırma kademesi.
//   - İvme: potansiyelin merkezi farkla alınan gradyanı.
//   - Düğüm kayması: sayısal yayılım ↔ birinci derece analitik formül (ölçüt %1, extras/docs/Plan.md).
//   - PhysicsWorld ↔ NBodyPropagator (bağımsız iki tümlev, aynı kuvvet).
//   - Hızlandırma: 1× fizik ↔ 1000× ve 100 000× kademe, 24 saat, Dünya + J2 + Ay + Güneş (ölçüt 100 m).
#include "TestRegistry.h"
#define NOMINMAX
#include <windows.h>
#include "Engine/Orbital/Kepler.h"
#include "Engine/Orbital/NBodyPropagator.h"
#include "Engine/Orbital/SatelliteEphemeris.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Physics/Oblateness.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Physics/TimeWarp.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace
{
    using namespace Nebula;
    using Body = Ephemeris::Body;
    int g_fail = 0;
    constexpr double Pi = 3.14159265358979323846, Epoch = 2459168.5;   // 15 Kasım 2020

    void Check(bool ok, const char* what, double got, double limit)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, got, limit);
        if (!ok) ++g_fail;
    }

    double Distance(const double* a, const double* b)
    {
        return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
    }

    Kepler::Elements Station()
    {
        Kepler::Elements e;
        e.a = Ephemeris::Info(Body::Earth).j2Radius + 420e3;
        e.e = 0.0005;
        e.inclinationDeg = 51.6;
        e.raanDeg = 200.0;
        e.argPeriapsisDeg = 40.0;
        e.meanAnomalyDeg = 10.0;
        return e;
    }

    // Dünya merkezli, dönmeyen gök çerçevesi: Dünya (çarpıştırıcısız), Ay, Güneş, serbest araç ve kinematik istasyon.
    Scene MakeScene(bool oblateness, EntityId& craft, EntityId& station)
    {
        Scene sc;
        SceneEnvironment& env = sc.environment;
        env.gravity[0] = env.gravity[1] = env.gravity[2] = 0.0;
        env.gravityFrame = "Dünya";
        env.celestialFrame = true;
        env.frameBody = static_cast<int>(Body::Earth);
        env.frameRotating = false;
        env.epochJd = Epoch;
        env.siteLatitudeDeg = 28.5;
        env.siteLongitudeDeg = -80.6;
        env.oblateness = oblateness;
        env.fixedTimeStep = 0.1;
        const auto mass = [&](const char* name, Body b) {
            Entity& e = sc.CreateEntity(name);
            e.rigidBody = RigidBodyComponent{};
            e.rigidBody->mass = Ephemeris::Info(b).gm / Scene::GravitationalConstant;
            e.rigidBody->kinematic = true;
            e.rigidBody->useGravity = false;
            e.celestial = CelestialBodyComponent{};
            e.celestial->body = static_cast<int>(b);
        };
        mass("Dünya", Body::Earth);
        mass("Ay", Body::Moon);
        mass("Güneş", Body::Sun);
        const Kepler::Elements el = Station();
        {
            Entity& e = sc.CreateEntity("İstasyon");
            e.rigidBody = RigidBodyComponent{};
            e.rigidBody->mass = 4e5;
            e.rigidBody->kinematic = true;
            e.rigidBody->mutualGravity = false;
            e.celestial = CelestialBodyComponent{};
            e.celestial->body = -1;
            e.celestial->semiMajorAxis = el.a;
            e.celestial->eccentricity = el.e;
            e.celestial->inclinationDeg = el.inclinationDeg;
            e.celestial->raanDeg = el.raanDeg;
            e.celestial->argPeriapsisDeg = el.argPeriapsisDeg;
            e.celestial->meanAnomalyDeg = el.meanAnomalyDeg;
            station = e.id;
        }
        const Kepler::State s = Kepler::FromElements(Ephemeris::Info(Body::Earth).gm, el);
        double r[3], v[3];
        CelestialFrame::InertialToLocal(CelestialFrame::FrameAt(env, Epoch), s.r, s.v, r, v);
        Entity& e = sc.CreateEntity("Araç");
        e.rigidBody = RigidBodyComponent{};
        e.rigidBody->mass = 1000.0;
        e.rigidBody->useGravity = false;
        e.transform.position = Geometry::DVec3{ r[0], r[1], r[2] };
        for (int k = 0; k < 3; ++k) e.rigidBody->velocity[k] = v[k];
        craft = e.id;
        CelestialFrame::Update(sc, Epoch);
        return sc;
    }

    void Gradient()
    {
        std::printf("[1] J2 ivmesi = ek potansiyelin gradyanı\n");
        const Ephemeris::BodyInfo& earth = Ephemeris::Info(Body::Earth);
        const double pole[3] = { 0.36, 0.48, 0.8 };
        const double points[3][3] = { { 6.8e6, 1.0e6, -2.0e6 }, { 1.0e6, 2.0e6, 7.0e6 }, { -4.0e7, 1.0e7, 3.0e6 } };
        const auto potential = [&](const double* p) {
            const double r2 = p[0] * p[0] + p[1] * p[1] + p[2] * p[2], r = std::sqrt(r2);
            const double sine = (p[0] * pole[0] + p[1] * pole[1] + p[2] * pole[2]) / r;
            return -earth.gm / r * earth.j2 * earth.j2Radius * earth.j2Radius / r2 * 0.5 * (3.0 * sine * sine - 1.0);
        };
        double worst = 0.0;
        for (const auto& p : points)
        {
            double a[3], n = 0.0, d = 0.0;
            OblatenessAcceleration(earth.gm, earth.j2, earth.j2Radius, pole, p, a);
            for (int k = 0; k < 3; ++k)
            {
                double hi[3] = { p[0], p[1], p[2] }, lo[3] = { p[0], p[1], p[2] };
                const double h = 100.0;
                hi[k] += h;
                lo[k] -= h;
                const double g = (potential(hi) - potential(lo)) / (2.0 * h);
                d += (g - a[k]) * (g - a[k]);
                n += a[k] * a[k];
            }
            worst = std::max(worst, std::sqrt(d / n));
        }
        Check(worst < 1e-7, "bağıl fark (kesme hatası ~(h/r)²)", worst, 1e-7);
    }

    void Precession()
    {
        std::printf("[2] ISS düğüm kayması (420 km, 51,6°), 3 gün\n");
        const Ephemeris::BodyInfo& earth = Ephemeris::Info(Body::Earth);
        const Kepler::Elements el = Station();
        const Kepler::State k = Kepler::FromElements(earth.gm, el);
        Orbital::CartesianState s;
        std::copy(k.r, k.r + 3, s.r);
        std::copy(k.v, k.v + 3, s.v);
        Orbital::NBodyPropagator p(Body::Earth, {});
        p.SetOblateness(true);
        // Kısa süreli salınım, enlem argümanının tam turlarında örneklenerek elenir: çıkış düğümü geçişleri (z: − → +).
        std::vector<double> times, nodes;
        double prevT = 0.0, sumA = 0.0, span = 0.0;
        Orbital::CartesianState prev = s;
        const double days = 3.0;
        p.PropagateSeconds(Epoch, s, days * 86400.0, [&](double t, const Orbital::CartesianState& c) {
            const double r = std::sqrt(c.r[0] * c.r[0] + c.r[1] * c.r[1] + c.r[2] * c.r[2]);
            const double v2 = c.v[0] * c.v[0] + c.v[1] * c.v[1] + c.v[2] * c.v[2];
            sumA += (t - prevT) / (2.0 / r - v2 / earth.gm);
            span += t - prevT;
            if (prev.r[2] < 0.0 && c.r[2] >= 0.0)
            {
                // Geçiş anı: önceki durumdan Newton (z = 0)
                double dt = -prev.r[2] / prev.v[2];
                Orbital::CartesianState q = prev;
                for (int i = 0; i < 6; ++i)
                {
                    q = prev;
                    p.PropagateSeconds(Epoch, q, dt);
                    dt -= q.r[2] / q.v[2];
                }
                times.push_back(prevT + dt);
                double angle = std::atan2(q.r[1], q.r[0]);
                if (!nodes.empty()) while (angle - nodes.back() > Pi) angle -= 2.0 * Pi;
                nodes.push_back(angle);
            }
            prev = c;
            prevT = t;
            return true;
        });
        const double rate = (nodes.back() - nodes.front()) / (times.back() - times.front());
        const double analytic = NodalPrecessionRate(earth.gm, earth.j2, earth.j2Radius, sumA / span, el.e, el.inclinationDeg * Pi / 180.0);
        const double toDeg = 180.0 / Pi * 86400.0;
        std::printf("    sayısal %.4f °/gün, analitik %.4f °/gün, %zu geçiş\n", rate * toDeg, analytic * toDeg, nodes.size());
        Check(std::fabs(rate / analytic - 1.0) < 0.01, "bağıl fark", std::fabs(rate / analytic - 1.0), 0.01);
        Check(std::fabs(rate * toDeg + 5.0) < 0.1, "≈ −5 °/gün", rate * toDeg, -5.0);
    }

    // 1× fizik (h = 0,1 s) her kare gök cisimlerini günceller; kademe aynı süreyi kendi çözümüyle geçer.
    void Warp()
    {
        std::printf("[4] 24 saat: 1× fizik, çizelgeli istasyon ve hızlandırma kademeleri (Dünya + J2 + Ay + Güneş)\n");
        using Clock = std::chrono::steady_clock;
        const double duration = 86400.0;
        EntityId craft = 0, station = 0;
        Scene a = MakeScene(true, craft, station);
        PhysicsWorld pa;
        const auto t0 = Clock::now();
        for (int frame = 0; frame < 86400; ++frame)
        {
            CelestialFrame::Update(a, CelestialFrame::JulianDate(a.environment, pa.GetDiagnostics().time));
            for (int i = 0; i < 10; ++i) pa.Step(a);
        }
        CelestialFrame::Update(a, CelestialFrame::JulianDate(a.environment, duration));
        const Geometry::DVec3 reference = a.Find(craft)->transform.position, other = a.Find(station)->transform.position;
        const double ref[3] = { reference.x, reference.y, reference.z }, st[3] = { other.x, other.y, other.z };
        std::printf("    1× fizik: %.1f s gerçek\n", std::chrono::duration<double>(Clock::now() - t0).count());
        Check(Distance(ref, st) < 100.0, "serbest araç ↔ aynı yerden başlayan çizelgeli istasyon (m)", Distance(ref, st), 100.0);

        for (int level : { 6, 8 })
        {
            Scene b = MakeScene(true, craft, station);
            PhysicsWorld pb;
            TimeWarp w;
            for (int i = 0; i < level; ++i) w.Increase(b, pb);
            const auto t1 = Clock::now();
            int frames = 0;
            while (pb.GetDiagnostics().time < duration - 1e-6)
            {
                CelestialFrame::Update(b, CelestialFrame::JulianDate(b.environment, pb.GetDiagnostics().time));
                w.Advance(b, pb, std::min(1.0 / 60.0, (duration - pb.GetDiagnostics().time) / w.Rate()));
                ++frames;
            }
            const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t1).count() / frames;
            const Geometry::DVec3 q = b.Find(craft)->transform.position;
            const double x[3] = { q.x, q.y, q.z };
            Check(w.OnRails(), "kademede kaldı", w.Rate(), TimeWarp::Levels[level]);
            std::printf("    %.0f×: kare başına %.3f ms\n", w.Rate(), ms);
            Check(Distance(x, ref) < 100.0, "1× benzetimle konum farkı (m)", Distance(x, ref), 100.0);
        }
        // J2'nin önemi: aynı başlangıçtan nokta kütleli yayılım
        Scene n = MakeScene(false, craft, station);
        CelestialFrame::Update(n, CelestialFrame::JulianDate(n.environment, duration));
        const Geometry::DVec3 k = n.Find(station)->transform.position;
        const double kx[3] = { k.x, k.y, k.z };
        Check(Distance(kx, ref) > 100e3, "J2'siz Kepler yörüngesinin farkı büyüktür (m)", Distance(kx, ref), 100e3);
    }

    void Table()
    {
        std::printf("[3] Uydu çizelgesi: ara değer ↔ doğrudan yayılım, geriye ve sırasız sorgu\n");
        const Kepler::Elements el = Station();
        Orbital::NBodyPropagator p(Body::Earth, { Body::Moon, Body::Sun }, 1e-13, 1e-6);
        p.SetOblateness(true);
        const Kepler::State k = Kepler::FromElements(Ephemeris::Info(Body::Earth).gm, el);
        double worst = 0.0, worstV = 0.0;
        for (double t : { 5011.7, -7203.3, 14.9, 30000.1, 0.0 })
        {
            Orbital::CartesianState s;
            std::copy(k.r, k.r + 3, s.r);
            std::copy(k.v, k.v + 3, s.v);
            const double jd = Epoch + t / 86400.0;
            p.PropagateSeconds(Epoch, s, (jd - Epoch) * 86400.0);   // jd'nin yuvarlanmış süresi
            const Kepler::State q = Orbital::SatelliteEphemeris::State(Body::Earth, el, Epoch, jd);
            worst = std::max(worst, Distance(q.r, s.r));
            worstV = std::max(worstV, Distance(q.v, s.v));
        }
        Check(worst < 0.05, "konum (m)", worst, 0.05);
        Check(worstV < 1e-4, "hız (m/s)", worstV, 1e-4);
    }

    int Run(int, char**)
    {
        SetConsoleOutputCP(CP_UTF8);
        Gradient();
        Precession();
        Table();
        Warp();
        std::printf("\nSonuç: %s (%d hata)\n", g_fail == 0 ? "TAMAM" : "BAŞARISIZ", g_fail);
        return g_fail ? 1 : 0;
    }
}

NEBULA_TEST(j2, "J2 çekimi, ISS düğüm kayması, uydu çizelgesi, N-cisim hızlandırma kademesi", Run, false)
