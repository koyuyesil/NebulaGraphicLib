// Kaynak: NebulaTests (warp). Zaman hızlandırma: fiziksel ve Kepler rayı, yamalı konikler
#include "TestRegistry.h"
// Aşama 4b: TimeWarp testleri.
#define NOMINMAX
#include <windows.h>
#include "Engine/Physics/TimeWarp.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Physics/Ephemeris.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace
{
using namespace Nebula;
static int g_fail = 0;
static void Check(bool ok, const char* what, double got = 0, double lim = 0)
{ std::printf("  %s: %s  (%.4g, sınır %.4g)\n", ok ? "tamam" : "HATA", what, got, lim); if (!ok) ++g_fail; }
static const double R = 1737400.0, Epoch = 2461523.5, Lat = -67.0, Lon = -44.5;

// Ay (kinematik, kütleli, küre çarpıştırıcı) + araç; gök çerçevesi açık (yalnız Ay: gelgit yok).
static Scene MakeScene(double altitude, double speedFactor, EntityId* craftId, bool landed = false)
{
    Scene sc;
    const double gm = Ephemeris::Info(Ephemeris::Body::Moon).gm;
    Entity& moon = sc.CreateEntity("Ay");
    moon.transform.position = Geometry::DVec3{ 0.0, -R, 0.0 };
    moon.rigidBody = RigidBodyComponent{}; moon.rigidBody->mass = gm / Scene::GravitationalConstant;
    moon.rigidBody->kinematic = true; moon.rigidBody->useGravity = false;
    moon.collider = ColliderComponent{}; moon.collider->radius = float(R);
    Entity& craft = sc.CreateEntity("Araç");
    craft.rigidBody = RigidBodyComponent{}; craft.rigidBody->mass = 1000; craft.rigidBody->useGravity = false;
    craft.collider = ColliderComponent{}; craft.collider->radius = 1.0f;
    SceneEnvironment& env = sc.environment;
    env.gravity[0] = env.gravity[1] = env.gravity[2] = 0; env.mutualGravity = true; env.gravityFrame = "Ay";
    env.fixedTimeStep = 1.0 / 240.0; env.celestialFrame = true; env.epochJd = Epoch; env.siteLatitudeDeg = Lat; env.siteLongitudeDeg = Lon;
    double w[3], wd[3];
    CelestialFrame::MoonSiteRotation(Epoch, Lat, Lon, w, wd);
    if (landed)
    {
        craft.transform.position = Geometry::DVec3{ 0.0, 1.0, 0.0 };
    }
    else
    {
        const double r = R + altitude; const double vc = std::sqrt(gm / r) * speedFactor;
        const double rv[3] = { 0.0, r, 0.0 };
        const double wr[3] = { w[1]*rv[2]-w[2]*rv[1], w[2]*rv[0]-w[0]*rv[2], w[0]*rv[1]-w[1]*rv[0] };
        craft.transform.position = Geometry::DVec3{ 0.0, altitude, 0.0 };
        craft.rigidBody->velocity[0] = -wr[0]; craft.rigidBody->velocity[1] = -wr[1]; craft.rigidBody->velocity[2] = -vc - wr[2];
    }
    *craftId = craft.id;
    CelestialFrame::Update(sc, Epoch);
    return sc;
}

static double Dist(const Entity* a, const Entity* b)
{
    const double d[3] = { a->transform.position.x - b->transform.position.x, a->transform.position.y - b->transform.position.y, a->transform.position.z - b->transform.position.z };
    return std::sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);
}

