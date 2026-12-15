// Kaynak: NebulaTests (pilot). Pilot yardımı: yönelim denetimi, Lambert, transfer planı
#include "TestRegistry.h"
// Pilot yardımcısı testleri: Lambert, otomatik yönelim, transfer planı.
#define NOMINMAX
#include <windows.h>
#include "Engine/Orbital/Kepler.h"
#include "Engine/Orbital/Lambert.h"
#include "Engine/Vehicle/PilotAssist.h"
#include "Engine/Vehicle/Pwpf.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Physics/Ephemeris.h"
#include <cmath>
#include <cstdio>
#include <string>

namespace
{
using namespace Nebula;
static int g_fail = 0;
static void Check(bool ok, const char* what, double got = 0, double lim = 0)
{ std::printf("  %s: %s  (%.4g, sınır %.4g)\n", ok ? "tamam" : "HATA", what, got, lim); if (!ok) ++g_fail; }
static double Len(const double* a) { return std::sqrt(a[0]*a[0]+a[1]*a[1]+a[2]*a[2]); }
static const double R = 1737400.0, Epoch = 2461523.5, Lat = -67.0, Lon = -44.5;

int Run(int, char**)
{
    setvbuf(stdout, nullptr, _IONBF, 0); SetConsoleOutputCP(CP_UTF8);
    const double mu = Ephemeris::Info(Ephemeris::Body::Moon).gm;
    std::printf("[1] Lambert (Curtis Alg. 5.2): Kepler yayılımının uçlarından başlangıç hızı geri bulunur\n");
    {
        double worst = 0.0; int solved = 0, total = 0;
        for (double e : { 0.0, 0.2, 0.6 })
            for (double frac : { 0.1, 0.3, 0.45, 0.55, 0.7, 0.9 })
            {
                Kepler::Elements el; el.a = (R + 100e3) / (1 - e); el.e = e; el.inclinationDeg = 40; el.raanDeg = 30; el.argPeriapsisDeg = 60; el.meanAnomalyDeg = 5;
                const Kepler::State s = Kepler::FromElements(mu, el);
                const double T = 2 * 3.14159265358979 * std::sqrt(el.a * el.a * el.a / mu);
                Kepler::State s2; Kepler::Propagate(mu, s, frac * T, s2);
                double h[3] = { s.r[1]*s.v[2]-s.r[2]*s.v[1], s.r[2]*s.v[0]-s.r[0]*s.v[2], s.r[0]*s.v[1]-s.r[1]*s.v[0] };
                double v1[3], v2[3]; ++total;
                if (!Lambert::Solve(mu, s.r, s2.r, frac * T, h, v1, v2)) { std::printf("    çözülemedi: e %.1f, %.2f T\n", e, frac); continue; }
                ++solved;
                double d1[3], d2[3]; for (int k=0;k<3;++k) { d1[k] = v1[k]-s.v[k]; d2[k] = v2[k]-s2.v[k]; }
                worst = std::max({ worst, Len(d1), Len(d2) });
            }
        std::printf("    %d/%d çözüldü (180°'ye yakın aktarımlar reddedilebilir)\n", solved, total);
        Check(solved == total, "çözülen durum sayısı", solved, total);
        Check(worst < 1e-6, "uç hızlarının en büyük hatası (m/s)", worst, 1e-6);
    }

    std::printf("[2] Otomatik yönelim (Wie §7.3, hız sınırlı öz-eksen dönüşü): Ay modülü eylemsizliği, 150° hata\n");
    {
        const double m = 2600, Ixx = m * (3*1.5*1.5 + 9) / 12, Iyy = m * 1.5*1.5/2, T = 2 * 445 * 1.6;
        double q[4] = { 1, 0, 0, 0 }; double w[3] = { 0.05, -0.03, 0.02 };
        const double I[3] = { Ixx, Iyy, Ixx };
        const double target[3] = { std::sin(150 * 3.14159265358979 / 180), std::cos(150 * 3.14159265358979 / 180), 0.0 };
        double angle = 0, t = 0, settled = -1;
        const double h = 1.0 / 240.0;
        for (int i = 0; i < 240 * 60; ++i, t += h)
        {
            const double x=q[1], y=q[2], z=q[3], s=q[0];
            const double Rm[9] = { 1-2*(y*y+z*z), 2*(x*y-s*z), 2*(x*z+s*y), 2*(x*y+s*z), 1-2*(x*x+z*z), 2*(y*z-s*x), 2*(x*z-s*y), 2*(y*z+s*x), 1-2*(x*x+y*y) };
            AttitudeControlInput in;
            for (int k=0;k<9;++k) in.bodyToWorld[k] = Rm[k];
            for (int k=0;k<3;++k) { in.omega[k] = w[k]; in.inertia[k] = I[k]; in.maxTorque[k] = T; in.direction[k] = target[k]; }
            in.axis[0] = 0; in.axis[1] = 1; in.axis[2] = 0; in.hasDirection = true;
            double u[3]; AttitudeControl(in, u);
            const double L[3] = { I[0]*w[0], I[1]*w[1], I[2]*w[2] };
            const double g[3] = { w[1]*L[2]-w[2]*L[1], w[2]*L[0]-w[0]*L[2], w[0]*L[1]-w[1]*L[0] };
            for (int k=0;k<3;++k) w[k] += h * (u[k]*T - g[k]) / I[k];
            const double a = std::sqrt(w[0]*w[0]+w[1]*w[1]+w[2]*w[2]) * h;
            if (a > 0) { const double sn = std::sin(a/2)/(a/h); const double dq[4] = { std::cos(a/2), w[0]*sn, w[1]*sn, w[2]*sn };
                const double n0 = q[0]*dq[0]-q[1]*dq[1]-q[2]*dq[2]-q[3]*dq[3], n1 = q[0]*dq[1]+q[1]*dq[0]+q[2]*dq[3]-q[3]*dq[2],
                    n2 = q[0]*dq[2]-q[1]*dq[3]+q[2]*dq[0]+q[3]*dq[1], n3 = q[0]*dq[3]+q[1]*dq[2]-q[2]*dq[1]+q[3]*dq[0];
                const double n = std::sqrt(n0*n0+n1*n1+n2*n2+n3*n3); q[0]=n0/n; q[1]=n1/n; q[2]=n2/n; q[3]=n3/n; }
            const double ay[3] = { Rm[1], Rm[4], Rm[7] };
            angle = std::acos(std::fmax(-1.0, std::fmin(1.0, ay[0]*target[0]+ay[1]*target[1]+ay[2]*target[2]))) * 180 / 3.14159265358979;
            if (settled < 0 && angle < 1.0 && Len(w) < 0.005) settled = t;
            if (settled >= 0 && angle > 1.0) settled = -1;
        }
        std::printf("    oturma süresi %.1f s, 60 s sonra hata %.3f°, |ω| %.2e rad/s\n", settled, angle, Len(w));
        Check(settled > 0 && settled < 30, "150° dönüş 30 s içinde 1°'ye oturur ve kalır", settled, 30);
        Check(angle < 0.2, "kalıcı hata (°)", angle, 0.2);
    }

    std::printf("[2b] Üç eksenli yönelim tutma + RCS darbe modülasyonu (PWPF, Wie §7.3): 120° hata (yuvarlanma dahil)\n");
    {
        // Hedef: (1, 1, 1)/√3 ekseni çevresinde 120° (x→y→z döngüsü). Tork açık/kapalı: u PWPF'den, kare adımı 1/60 s.
        const double m = 2600, Ixx = m * (3*1.5*1.5 + 9) / 12, Iyy = m * 1.5*1.5/2, T = 2 * 445 * 1.6;
        const double I[3] = { Ixx, Iyy, Ixx };
        const double F[9] = { 0, 0, 1, 1, 0, 0, 0, 1, 0 };
        double q[4] = { 1, 0, 0, 0 }; double w[3] = { 0.02, 0.0, -0.01 };
        Pwpf::State pw[3];
        const Pwpf::Settings ps;
        const double h = 1.0 / 60.0;
        double err = 180, worstLate = 0, pulses = 0, t = 0;
        int last[3] = { 0, 0, 0 };
        for (int i = 0; i < 60 * 120; ++i, t += h)
        {
            const double x=q[1], y=q[2], z=q[3], s=q[0];
            const double Rm[9] = { 1-2*(y*y+z*z), 2*(x*y-s*z), 2*(x*z+s*y), 2*(x*y+s*z), 1-2*(x*x+z*z), 2*(y*z-s*x), 2*(x*z-s*y), 2*(y*z+s*x), 1-2*(x*x+y*y) };
            AttitudeControlInput in;
            for (int k=0;k<9;++k) { in.bodyToWorld[k] = Rm[k]; in.reference[k] = F[k]; }
            for (int k=0;k<3;++k) { in.omega[k] = w[k]; in.inertia[k] = I[k]; in.maxTorque[k] = T; }
            in.hasReference = true;
            double u[3]; AttitudeControl(in, u);
            int on[3];
            for (int k=0;k<3;++k) { on[k] = Pwpf::Step(ps, pw[k], u[k], h); if (t > 60 && on[k] != 0 && last[k] == 0) pulses += 1; last[k] = on[k]; }
            const double L[3] = { I[0]*w[0], I[1]*w[1], I[2]*w[2] };
            const double g[3] = { w[1]*L[2]-w[2]*L[1], w[2]*L[0]-w[0]*L[2], w[0]*L[1]-w[1]*L[0] };
            for (int k=0;k<3;++k) w[k] += h * (on[k]*T - g[k]) / I[k];
            const double a = std::sqrt(w[0]*w[0]+w[1]*w[1]+w[2]*w[2]) * h;
            if (a > 0) { const double sn = std::sin(a/2)/(a/h); const double dq[4] = { std::cos(a/2), w[0]*sn, w[1]*sn, w[2]*sn };
                const double n0 = q[0]*dq[0]-q[1]*dq[1]-q[2]*dq[2]-q[3]*dq[3], n1 = q[0]*dq[1]+q[1]*dq[0]+q[2]*dq[3]-q[3]*dq[2],
                    n2 = q[0]*dq[2]-q[1]*dq[3]+q[2]*dq[0]+q[3]*dq[1], n3 = q[0]*dq[3]+q[1]*dq[2]-q[2]*dq[1]+q[3]*dq[0];
                const double n = std::sqrt(n0*n0+n1*n1+n2*n2+n3*n3); q[0]=n0/n; q[1]=n1/n; q[2]=n2/n; q[3]=n3/n; }
            // Hata açısı: iz(Rᵀ F) = 1 + 2 cos θ
            double tr = 0; for (int r=0;r<3;++r) for (int k=0;k<3;++k) tr += Rm[k*3+r] * F[k*3+r];
            err = std::acos(std::fmax(-1.0, std::fmin(1.0, (tr - 1) * 0.5))) * 180 / 3.14159265358979;
            if (t > 60) worstLate = std::max(worstLate, err);
        }
        std::printf("    120 s sonra hata %.3f°, son 60 s en büyük hata %.3f°, son 60 s darbe sayısı %.0f\n", err, worstLate, pulses);
        Check(worstLate < 2.0, "sınır döngüsü: tutulan yönelimden sapma (°)", worstLate, 2.0);
        Check(pulses < 60, "sınır döngüsünde seyrek darbe (60 s)", pulses, 60);
    }

    std::printf("[3] Transfer planı: Orion 100 km'de, araç 5 km geride; plan Δv'si anlık uygulanır, fizik varışa dek\n");
    {
        Scene sc;
        Entity& moon = sc.CreateEntity("Ay");
        moon.transform.position = Geometry::DVec3{ 0.0, -R, 0.0 };
        moon.rigidBody = RigidBodyComponent{}; moon.rigidBody->mass = mu / Scene::GravitationalConstant; moon.rigidBody->kinematic = true; moon.rigidBody->useGravity = false;
        moon.collider = ColliderComponent{}; moon.collider->radius = float(R);
        SceneEnvironment& env = sc.environment;
        env.gravity[0] = env.gravity[1] = env.gravity[2] = 0; env.mutualGravity = true; env.gravityFrame = "Ay";
        env.fixedTimeStep = 1.0 / 60.0; env.celestialFrame = true; env.epochJd = Epoch; env.siteLatitudeDeg = Lat; env.siteLongitudeDeg = Lon;
        CelestialFrame::Update(sc, Epoch);
        const double* w = env.frameOmega;
        auto place = [&](Entity& e, double phase) {
            const double r = R + 100e3, vc = std::sqrt(mu / r);
            const double rv[3] = { 0.0, r * std::cos(phase), r * std::sin(phase) };   // −Z'ye doğru gidiş: phase < 0 ileride
            const double vv[3] = { 0.0, vc * std::sin(phase), -vc * std::cos(phase) };
            double wr[3] = { w[1]*rv[2]-w[2]*rv[1], w[2]*rv[0]-w[0]*rv[2], w[0]*rv[1]-w[1]*rv[0] };
            e.transform.position = Geometry::DVec3{ rv[0], rv[1] - R, rv[2] };
            e.rigidBody = RigidBodyComponent{}; e.rigidBody->mass = 1000; e.rigidBody->useGravity = false;
            for (int k=0;k<3;++k) e.rigidBody->velocity[k] = vv[k] - wr[k];
        };
        // CreateEntity önceki başvuruları geçersiz kılabilir (vektör yeniden ayrılır): kimlik hemen kopyalanır.
        EntityId orionId = InvalidEntity;
        {
            Entity& orion = sc.CreateEntity("Orion"); place(orion, 0.0); orion.marker = MarkerComponent{}; orion.marker->label = "Orion";
            orionId = orion.id;
        }
        Entity& craft = sc.CreateEntity("Araç"); place(craft, 5000.0 / (R + 100e3));
        const EntityId craftId = craft.id;
        PilotAssist pilot; pilot.vehicle = craftId;
        PhysicsWorld world;
        pilot.Update(sc, 0.0);
        pilot.CycleTarget(sc, 1);
        Check(pilot.target == orionId, "Tab: en yakın işaretli nesne (Orion) seçildi");
        pilot.Update(sc, 0.0);
        std::printf("    uzaklık %.1f m\n", pilot.Relative().distance);
        const bool ok = pilot.MakePlan(sc, 0.0);
        Check(ok, ("plan kuruldu " + pilot.Notice()).c_str());
        if (ok)
        {
            const TransferPlan p = pilot.Plan();
            const double dv = Len(p.dv), tof = p.arrivalTime;
            std::printf("    Δv1 %.3f m/s, uçuş %.0f s, varışta Δv %.3f m/s, rota %zu nokta\n", dv, tof, Len(p.arrivalDv), p.route.size());
            // Rota tüneli (RouteTube): itkiden önce sapma yolu tünelden çıkar; araç yolun başındadır.
            size_t insideBefore = 0;
            for (uint8_t f : p.predictedInside) insideBefore += f;
            std::printf("    tünel yarı genişliği %.1f m, itkisiz öngörünün %zu / %zu noktası içeride, araç sapması %.3f m\n",
                p.tubeHalfWidth, insideBefore, p.predictedInside.size(), p.vehicleOffset.distance);
            Check(p.frames.size() == p.route.size() && p.vehicleOffset.valid && p.vehicleOffset.distance < 1e-3, "araç tünel ekseninin başında (m)", p.vehicleOffset.distance, 1e-3);
            // İtkisiz yolun varıştaki sapması, Δv'siz kalınırsa hedefin ıskalanacağı uzaklıktır: sıfırdan büyük olmalı
            // ve yolun başından sonuna büyümeli (tünelin dışına çıkıp çıkmaması Δv'nin büyüklüğüne bağlıdır).
            const double endMiss = p.predicted.empty() ? 0.0 : RouteTube::Project(p.frames, p.predicted.back()).distance;
            std::printf("    itkisiz kalınırsa varışta tünel ekseninden sapma %.1f m\n", endMiss);
            Check(endMiss > 10.0 * p.vehicleOffset.distance + 1.0, "itkisiz sapma yolu tünel ekseninden ayrılır (m)", endMiss, 1.0);
            Entity* c = sc.Find(craftId);
            for (int k=0;k<3;++k) c->rigidBody->velocity[k] += p.dv[k];
            pilot.Update(sc, 0.0);
            {
                const TransferPlan& q = pilot.Plan();
                size_t in = 0;
                double worst = 0.0;
                for (uint8_t f : q.predictedInside) in += f;
                for (const Geometry::DVec3& x : q.predicted) worst = std::max(worst, RouteTube::Project(q.frames, x).distance);
                std::printf("    itkiden sonra: %zu / %zu nokta içeride, en büyük sapma %.4f m\n", in, q.predictedInside.size(), worst);
                Check(in == q.predictedInside.size() && worst < 1.0, "Δv uygulanınca sapma yolu tünelle çakışır (m)", worst, 1.0);
            }
            const int steps = int(tof * 60.0);
            double minDist = 1e30, tMin = 0, atArrival = 0.0;
            for (int i = 0; i < steps + 600; ++i)
            {
                if (i % 60 == 0) CelestialFrame::Update(sc, CelestialFrame::JulianDate(env, world.GetDiagnostics().time));
                if (i == steps / 4)
                {
                    pilot.Update(sc, world.GetDiagnostics().time);
                    const TransferPlan& q = pilot.Plan();
                    std::printf("    yolun dörtte birinde (fizik): tünel sapması %.3f m (radyal %.3f, yanal %.3f)\n", q.vehicleOffset.distance, q.vehicleOffset.u, q.vehicleOffset.v);
                    Check(RouteTube::Inside(q.vehicleOffset, q.tubeHalfWidth) && q.vehicleOffset.distance < 5.0, "fizikle uçan araç tünelin içinde (m)", q.vehicleOffset.distance, 5.0);
                }
                world.Step(sc);
                const Entity* a = sc.Find(craftId); const Entity* b = sc.Find(orionId);
                const double d[3] = { a->transform.position.x-b->transform.position.x, a->transform.position.y-b->transform.position.y, a->transform.position.z-b->transform.position.z };
                if (Len(d) < minDist) { minDist = Len(d); tMin = world.GetDiagnostics().time; }
                if (i == steps) atArrival = Len(d);
            }
            // Giriş noktası hedefin bekleme uzaklığı kadar gerisidir (aynı yörüngede, RendezvousSettings::holdDistance).
            const double hold = pilot.RendezvousConfig().holdDistance;
            std::printf("    varışta hedefe %.2f m (giriş noktası %.0f m geride), en yakın %.2f m, t = %.0f s (plan varışı %.0f s)\n",
                atArrival, hold, minDist, tMin, tof);
            Check(std::fabs(atArrival - hold) < 50.0, "varışta araç giriş noktasında: hedefin bekleme uzaklığı kadar gerisi (m)",
                std::fabs(atArrival - hold), 50);
        }
    }
    std::printf("[4] Araç sınırları, hedef yörünge tüneli ve tünel puanı\n");
    {
        Scene sc;
        Entity& moon = sc.CreateEntity("Ay");
        moon.transform.position = Geometry::DVec3{ 0.0, -R, 0.0 };
        moon.rigidBody = RigidBodyComponent{}; moon.rigidBody->mass = mu / Scene::GravitationalConstant; moon.rigidBody->kinematic = true; moon.rigidBody->useGravity = false;
        moon.collider = ColliderComponent{}; moon.collider->radius = float(R);
        SceneEnvironment& env = sc.environment;
        env.gravity[0] = env.gravity[1] = env.gravity[2] = 0; env.mutualGravity = true; env.gravityFrame = "Ay";
        env.fixedTimeStep = 1.0 / 60.0; env.celestialFrame = true; env.epochJd = Epoch; env.siteLatitudeDeg = Lat; env.siteLongitudeDeg = Lon;
        CelestialFrame::Update(sc, Epoch);
        const double* w = env.frameOmega;
        auto place = [&](Entity& e, double phase, double altitude) {
            const double r = R + altitude, vc = std::sqrt(mu / r);
            const double rv[3] = { 0.0, r * std::cos(phase), r * std::sin(phase) };
            const double vv[3] = { 0.0, vc * std::sin(phase), -vc * std::cos(phase) };
            double wr[3] = { w[1]*rv[2]-w[2]*rv[1], w[2]*rv[0]-w[0]*rv[2], w[0]*rv[1]-w[1]*rv[0] };
            e.transform.position = Geometry::DVec3{ rv[0], rv[1] - R, rv[2] };
            e.rigidBody = RigidBodyComponent{}; e.rigidBody->mass = 1000; e.rigidBody->useGravity = false;
            for (int k=0;k<3;++k) e.rigidBody->velocity[k] = vv[k] - wr[k];
        };
        Entity& orion = sc.CreateEntity("Orion"); place(orion, 0.0, 100e3); orion.marker = MarkerComponent{};
        // Araç 20 km alçakta ve 60 km geride: evreleme gerekir.
        const EntityId orionId = orion.id;   // CreateEntity sonrası başvurular geçersizleşebilir: kimlikler saklanır
        Entity& craft = sc.CreateEntity("Araç"); place(craft, 60000.0 / (R + 100e3), 80e3);
        PilotAssist pilot; pilot.vehicle = craft.id;
        pilot.Update(sc, 0.0);
        pilot.target = orionId;
        pilot.Update(sc, 0.0);
        const OrbitTunnel::Tunnel& ot = pilot.TargetOrbit();
        Check(ot.valid && std::fabs(ot.a - (R + 100e3)) < 1.0, "hedef yörünge tüneli kuruldu (a = R + 100 km)", ot.valid ? ot.a - R : 0.0, 100e3);
        // Sınırsız plan Δv'si; sonra bütçe bunun yarısı: plan reddedilmeli.
        Check(pilot.MakePlan(sc, 0.0), "sınırsız plan");
        const double free = Len(pilot.Plan().dv) + Len(pilot.Plan().arrivalDv);
        pilot.limits.rcsAccel = 0.6; pilot.limits.mainAccel = 2.5; pilot.limits.maxRate = 0.35;
        pilot.limits.deltaV = 0.5 * free;
        Check(!pilot.MakePlan(sc, 0.0), ("bütçe yetmezse plan yok: " + pilot.Notice()).c_str(), free, 0.5 * free);
        pilot.limits.deltaV = 500.0;
        const bool ok = pilot.MakePlan(sc, 0.0);
        Check(ok, "sınırlar içinde plan");
        if (ok)
        {
            const TransferPlan& p = pilot.Plan();
            const double total = Len(p.dv) + Len(p.arrivalDv), tof = p.arrivalTime - p.departureTime;
            std::printf("    Δv %.2f + %.2f m/s, %s, kalkış %.1f s sonra, itki %.1f s, uçuş %.0f s\n", Len(p.dv), Len(p.arrivalDv),
                p.mainEngine ? "ana motor" : "RCS", p.departureTime, p.burnSeconds, tof);
            Check(total <= 0.9 * 500.0, "toplam Δv bütçenin %90'ı içinde", total, 450);
            const double accel = p.mainEngine ? 2.5 : 0.6;
            Check(std::fabs(p.burnSeconds - Len(p.dv) / accel) < 0.05 * p.burnSeconds + 0.1 && p.burnSeconds <= 0.1 * tof,
                "itki süresi = Δv / ivme ve uçuşun onda birinden kısa (s)", p.burnSeconds, 0.1 * tof);
            Check(p.departureTime >= 0.5 * p.burnSeconds, "kalkış en erken itkinin yarı süresi sonra (dönme ve hazırlık)", p.departureTime, 0.5 * p.burnSeconds);
        }
        // Puan: Orion'un yörüngesinde 3 km geride uçan ikinci araç tünelin içinde (sapma ~0) → puan ≈ süre.
        Entity& follower = sc.CreateEntity("İzleyici"); place(follower, 3000.0 / (R + 100e3), 100e3);
        PilotAssist q; q.vehicle = follower.id;
        q.Update(sc, 0.0);
        q.target = orionId;
        PhysicsWorld world;
        for (int i = 0; i <= 1800; ++i)
        {
            if (i % 60 == 0) CelestialFrame::Update(sc, CelestialFrame::JulianDate(env, world.GetDiagnostics().time));
            if (i % 30 == 0) q.Update(sc, world.GetDiagnostics().time);
            world.Step(sc);
        }
        const TunnelScore& sc2 = q.Score();
        std::printf("    izleyici: %.1f s ölçüldü, %.1f s içeride, puan %.2f, sapma %.3f m\n", sc2.seconds, sc2.insideSeconds, sc2.points, sc2.offset);
        Check(sc2.tunnel == 2 && sc2.inside && std::fabs(sc2.points - 30.0) < 0.05, "yörünge tünelinde kusursuz geçiş: puan = süre", sc2.points, 30.0);
    }

    std::printf("\nSonuç: %s (%d hata)\n", g_fail == 0 ? "TAMAM" : "BAŞARISIZ", g_fail);
    return g_fail ? 1 : 0;
}
}

NEBULA_TEST(pilot, "Pilot yardımı: yönelim denetimi, Lambert, transfer planı", Run, false)
