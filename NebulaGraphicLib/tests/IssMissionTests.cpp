// Kaynak: NebulaTests (iss). ISS ↔ Ay görevleri: yamalı konik planlar (Engine/Orbital/PatchedConic, PilotAssist) ve
// kesin fizikle (N-cisim, PhysicsWorld) uçtan uca uçuş.
//   iss        bağıntılar + iki senaryo: plan ve fizik uçuşu (ideal pilot: itki yönü anında plan Δv'sine döner)
//   iss tara   ISS düğüm boylamı (RAAN) taramasında Δv (ScenePresets'teki RAAN seçiminin dayanağı)
#include "TestRegistry.h"
#define NOMINMAX
#include <windows.h>
#include "Editor/ScenePresets.h"
#include "Engine/Orbital/Kepler.h"
#include "Engine/Orbital/Lambert.h"
#include "Engine/Orbital/PatchedConic.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Physics/Ephemeris.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Vehicle/PilotAssist.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace
{
    using namespace Nebula;
    int g_fail = 0;
    void Check(bool ok, const char* what, double got = 0, double lim = 0)
    {
        std::printf("  %s: %s  (%.4g, sınır %.4g)\n", ok ? "tamam" : "HATA", what, got, lim);
        if (!ok) ++g_fail;
    }
    double Len(const double a[3]) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }
    constexpr double Pi = 3.14159265358979323846, Day = 86400.0, G0 = 9.80665;

    // Orion + itki katı (Scripts/AyGorevi.cpp IssAraci ile aynı sayılar)
    constexpr double OrionDry = 17900.0, OrionFuel = 8600.0, OrionThrust = 26700.0, OrionIsp = 316.0;
    constexpr double StageDry = 5500.0, StageFuel = 55000.0, StageThrust = 220000.0, StageIsp = 465.0, Translate = 1960.0;

    EntityId FindId(const Scene& sc, const char* name)
    {
        for (const Entity& e : sc.Entities())
            if (e.name == name) return e.id;
        return InvalidEntity;
    }

    // Analitik yamalı konik denetimi (Curtis §8.7–8.9): hiperbolik Δv, nişan uzaklığı, kaçış anı, taban.
    void Analytic()
    {
        std::printf("[1] Yamalı konik bağıntıları\n");
        const double mu = Ephemeris::Info(Ephemeris::Body::Moon).gm, rp = 1737.4e3 + 100e3, vinf = 800.0;
        const double dv = PatchedConic::HyperbolicDv(mu, vinf, rp);
        const double vp = std::sqrt(mu / rp) + dv, energy = 0.5 * vp * vp - mu / rp;
        Check(std::fabs(energy - 0.5 * vinf * vinf) < 1e-6, "kaçış Δv'si hiperbol enerjisini verir (J/kg)", std::fabs(energy - 0.5 * vinf * vinf), 1e-6);
        // Nişan uzaklığında gelen hiperbolün yakın geçişi: h = Δ v∞, e = √(1 + v∞² h²/μ²), rp = h²/μ / (1 + e)
        const double aim = PatchedConic::AimRadius(mu, vinf, rp);
        const double h = aim * vinf, e = std::sqrt(1.0 + vinf * vinf * h * h / (mu * mu));
        const double rpBack = h * h / mu / (1.0 + e);
        Check(std::fabs(rpBack - rp) < 1e-3, "nişan uzaklığından yakın geçiş yarıçapı (m)", std::fabs(rpBack - rp), 1e-3);
        // Kaçış anı: dairesel park yörüngesinde teğetsel itkinin asimptotu istenen yöne döner
        Kepler::State park;
        const double vc = std::sqrt(mu / rp);
        park.r[0] = rp; park.r[1] = 0.0; park.r[2] = 0.0;
        park.v[0] = 0.0; park.v[1] = vc; park.v[2] = 0.0;
        const double want[3] = { -vinf * std::sin(0.7), vinf * std::cos(0.7), 0.0 };
        const double period = 2.0 * Pi * rp / vc;
        const PatchedConic::Escape esc = PatchedConic::PlanEscape(mu, park, want, 0.0, period);
        Check(esc.valid && esc.angle < 1e-6, "kaçış asimptotu istenen yönde (rad)", esc.angle, 1e-6);
        Kepler::State after = esc.before, late;
        for (int k = 0; k < 3; ++k) after.v[k] += esc.dv[k];
        const bool okLate = Kepler::Propagate(mu, after, 30.0 * Day, late);
        const double c = okLate ? (late.v[0] * want[0] + late.v[1] * want[1]) / (Len(late.v) * vinf) : -1.0;
        const double angle = std::acos(std::clamp(c, -1.0, 1.0));
        Check(okLate && angle < 0.01, "hiperbolde 30 günlük yayılım; hız yönü v∞ yönünde (rad)", angle, 0.01);
        // Zaman tersinde yaklaşma kolu: tabana yayılım park yarıçapını verir
        Kepler::State in = late, peri;
        for (double& x : in.v) x = -x;
        double tp = 0.0;
        const bool okPeri = PatchedConic::NextPeriapsis(mu, in, tp, peri);
        Check(okPeri && std::fabs(Len(peri.r) - rp) < 1.0, "yaklaşma kolundan tabana yayılım (m)", okPeri ? std::fabs(Len(peri.r) - rp) : -1.0, 1.0);
    }

    // İdeal pilotla fizik uçuşu: plan Δv'sinin yönünde aracın itkisi (yönelim anında; yakıt Ciolkovski ile, katlı).
    struct Flight
    {
        Scene& sc;
        PilotAssist pilot;
        PhysicsWorld world;
        EntityId craft = InvalidEntity;
        double stageFuel = StageFuel, fuel = OrionFuel;
        bool stageAttached = true;
        double used = 0.0;            // m/s
        int burns = 0;

        explicit Flight(Scene& s) : sc(s) {}
        double Mass() const { return OrionDry + fuel + (stageAttached ? StageDry + stageFuel : 0.0); }
        double DeltaV() const
        {
            double dv = OrionIsp * G0 * std::log((OrionDry + fuel) / OrionDry);
            if (stageAttached && stageFuel > 0.0) dv += StageIsp * G0 * std::log(Mass() / (Mass() - stageFuel));
            return dv;
        }
        void Limits()
        {
            if (stageAttached && stageFuel <= 1.0) stageAttached = false;   // boş kat ayrılır
            pilot.limits.rcsAccel = Translate / Mass();
            pilot.limits.mainAccel = (stageAttached ? StageThrust : OrionThrust) / Mass();
            pilot.limits.deltaV = DeltaV();
            pilot.limits.maxRate = 0.05;
        }
        // dt boyunca dir yönünde itki (en çok want kadar Δv); harcanan yakıt kütleden düşer.
        double Thrust(const double dir[3], double want, double dt, bool main)
        {
            Limits();
            const double thrust = main ? (stageAttached ? StageThrust : OrionThrust) : Translate;
            const double isp = main ? (stageAttached ? StageIsp : OrionIsp) : 290.0;
            const double step = std::min(want, thrust / Mass() * dt);
            const double burnt = Mass() * (1.0 - std::exp(-step / (isp * G0)));
            if (main && stageAttached && stageFuel < burnt) { stageAttached = false; return Thrust(dir, want, dt, main); }   // boş kat ayrılır
            double& tank = main && stageAttached ? stageFuel : fuel;
            if (tank < burnt) return 0.0;
            tank -= burnt;
            Entity* e = sc.Find(craft);
            for (int k = 0; k < 3; ++k) e->rigidBody->velocity[k] += dir[k] * step;
            used += step;
            return step;
        }
        double Time() const { return world.GetDiagnostics().time; }

        // Uçuş: stop() true olana dek ya da en çok maxSeconds. Dünya ya da Ay'ın 40 000 km'si içinde, itkide ya da itki
        // yaklaşırken adım 1 s; uzakta 20 s.
        template <typename Stop>
        bool Fly(double maxSeconds, Stop stop, bool approach)
        {
            SceneEnvironment& env = sc.environment;
            bool burning = false;
            int sinceUpdate = 1000;
            while (Time() < maxSeconds)
            {
                const double t = Time();
                const double jd = CelestialFrame::JulianDate(env, t);
                CelestialFrame::Update(sc, jd);
                double r[3], v[3];
                CelestialFrame::LocalState(sc, *sc.Find(craft), jd, r, v);
                double nearest = HUGE_VAL;
                for (const CelestialFrame::Attractor& a : CelestialFrame::Attractors(sc, jd))
                {
                    if (a.body != static_cast<int>(Ephemeris::Body::Earth) && a.body != static_cast<int>(Ephemeris::Body::Moon)) continue;
                    const double d[3] = { r[0] - a.r[0], r[1] - a.r[1], r[2] - a.r[2] };
                    nearest = std::min(nearest, Len(d));
                }
                const TransferPlan& before = pilot.Plan();
                const bool soon = before.phase != PlanPhase::None && t + 120.0 >= before.departureTime - 0.5 * before.burnSeconds;
                const double dt = burning || nearest < 4.0e7 || soon ? 1.0 : 20.0;
                env.fixedTimeStep = dt;
                if (burning || dt > 1.0 || ++sinceUpdate >= 10)
                {
                    Limits();
                    pilot.Update(sc, t);
                    sinceUpdate = 0;
                }
                if (stop()) return true;
                const TransferPlan& p = pilot.Plan();
                const double m = Len(p.dv);
                const bool window = (p.phase == PlanPhase::Transfer && t >= p.departureTime - 0.5 * p.burnSeconds)
                    || (approach && p.phase == PlanPhase::Approach);
                if (!burning && window && m > 2.0) { burning = true; ++burns; }
                if (burning && (!window || m < 0.05)) burning = false;
                if (burning)
                {
                    double dir[3];
                    for (int k = 0; k < 3; ++k) dir[k] = p.dv[k] / m;
                    const bool main = p.phase == PlanPhase::Approach ? m > 2.0 : p.mainEngine;
                    if (Thrust(dir, m, dt, main) <= 0.0) { std::printf("    yakıt bitti (t = %.0f s)\n", t); return false; }
                }
                world.Step(sc);
            }
            return false;
        }
    };

    bool Prepare(Flight& f, const char* targetName)
    {
        f.craft = FindId(f.sc, "Orion");
        Entity* craft = f.sc.Find(f.craft);
        if (!craft) return false;
        craft->script.reset();
        f.pilot.vehicle = f.craft;
        f.pilot.target = FindId(f.sc, targetName);
        f.Limits();
        f.pilot.Update(f.sc, 0.0);
        return f.pilot.target != InvalidEntity;
    }

    void ToMoon()
    {
        std::printf("[2] ISS'den Ay'a (IssToMoon): Dünya merkezli Lambert + B-düzlemi nişanı, Ay'da yakalama\n");
        Scene sc;
        NebulaApp::BuildScenePreset(sc, NebulaApp::ScenePreset::IssToMoon);
        Flight f(sc);
        Check(Prepare(f, "Ay"), "araç ve hedef (Ay)");
        const double budget = f.DeltaV();
        const bool ok = f.pilot.MakePlan(sc, 0.0);
        const TransferPlan& p = f.pilot.Plan();
        Check(ok && p.kind == PlanKind::ToBody, ("aktarım planı kuruldu " + f.pilot.Notice()).c_str());
        if (!ok) return;
        if (p.raise) std::printf("    %s\n", f.pilot.Notice().c_str());
        const double tli = Len(p.dv), loi = Len(p.arrivalDv);
        std::printf("    TLI %.0f m/s (%s, %.0f s), kalkışa %.1f h, uçuş %.2f g, yakalama %.0f m/s; toplam %.0f / bütçe %.0f m/s\n", tli,
            p.mainEngine ? "ana motor" : "RCS", p.burnSeconds, p.departureTime / 3600.0, (p.arrivalTime - p.departureTime) / Day, loi, tli + loi,
            f.pilot.limits.deltaV);
        Check(p.raise || tli + loi < 4000.0, "Ay yörüngesine toplam Δv (m/s; itki bölündüyse ilk itki yeröte yükseltme)", tli + loi, 4000.0);
        Check(p.route.size() > 10 && p.frames.size() == p.route.size(), "rota ve tünel çerçeveleri");
        bool sawCapture = false;
        auto stop = [&]() {
            const TransferPlan& q = f.pilot.Plan();
            if (q.kind == PlanKind::Capture && q.phase != PlanPhase::None && !sawCapture)
            {
                sawCapture = true;
                std::printf("    t = %.2f g: Ay'ın etki alanı, yakalama planı (taban %.0f s sonra, düzeltme %.1f m/s, yakalama %.0f m/s); harcanan %.0f m/s\n",
                    f.Time() / Day, q.arrivalTime - f.Time(), Len(q.dv), Len(q.arrivalDv), f.used);
            }
            const OrbitSummary& o = f.pilot.Orbit();
            return sawCapture && q.phase == PlanPhase::None && o.valid && o.body == "Ay";
        };
        const bool done = f.Fly(8.0 * Day, stop, false);
        const OrbitSummary& o = f.pilot.Orbit();
        std::printf("    t = %.2f g: %s yörüngesi %.1f × %.1f km, e %.4f; harcanan %.0f m/s (%d itki), kalan Δv %.0f m/s; %s\n", f.Time() / Day,
            o.body.c_str(), o.periapsisAltitude / 1000.0, o.apoapsisAltitude / 1000.0, o.eccentricity, f.used, f.burns, f.DeltaV(), f.pilot.Notice().c_str());
        Check(done && sawCapture, "plan zinciri: aktarım → etki alanı → yakalama → yörünge");
        Check(o.valid && o.body == "Ay" && o.eccentricity < 0.1 && o.periapsisAltitude > 30e3 && o.apoapsisAltitude < 300e3,
            "Ay çevresinde 30–300 km, e < 0,1 yörünge (görev koşulu; e)", o.eccentricity, 0.1);
        Check(f.used < budget, "fizikte harcanan Δv bütçe içinde (m/s)", f.used, budget);
    }

    void FromMoon()
    {
        std::printf("[3] Ay'dan ISS'ye (MoonToIss): kaçış hiperbolü, etki alanından çıkış, ISS buluşma aktarımı\n");
        Scene sc;
        NebulaApp::BuildScenePreset(sc, NebulaApp::ScenePreset::MoonToIss);
        Flight f(sc);
        Check(Prepare(f, "ISS"), "araç ve hedef (ISS)");
        const double budget = f.DeltaV();
        const bool ok = f.pilot.MakePlan(sc, 0.0);
        const TransferPlan& p = f.pilot.Plan();
        Check(ok && p.kind == PlanKind::Escape, ("kaçış planı kuruldu " + f.pilot.Notice()).c_str());
        if (!ok) return;
        std::printf("    TEI %.0f m/s, kalkışa %.2f h, varış %.2f g; v∞ %.0f m/s %s\n", Len(p.dv), p.departureTime / 3600.0, p.arrivalTime / Day,
            Len(p.vinf), f.pilot.Notice().c_str());
        bool sawRendezvous = false, captured = false;
        double closest = HUGE_VAL, capturedDistance = 0.0, nextTry = 0.0;
        auto stop = [&]() {
            const TransferPlan& q = f.pilot.Plan();
            if (q.kind == PlanKind::Rendezvous && q.phase == PlanPhase::Transfer && !sawRendezvous)
            {
                sawRendezvous = true;
                std::printf("    t = %.2f g: etki alanından çıkış, buluşma planı (düzeltme %.1f m/s, varışta %.0f m/s, varış %.2f g); harcanan %.0f m/s\n",
                    f.Time() / Day, Len(q.dv), Len(q.arrivalDv), q.arrivalTime / Day, f.used);
            }
            const RelativeState& r = f.pilot.Relative();
            if (r.valid) closest = std::min(closest, r.distance);
            if (sawRendezvous && !captured && q.phase == PlanPhase::None)
            {
                // Hedefin yörüngesine girildi: yerel buluşma planı (oyuncu P'ye basar ya da yardım kurar)
                captured = true;
                capturedDistance = r.distance;
                std::printf("    t = %.2f g: ISS yörüngesinde, ISS'ye %.1f km; harcanan %.0f m/s, kalan Δv %.0f m/s\n", f.Time() / Day,
                    r.distance / 1000.0, f.used, f.DeltaV());
            }
            // Yerel buluşma: yardım gibi, plan yokken 5 dk'da bir yeniden denenir (evreleme yörüngesinde fark kapanır)
            if (captured && q.phase == PlanPhase::None && f.Time() >= nextTry)
            {
                nextTry = f.Time() + 300.0;
                f.Limits();
                if (f.pilot.MakePlan(f.sc, f.Time()))
                    std::printf("    t = %.2f g: yerel buluşma planı, ISS'ye %.1f km, Δv %.1f + %.1f m/s\n", f.Time() / Day, r.distance / 1000.0,
                        Len(f.pilot.Plan().dv), Len(f.pilot.Plan().arrivalDv));
            }
            return captured && q.phase == PlanPhase::Approach && r.valid && r.distance < 2000.0 && r.speed < 1.0;
        };
        const bool done = f.Fly(7.5 * Day, stop, true);
        const RelativeState& r = f.pilot.Relative();
        std::printf("    t = %.2f g: ISS'ye %.1f km, göreli hız %.2f m/s (en yakın %.1f km); harcanan %.0f m/s (%d itki), kalan Δv %.0f m/s; %s\n",
            f.Time() / Day, r.distance / 1000.0, r.speed, closest / 1000.0, f.used, f.burns, f.DeltaV(), f.pilot.Notice().c_str());
        Check(sawRendezvous && captured, "plan zinciri: kaçış → etki alanından çıkış → aktarım → ISS yörüngesine giriş");
        Check(captured && capturedDistance < 1000e3, "yörüngeye girişte ISS'ye uzaklık (m)", capturedDistance, 1000e3);
        Check(done && r.valid && r.distance < 2000.0 && r.speed < 1.0, "yerel buluşma: ISS'ye 2 km içinde, göreli hız < 1 m/s (m)", r.distance, 2000.0);
        Check(f.used < budget, "fizikte harcanan Δv bütçe içinde (m/s)", f.used, budget);
    }

    // RAAN taraması (iss tara): her düğüm boylamında Ay'a gidiş ve dönüş için en küçük Δv (Dünya merkezli Lambert, Ay'da
    // 100 km'de yakalama/kaçış hiperbolü; dönüşte varışta ISS hızına eşleme).
    void Scan()
    {
        const double Epoch = 2461523.5;
        const double mu = Ephemeris::Info(Ephemeris::Body::Earth).gm;
        const Ephemeris::BodyInfo& moon = Ephemeris::Info(Ephemeris::Body::Moon);
        const double mum = moon.gm, rp = moon.radius + 100e3;
        auto moonState = [&](double jd, double r[3], double v[3]) {
            double a[3], b[3];
            Ephemeris::Centric(Ephemeris::Body::Earth, Ephemeris::Body::Moon, jd, r);
            Ephemeris::Centric(Ephemeris::Body::Earth, Ephemeris::Body::Moon, jd - 30.0 / Day, a);
            Ephemeris::Centric(Ephemeris::Body::Earth, Ephemeris::Body::Moon, jd + 30.0 / Day, b);
            for (int k = 0; k < 3; ++k) v[k] = (b[k] - a[k]) / 60.0;
        };
        for (double raan = 0.0; raan < 360.0; raan += 10.0)
        {
            Kepler::Elements el;
            el.a = 6378137.0 + 420e3;
            el.inclinationDeg = 51.6;
            el.raanDeg = raan;
            const Kepler::State s0 = Kepler::FromElements(mu, el);
            const double T = 2.0 * Pi * std::sqrt(el.a * el.a * el.a / mu);
            double best = 1e30, back = 1e30;
            for (double d = 0.0; d < 16.0 * T; d += 120.0)
            {
                Kepler::State s;
                Kepler::Propagate(mu, s0, d, s);
                const double h[3] = { s.r[1] * s.v[2] - s.r[2] * s.v[1], s.r[2] * s.v[0] - s.r[0] * s.v[2], s.r[0] * s.v[1] - s.r[1] * s.v[0] };
                for (double tof = 2.5 * Day; tof <= 5.5 * Day; tof += 0.1 * Day)
                {
                    double rm[3], vm[3], v1[3], v2[3];
                    moonState(Epoch + (d + tof) / Day, rm, vm);
                    if (!Lambert::Solve(mu, s.r, rm, tof, h, v1, v2)) continue;
                    double d1[3], vinf[3];
                    for (int k = 0; k < 3; ++k) { d1[k] = v1[k] - s.v[k]; vinf[k] = v2[k] - vm[k]; }
                    best = std::min(best, Len(d1) + PatchedConic::HyperbolicDv(mum, Len(vinf), rp));
                }
            }
            for (double d = 0.0; d < 2.0 * Day; d += 0.05 * Day)
                for (double tof = 2.5 * Day; tof <= 5.5 * Day; tof += 0.1 * Day)
                {
                    double rm[3], vm[3], v1[3], v2[3];
                    moonState(Epoch + d / Day, rm, vm);
                    Kepler::State si;
                    Kepler::Propagate(mu, s0, d + tof, si);
                    const double h[3] = { rm[1] * vm[2] - rm[2] * vm[1], rm[2] * vm[0] - rm[0] * vm[2], rm[0] * vm[1] - rm[1] * vm[0] };
                    if (!Lambert::Solve(mu, rm, si.r, tof, h, v1, v2)) continue;
                    double vinf[3], d2[3];
                    for (int k = 0; k < 3; ++k) { vinf[k] = v1[k] - vm[k]; d2[k] = si.v[k] - v2[k]; }
                    back = std::min(back, PatchedConic::HyperbolicDv(mum, Len(vinf), rp) + Len(d2));
                }
            std::printf("RAAN %5.0f: Ay'a %.0f m/s  |  ISS'ye %.0f m/s\n", raan, best, back);
        }
    }

    int Run(int argc, char** argv)
    {
        setvbuf(stdout, nullptr, _IONBF, 0);
        SetConsoleOutputCP(CP_UTF8);
        for (int i = 2; i < argc; ++i)
            if (std::strcmp(argv[i], "tara") == 0) { Scan(); return 0; }
        Analytic();
        ToMoon();
        FromMoon();
        std::printf(g_fail ? "iss: %d HATA\n" : "iss: tümü tamam\n", g_fail);
        return g_fail ? 1 : 0;
    }
}

NEBULA_TEST_LEGACY(iss, "ISS ↔ Ay görevleri: yamalı konik planlar ve fizik uçuşu", Run, true)