int Run(int, char**)
{
    setvbuf(stdout, nullptr, _IONBF, 0); SetConsoleOutputCP(CP_UTF8);
    std::printf("[1] Ray (Kepler, dönen çerçeve dönüşümüyle) − fiziksel integrasyon: 100 km yörünge, 2 saat\n");
    {
        EntityId id; Scene a = MakeScene(100e3, 1.0, &id); Scene b = a;
        PhysicsWorld pa, pb; TimeWarp wa;
        pa.Step(a);   // temas/gövde durumunu kur
        pb.Step(b);
        for (int i = 0; i < 6; ++i) wa.Increase(a, pa);
        Check(wa.OnRails() && wa.Rate() == 1000.0, "ray kademesine geçildi (1000×)", wa.Rate(), 1000);
        const double t0 = pa.GetDiagnostics().time;
        while (pa.GetDiagnostics().time - t0 < 7200.0 - 1e-9)
        {
            CelestialFrame::Update(a, CelestialFrame::JulianDate(a.environment, pa.GetDiagnostics().time));
            wa.Advance(a, pa, std::min(0.1, (7200.0 - (pa.GetDiagnostics().time - t0)) / 1000.0));
        }
        const int steps = int(std::llround(7200.0 * 240.0));
        for (int i = 0; i < steps; ++i)
        {
            if (i % 2400 == 0) CelestialFrame::Update(b, CelestialFrame::JulianDate(b.environment, pb.GetDiagnostics().time));
            pb.Step(b);
        }
        const Entity* ca = a.Find(id); const Entity* cb = b.Find(id);
        std::printf("    saat: ray %.6f s, fizik %.6f s\n", pa.GetDiagnostics().time, pb.GetDiagnostics().time);
        Check(Dist(ca, cb) <= 1.0, "konum farkı (m)", Dist(ca, cb), 1.0);
        double dv = 0; for (int k=0;k<3;++k) dv += std::pow(ca->rigidBody->velocity[k]-cb->rigidBody->velocity[k], 2);
        Check(std::sqrt(dv) <= 1e-3, "hız farkı (m/s)", std::sqrt(dv), 1e-3);
    }

    std::printf("[2] Fiziksel kademe 100×: aynı adım sayısında 1× ile bit bit aynı\n");
    {
        EntityId id; Scene a = MakeScene(100e3, 1.0, &id); Scene b = a;
        PhysicsWorld pa, pb; TimeWarp wa; wa.wallBudget = 0.0;
        for (int i = 0; i < 5; ++i) wa.Increase(a, pa);
        Check(!wa.OnRails() && wa.Rate() == 100.0, "fiziksel 100×", wa.Rate(), 100);
        int stepsA = 0;
        for (int f = 0; f < 60; ++f) stepsA += wa.Advance(a, pa, 1.0 / 60.0);
        for (int i = 0; i < stepsA; ++i) pb.Step(b);
        const Entity* ca = a.Find(id); const Entity* cb = b.Find(id);
        std::printf("    %d adım (%.2f s benzetim)\n", stepsA, pa.GetDiagnostics().time);
        Check(stepsA == 24000 && ca->transform.position.x == cb->transform.position.x && ca->transform.position.y == cb->transform.position.y &&
            ca->transform.position.z == cb->transform.position.z, "60 kare × 1/60 s × 100 = 100 s = 24000 adım; konumlar bit bit aynı", stepsA, 24000);
    }

    std::printf("[3] Ray kademesine giriş/çıkış kuralları\n");
    {
        std::string why;
        EntityId id; Scene s = MakeScene(5e3, 1.0, &id); PhysicsWorld p; TimeWarp w; p.Step(s);
        { const bool r1 = w.RailsAllowed(s, p, &why); Check(!r1, ("5 km yörünge reddedilir (yeriberi < 10 km): " + why).c_str()); }
        Scene s2 = MakeScene(100e3, 1.4, &id); p.Reset(); p.Step(s2);
        { why.clear(); const bool r2 = w.RailsAllowed(s2, p, &why); Check(r2, ("etki alanını aşan yörünge kabul edilir (yamalı konik; çekici yoksa merkez) " + why).c_str()); }
        Scene s3 = MakeScene(100e3, 1.0, &id); PhysicsWorld p3; TimeWarp w3; p3.Step(s3);
        s3.Find(id)->rigidBody->externalForce[2] = 100.0;
        for (int i = 0; i < 8; ++i) w3.Increase(s3, p3);
        Check(w3.Rate() == 100.0 && !w3.Notice().empty(), ("itkide en çok fiziksel 100×: " + w3.Notice()).c_str(), w3.Rate(), 100);
        s3.Find(id)->rigidBody->externalForce[2] = 0.0;
        w3.Increase(s3, p3);
        Check(w3.OnRails(), "itki kesilince ray kademesine geçilir");
        s3.Find(id)->rigidBody->externalForce[2] = 100.0;
        w3.Advance(s3, p3, 1.0 / 60.0);
        Check(!w3.OnRails() && w3.Rate() == 100.0, ("rayda itki: fiziksel 100×'e iner: " + w3.Notice()).c_str(), w3.Rate(), 100);
    }

    std::printf("[4] Yüzeyde duran araç ray kademesinde yerinde kalır\n");
    {
        EntityId id; Scene s = MakeScene(0, 0, &id, true);
        s.Find(id)->rigidBody->useGravity = false;
        PhysicsWorld p; TimeWarp w;
        for (int i = 0; i < 2400; ++i)
        {
            if (i % 240 == 0) CelestialFrame::Update(s, CelestialFrame::JulianDate(s.environment, p.GetDiagnostics().time));
            p.Step(s);
        }
        const Geometry::DVec3 before = s.Find(id)->transform.position;
        std::printf("    duruyor: %s, |v| = %.3g m/s, y = %.6f m\n", p.IsResting(id) ? "evet" : "hayır",
            std::sqrt(std::pow(s.Find(id)->rigidBody->velocity[0],2)+std::pow(s.Find(id)->rigidBody->velocity[1],2)+std::pow(s.Find(id)->rigidBody->velocity[2],2)), before.y);
        for (int i = 0; i < 8; ++i) w.Increase(s, p);
        Check(w.OnRails(), ("yüzeydeki araçla ray kademesi açılır" + (w.Notice().empty() ? std::string() : ": " + w.Notice())).c_str(), w.Rate(), 100000);
        for (int f = 0; f < 10; ++f) w.Advance(s, p, 0.1);
        const Geometry::DVec3 after = s.Find(id)->transform.position;
        const double move = std::sqrt(std::pow(after.x-before.x,2)+std::pow(after.y-before.y,2)+std::pow(after.z-before.z,2));
        std::printf("    rayda %.0f s geçti\n", p.GetDiagnostics().time);
        Check(move == 0.0, "konum değişmedi (m)", move, 0);
    }
    std::printf("\nSonuç: %s (%d hata)\n", g_fail == 0 ? "TAMAM" : "BAŞARISIZ", g_fail);
    return g_fail ? 1 : 0;
}
}

NEBULA_TEST(warp, "Zaman hızlandırma: fiziksel ve Kepler rayı, yamalı konikler", Run, false)
