// Kaynak: NebulaTests (frame). Gök çerçevesi: efemeris, dönme, gelgit, dönen çerçeve
#include "TestRegistry.h"
// Aşama 4 testleri: Kepler rayı, dönen çerçeve fiziği, gök çerçevesi, Ay yörüngesi efemerise karşı.
#include "Engine/Orbital/Kepler.h"
#include "Engine/Physics/NBodyGravity.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Physics/Ephemeris.h"
#include "Engine/Math/CelestialMath.h"
#include "Engine/Scene/SceneSerializer.h"
#define NOMINMAX
#include <windows.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <vector>

namespace
{
using namespace Nebula;
static int g_fail = 0;
static void Check(bool ok, const char* what, double got = 0, double lim = 0)
{ std::printf("  %s: %s  (%.4g, sınır %.4g)\n", ok ? "tamam" : "HATA", what, got, lim); if (!ok) ++g_fail; }
static double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static double Len(const double* a) { return std::sqrt(a[0]*a[0]+a[1]*a[1]+a[2]*a[2]); }
static void RotateAbout(const double axis[3], double ang, const double v[3], double o[3])
{ // Rodrigues
    const double c = std::cos(ang), s = std::sin(ang); const double d = axis[0]*v[0]+axis[1]*v[1]+axis[2]*v[2];
    const double x[3] = { axis[1]*v[2]-axis[2]*v[1], axis[2]*v[0]-axis[0]*v[2], axis[0]*v[1]-axis[1]*v[0] };
    for (int k=0;k<3;++k) o[k] = v[k]*c + x[k]*s + axis[k]*d*(1-c);
}

int Run(int, char**)
{
    setvbuf(stdout, nullptr, _IONBF, 0); SetConsoleOutputCP(CP_UTF8);
    const double GMm = Ephemeris::Info(Ephemeris::Body::Moon).gm, R = 1737400.0;

    std::printf("[1] Kepler (evrensel değişkenler) ve fiziksel integrasyon: 2 saat, itkisiz, h = 1/240 s\n");
    for (double e : { 0.0, 0.3 })
    {
        Kepler::Elements el; el.a = (R + 100e3) / (1 - e); el.e = e; el.inclinationDeg = 33; el.raanDeg = 40; el.argPeriapsisDeg = 70; el.meanAnomalyDeg = 10;
        const Kepler::State s0 = Kepler::FromElements(GMm, el);
        Kepler::State rails; Kepler::Propagate(GMm, s0, 7200.0, rails);
        // Fiziksel kademe: hız-Verlet, sabit adım (BuildMassiveTable ile Ay + kütlesiz araç)
        PointMass b[2] = { { { 0, 0, 0 }, GMm }, { { s0.r[0], s0.r[1], s0.r[2] }, 0.0 } };
        double vel[6] = { 0, 0, 0, s0.v[0], s0.v[1], s0.v[2] };
        CpuGravity cpu; std::vector<PointMass> table;
        const uint32_t steps = 7200 * 240;
        // tablo büyük olmasın diye 1 saniyelik parçalarla
        double t0 = Now();
        PointMass cur[2] = { b[0], b[1] };
        for (int sec = 0; sec < 7200; ++sec)
        {
            BuildMassiveTable(cur, vel, 2, 1.0 / 240.0, 240, cpu, table);
            cur[0] = table[240 * 2]; cur[1] = table[240 * 2 + 1];
        }
        (void)steps;
        double d[3]; for (int k=0;k<3;++k) d[k] = cur[1].x[k] - rails.r[k];
        char what[128]; std::snprintf(what, sizeof what, "e = %.1f: Kepler rayı − fiziksel integrasyon, 2 saat sonra (m)", e);
        Check(Len(d) <= 1.0, what, Len(d), 1.0);
        // Geri yayılım başa döner
        Kepler::State back; Kepler::Propagate(GMm, rails, -7200.0, back);
        for (int k=0;k<3;++k) d[k] = back.r[k] - s0.r[k];
        Check(Len(d) < 1e-6, "ileri + geri yayılım başlangıca döner (m)", Len(d), 1e-6);
        std::printf("    (integrasyon süresi %.2f s)\n", Now() - t0);
        // Uzun ray: 30 gün (periyoda indirgenme)
        Kepler::State later; Kepler::Propagate(GMm, s0, 30 * 86400.0, later);
        const double E0 = 0.5*(s0.v[0]*s0.v[0]+s0.v[1]*s0.v[1]+s0.v[2]*s0.v[2]) - GMm/Len(s0.r);
        const double E1 = 0.5*(later.v[0]*later.v[0]+later.v[1]*later.v[1]+later.v[2]*later.v[2]) - GMm/Len(later.r);
        Check(std::fabs(E1 - E0) / std::fabs(E0) < 1e-12, "30 gün rayda özgül enerji korunur (bağıl)", std::fabs(E1 - E0) / std::fabs(E0), 1e-12);
    }

    std::printf("[2] Gök çerçevesi: Ay'ın dönme hızı ve ekseni (IAU WGCCRE), JD 2461523,5, 67° G 44,5° B\n");
    const double jd = 2461523.5, lat = -67.0, lon = -44.5;
    double w[3], wd[3];
    CelestialFrame::MoonSiteRotation(jd, lat, lon, w, wd);
    const double wn = Len(w);
    {
        const double secular = 13.17635815 * CelestialMath::Deg / 86400.0;
        std::printf("    |ω| = %.8e rad/s, IAU seküler Ẇ = %.8e, |ω̇| = %.3e rad/s²\n", wn, secular, Len(wd));
        Check(std::fabs(wn / secular - 1.0) < 2e-3, "|ω| ≈ IAU seküler dönme hızı (periyodik terimler ≤ %0,2)", std::fabs(wn / secular - 1.0), 2e-3);
        const CelestialFrame::Site s = CelestialFrame::MoonSite(jd, lat, lon);
        const double a = s.poleRaDeg * CelestialMath::Deg, dd = s.poleDecDeg * CelestialMath::Deg;
        const double pe[3] = { std::cos(dd)*std::cos(a), std::cos(dd)*std::sin(a), std::sin(dd) }; double pl[3];
        CelestialMath::Apply(s.toLocal, pe, pl);
        const double cosang = (pl[0]*w[0]+pl[1]*w[1]+pl[2]*w[2]) / wn;
        const double ang = std::acos(std::fmin(1.0, cosang)) / CelestialMath::Deg;
        Check(ang < 0.1, "ω yönü Ay'ın dönme kutbu (derece)", ang, 0.1);
        // Kutup ekseni yerel çerçevede: enlem −67° → başucuna açı 157°
        const double up = std::acos(pl[1]) / CelestialMath::Deg;
        Check(std::fabs(up - 157.0) < 0.01, "kutbun başucuyla açısı 90° − φ (derece)", up, 157.0);
    }

    std::printf("[3] Dönen çerçevede fizik: 100 km Ay yörüngesi, 2 saat; eylemsiz Kepler çözümünün dönen eksenlere çevrilmişiyle\n");
    {
        Scene sc;
        Entity& moon = sc.CreateEntity("Ay");
        moon.transform.position = Geometry::DVec3{ 0.0, -R, 0.0 };
        moon.rigidBody = RigidBodyComponent{}; moon.rigidBody->mass = GMm / Scene::GravitationalConstant; moon.rigidBody->kinematic = true; moon.rigidBody->useGravity = false;
        Entity& craft = sc.CreateEntity("Orion");
        craft.rigidBody = RigidBodyComponent{}; craft.rigidBody->mass = 26500; craft.rigidBody->useGravity = false;
        SceneEnvironment& env = sc.environment;
        env.gravity[0] = env.gravity[1] = env.gravity[2] = 0; env.mutualGravity = true; env.gravityFrame = "Ay"; env.fixedTimeStep = 1.0 / 240.0;
        for (int k=0;k<3;++k) { env.frameOmega[k] = w[k]; env.frameOmegaDot[k] = 0.0; }   // sabit ω (çözümü analitik)
        Kepler::Elements el; el.a = R + 100e3; el.inclinationDeg = 0; el.meanAnomalyDeg = 0;
        // Eylemsiz başlangıç: merkeze göre r0 (yerel eksenler t=0'da çakışık), v_in; dönen çerçevede v = v_in − ω×r
        const double r0[3] = { 0.0, R + 100e3, 0.0 }; const double vc = std::sqrt(GMm / (R + 100e3));
        const double vin[3] = { 0.0, 0.0, -vc };
        double wr[3] = { w[1]*r0[2]-w[2]*r0[1], w[2]*r0[0]-w[0]*r0[2], w[0]*r0[1]-w[1]*r0[0] };
        craft.transform.position = Geometry::DVec3{ r0[0], r0[1] - R, r0[2] };
        for (int k=0;k<3;++k) craft.rigidBody->velocity[k] = vin[k] - wr[k];
        // Etkileşim: aracın kütlesi Ay'ı ivmelendirmesin (kinematik Ay) — iki cisim çözümüyle aynı problem.
        PhysicsWorld world;
        double t0 = Now();
        const int steps = 7200 * 240;
        for (int i = 0; i < steps; ++i) world.Step(sc);
        const Entity* c = sc.Find(craft.id);
        Kepler::State s0; for (int k=0;k<3;++k) { s0.r[k] = r0[k]; s0.v[k] = vin[k]; }
        Kepler::State s1; Kepler::Propagate(GMm, s0, 7200.0, s1);
        double axis[3] = { w[0]/wn, w[1]/wn, w[2]/wn }, rr[3];
        RotateAbout(axis, -wn * 7200.0, s1.r, rr);   // çerçeve ωt döndü: dönen eksenlerde konum = R(−ωt) r_eylemsiz
        const double got[3] = { c->transform.position.x, c->transform.position.y + R, c->transform.position.z };
        double d[3]; for (int k=0;k<3;++k) d[k] = got[k] - rr[k];
        std::printf("    (%d adım, %.1f s; çerçeve dönüşü 2 saatte %.4f°; dönüşsüz olsaydı fark %.1f m)\n", steps, Now() - t0, wn * 7200 / CelestialMath::Deg,
            std::sqrt(std::pow(got[0]-s1.r[0],2)+std::pow(got[1]-s1.r[1],2)+std::pow(got[2]-s1.r[2],2)));
        Check(Len(d) <= 1.0, "dönen çerçeve fiziği − dönen eksenlerdeki Kepler çözümü (m)", Len(d), 1.0);
    }

    std::printf("[4] Ay iniş sahnesi: gök çerçevesi, ISS ve Orion\n");
    {
        Scene s; if (!SceneSerializer::Load(s, "Scenes/Test/OrionBulusma.nscene", nullptr)) { std::printf("sahne okunamadı\n"); return 1; }
        const Entity *iss = nullptr, *orion = nullptr, *earth = nullptr, *moon = nullptr;
        for (const Entity& e : s.Entities()) { if (e.name == "ISS") iss = &e; if (e.name == "Orion") orion = &e; if (e.name == "Dünya") earth = &e; if (e.name == "Ay") moon = &e; }
        Check(iss && orion && earth && moon, "ISS, Orion, Dünya, Ay sahnede");
        if (iss && earth)
        {
            const double d[3] = { iss->transform.position.x - earth->transform.position.x, iss->transform.position.y - earth->transform.position.y, iss->transform.position.z - earth->transform.position.z };
            Check(std::fabs(Len(d) - (6378137.0 + 420e3)) < 1.0, "ISS Dünya merkezinden 6378 + 420 km", Len(d) - 6378137.0, 420e3);
        }
        const float sunEl0 = s.environment.sunElevationDeg, sunAz0 = s.environment.sunAzimuthDeg;
        std::printf("    Güneş t=0: az %.3f°, yük %.3f°\n", sunAz0, sunEl0);
        CelestialFrame::Update(s, jd + 1.0 / 24.0);
        std::printf("    Güneş t=1 sa: az %.3f°, yük %.3f° (Ay'ın 1 saatlik dönüşü ~0,55°)\n", s.environment.sunAzimuthDeg, s.environment.sunElevationDeg);
        const double move = std::hypot((s.environment.sunAzimuthDeg - sunAz0) * std::cos(sunEl0 * CelestialMath::Deg), s.environment.sunElevationDeg - sunEl0);
        Check(std::fabs(move - 0.5) < 0.15, "Güneş 1 saatte gökte ~0,5° yer değiştirir (derece)", move, 0.5);
        // Orion: dönen çerçevede 1 yörünge; irtifa ~100 km kalmalı
        PhysicsWorld world; CelestialFrame::Update(s, jd);
        const double period = 2 * 3.14159265358979 * std::sqrt(std::pow(R + 100e3, 3) / GMm);
        const Entity* o = s.Find(orion->id); const Entity* m = s.Find(moon->id);
        double minAlt = 1e30, maxAlt = -1e30;
        size_t fullLength = 0;
        const int steps = getenv_s(&fullLength, nullptr, 0, "FULL") == 0 && fullLength > 0 ? 240 * 600 : 0;   // 10 dakika (tam sahne: iniş modülü parçaları, temaslar)
        double t0 = Now();
        {
            const double tp = Now();
            for (int i = 0; i < 240; ++i) world.Step(s);
            std::printf("    profil: 240 adım %.3f s, gövde sayısı %zu\n", Now() - tp, s.Entities().size());
            const_cast<SceneEnvironment&>(s.environment).frameOmega[0] = 0; const_cast<SceneEnvironment&>(s.environment).frameOmega[1] = 0; const_cast<SceneEnvironment&>(s.environment).frameOmega[2] = 0;
            const double tq = Now();
            for (int i = 0; i < 240; ++i) world.Step(s);
            std::printf("    profil (ω = 0): 240 adım %.3f s\n", Now() - tq);
            CelestialFrame::Update(s, jd);
        }
        if (steps > 0)
        {
            for (int i = 0; i < steps; ++i)
            {
                if (i % 2400 == 0) CelestialFrame::Update(s, jd + i / 240.0 / 86400.0);
                world.Step(s);
                if (i % 240 == 0)
                {
                    const double d[3] = { o->transform.position.x - m->transform.position.x, o->transform.position.y - m->transform.position.y, o->transform.position.z - m->transform.position.z };
                    minAlt = std::min(minAlt, Len(d) - R); maxAlt = std::max(maxAlt, Len(d) - R);
                }
            }
            const bool sampled = std::isfinite(minAlt) && std::isfinite(maxAlt) && minAlt <= maxAlt;
            std::printf("    Orion 10 dk (yörünge %.0f s, %.1f s hesap): irtifa %.3f .. %.3f km\n", period, Now() - t0, minAlt / 1e3, maxAlt / 1e3);
            Check(sampled && minAlt > 99e3 && maxAlt < 101e3,
                "Orion 100 km dairesel yörüngede kalır (Ay gelgiti ve dönen çerçeve dahil)", maxAlt - minAlt, 2e3);
        }
        else
        {
            std::printf("    Orion 10 dk yörünge testi atlandı (FULL=1 ile çalıştırın)\n");
        }
    }

    std::printf("[5] Ay'ın Dünya etrafındaki yörüngesi: efemeris başlangıcından 27,32 gün N-cisim (Güneş–Dünya–Ay), efemerise karşı\n");
    {
        auto helio = [&](double t, double moonPos[3], double earthPos[3]) {
            double sun[3], earth[3]; Ephemeris::MoonCentric(Ephemeris::Body::Sun, t, sun); Ephemeris::MoonCentric(Ephemeris::Body::Earth, t, earth);
            for (int k=0;k<3;++k) { moonPos[k] = -sun[k]; earthPos[k] = earth[k] - sun[k]; }
        };
        const double dtd = 60.0 / 86400.0;
        double mp[3], ep[3], mp1[3], ep1[3], mp0[3], ep0[3];
        helio(jd, mp, ep); helio(jd + dtd, mp1, ep1); helio(jd - dtd, mp0, ep0);
        PointMass b[3] = { { { 0, 0, 0 }, Ephemeris::Info(Ephemeris::Body::Sun).gm }, { { ep[0], ep[1], ep[2] }, Ephemeris::Info(Ephemeris::Body::Earth).gm },
            { { mp[0], mp[1], mp[2] }, GMm } };
        double vel[9] = { 0, 0, 0 };
        for (int k=0;k<3;++k) { vel[3+k] = (ep1[k]-ep0[k]) / 120.0; vel[6+k] = (mp1[k]-mp0[k]) / 120.0; }
        // Güneş'in ivmesi (Dünya+Ay çekimi) eylemsiz olmayan güneş merkezli çerçevede ihmal edilmez: Güneş de serbest bırakılır.
        CpuGravity cpu; std::vector<PointMass> table;
        const double h = 60.0; double rel = 0.0;
        for (double days : { 1.0, 3.0, 7.0, 14.0, 27.321661 })
        {
            const uint32_t steps = uint32_t(days * 86400.0 / h);
            double v0[9]; std::copy(vel, vel + 9, v0);
            BuildMassiveTable(b, v0, 3, h, steps, cpu, table);
            const PointMass* f = &table[size_t(steps) * 3];
            double em[3]; for (int k=0;k<3;++k) em[k] = f[2].x[k] - f[1].x[k];
            double me[3], ee[3]; helio(jd + steps * h / 86400.0, me, ee);
            double ref[3]; for (int k=0;k<3;++k) ref[k] = me[k] - ee[k];
            double d[3]; for (int k=0;k<3;++k) d[k] = em[k] - ref[k];
            // radyal / yörünge boyu ayrımı
            const double rr = (d[0]*ref[0]+d[1]*ref[1]+d[2]*ref[2]) / Len(ref);
            rel = Len(d) / Len(ref);
            std::printf("    %6.2f gün: fark %8.1f km (radyal %8.1f km), açı %.3f°\n", days, Len(d)/1e3, rr/1e3, rel / CelestialMath::Deg);
            if (days == 1.0) Check(rel <= 5e-3, "1 gün sonra Ay konumu efemeristen bağıl sapma (efemeris duyarlığı ~0,3°)", rel, 5e-3);
        }
        
    }
    std::printf("\nSonuç: %s (%d hata)\n", g_fail == 0 ? "TAMAM" : "BAŞARISIZ", g_fail);
    return g_fail ? 1 : 0;
}
}

NEBULA_TEST(frame, "Gök çerçevesi: efemeris, dönme, gelgit, dönen çerçeve", Run, false)
