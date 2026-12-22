// Kaynak: NebulaTests (cw). Clohessy–Wiltshire: Kepler ve gerçek fizikle karşılaştırma, iki itkili hedefleme
#include "TestRegistry.h"
#define NOMINMAX
#include <windows.h>
#include "Engine/Orbital/RelativeMotion.h"
#include "Engine/Orbital/Kepler.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Scene/SceneSerializer.h"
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
// İkinci derece (doğrusallaştırılmamış) terimlerin ivmesi ~3n²|δr|²/r: konum hatası ≈ ½·3n²(|δr|²/r)t², artı
// başlangıçtaki eğrilik farkı |δr|²/(2r) (Kartezyen LVLH'de aynı yörüngedeki nokta y²/2r kadar "aşağıda" görünür).
static double SecondOrderBound(double dr2OverR, double nt) { return dr2OverR * (1.5 * nt * nt + 0.5); }
static double Dist(const double a[3], const double b[3]) { return std::sqrt((a[0]-b[0])*(a[0]-b[0])+(a[1]-b[1])*(a[1]-b[1])+(a[2]-b[2])*(a[2]-b[2])); }
int Run([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    const double mu = 4.9028e12, R = 1737.4e3, r0 = R + 100e3, n = std::sqrt(mu / (r0 * r0 * r0));
    Kepler::State T0; T0.r[0] = r0; T0.v[2] = -std::sqrt(mu / r0);   // x–z düzleminde, −z'ye gider
    std::printf("[1] CW modeli ↔ kesin iki cisim (100 km Ay yörüngesi, n = %.3e rad/s)\n", n);
    {
        // Takipçi: hedefin 5 km gerisinde, 200 m aşağıda, 100 m düzlem dışı, küçük göreli hız
        RelativeMotion::Frame f; RelativeMotion::LvlhFrame(T0.r, T0.v, f);
        const double dl[3] = { -200, -5000, 100 }, dvl[3] = { 0.1, 0.3, -0.05 };
        double dr[3], dv[3];
        RelativeMotion::LvlhToInertial(f, dl, dr); RelativeMotion::LvlhToInertial(f, dvl, dv);
        // δv LVLH dönen çerçevede: eylemsiz v_C = v_T + δv_i + Ω × δr_i
        const double Om[3] = { 0, f.omega * f.Q[7], 0 };
        double hz[3] = { f.Q[6], f.Q[7], f.Q[8] };
        double wxr[3] = { hz[1]*dr[2]-hz[2]*dr[1], hz[2]*dr[0]-hz[0]*dr[2], hz[0]*dr[1]-hz[1]*dr[0] };
        (void)Om;
        Kepler::State C0;
        for (int k = 0; k < 3; ++k) { C0.r[k] = T0.r[k] + dr[k]; C0.v[k] = T0.v[k] + dv[k] + f.omega * wxr[k]; }
        RelativeMotion::State s0; RelativeMotion::Relative(T0.r, T0.v, C0.r, C0.v, s0);
        Check(std::fabs(s0.r[1] + 5000) < 1e-6 && std::fabs(s0.v[0] - 0.1) < 1e-9, "LVLH dönüşümü gidiş-dönüş", s0.r[1], -5000);
        for (double frac : { 0.1, 0.25, 0.5 })
        {
            const double t = frac * 2 * 3.14159265358979 / n;
            Kepler::State T1, C1; Kepler::Propagate(mu, T0, t, T1); Kepler::Propagate(mu, C0, t, C1);
            RelativeMotion::State exact; RelativeMotion::Relative(T1.r, T1.v, C1.r, C1.v, exact);
            const RelativeMotion::State cw = RelativeMotion::CwPropagate(n, s0, t);
            const double err = Dist(exact.r, cw.r);
            // doğrusallaştırma hatası ~ (3/2)|δr|²/r ölçeğinde (ikinci derece terimler)
            const double bound = SecondOrderBound((200.0*200.0 + 5000.0*5000.0 + 100.0*100.0) / r0, n * t);
            char what[128]; std::snprintf(what, sizeof what, "%.2f tur sonra CW konum hatası (m)", frac);
            Check(err < bound, what, err, bound);
        }
    }
    std::printf("[2] İki itkili CW hedeflemesi, kesin iki cisimde ıska\n");
    {
        RelativeMotion::Frame f; RelativeMotion::LvlhFrame(T0.r, T0.v, f);
        RelativeMotion::State s0; s0.r[1] = -5000;     // 5 km geride, göreli hız 0 (aynı yörüngede)
        double dr[3]; RelativeMotion::LvlhToInertial(f, s0.r, dr);
        const double hz[3] = { f.Q[6], f.Q[7], f.Q[8] };
        const double wxr[3] = { hz[1]*dr[2]-hz[2]*dr[1], hz[2]*dr[0]-hz[0]*dr[2], hz[0]*dr[1]-hz[1]*dr[0] };
        // aynı dairesel yörüngede faz farkı: konumu yörüngede geri al (eylemsiz hız teğet)
        const double th = -5000.0 / r0;
        Kepler::State C0; Kepler::Propagate(mu, T0, th / n, C0);
        (void)wxr;
        RelativeMotion::Relative(T0.r, T0.v, C0.r, C0.v, s0);
        const double target[3] = { 0, -100, 0 };     // 100 m geride bekleme noktası (V-bar)
        const double t = 0.5 * 2 * 3.14159265358979 / n * 0.8;
        double v0p[3], vfm[3];
        const bool ok = RelativeMotion::CwTwoImpulse(n, s0, target, t, v0p, vfm);
        double dvl[3] = { v0p[0] - s0.v[0], v0p[1] - s0.v[1], v0p[2] - s0.v[2] }, dvi[3];
        RelativeMotion::LvlhToInertial(f, dvl, dvi);
        Kepler::State C0b = C0; for (int k = 0; k < 3; ++k) C0b.v[k] += dvi[k];
        Kepler::State T1, C1; Kepler::Propagate(mu, T0, t, T1); Kepler::Propagate(mu, C0b, t, C1);
        RelativeMotion::State e; RelativeMotion::Relative(T1.r, T1.v, C1.r, C1.v, e);
        const double miss = Dist(e.r, target);
        std::printf("    Δv1 = %.3f m/s, varışta göreli hız %.3f m/s (model %.3f)\n", std::sqrt(dvl[0]*dvl[0]+dvl[1]*dvl[1]+dvl[2]*dvl[2]),
            std::sqrt(e.v[0]*e.v[0]+e.v[1]*e.v[1]+e.v[2]*e.v[2]), std::sqrt(vfm[0]*vfm[0]+vfm[1]*vfm[1]+vfm[2]*vfm[2]));
        const double bound = SecondOrderBound(5000.0 * 5000.0 / r0, n * t);
        Check(ok && miss < bound, "ıska (m)", miss, bound);
    }
    if (argc > 1)
    {
        std::printf("[3] Gerçek sahne (N-cisim fizik, gelgit, dönen çerçeve): CW itkisi → Orion'un 100 m gerisi\n");
        SetCurrentDirectoryA(argv[1]);
        Scene s; std::string err;
        if (!SceneSerializer::Load(s, "Scenes/Test/OrionBulusma.nscene", &err)) { std::printf("yük: %s\n", err.c_str()); return 1; }
        EntityId craft = 0, orion = 0;
        for (const Entity& e : s.Entities()) { if (e.name == "Ay modülü") craft = e.id; if (e.name == "Orion") orion = e.id; }
        PhysicsWorld w;
        CelestialFrame::Update(s, s.environment.epochJd);
        auto rel = [&](double jd, RelativeMotion::State& out, CelestialFrame::OrbitState& ot, CelestialFrame::OrbitState& oc) {
            CelestialFrame::OrbitStateAbout(s, *s.Find(orion), jd, ot);
            CelestialFrame::OrbitStateAbout(s, *s.Find(craft), jd, oc);
            return RelativeMotion::Relative(ot.r, ot.v, oc.r, oc.v, out);
        };
        RelativeMotion::State s0; CelestialFrame::OrbitState ot, oc;
        rel(s.environment.epochJd, s0, ot, oc);
        const double rr = std::sqrt(ot.r[0]*ot.r[0]+ot.r[1]*ot.r[1]+ot.r[2]*ot.r[2]);
        const double nn = std::sqrt(ot.gm / (rr * rr * rr));
        std::printf("    başlangıç LVLH: x %.1f y %.1f z %.1f m, v %.4f %.4f %.4f m/s\n", s0.r[0], s0.r[1], s0.r[2], s0.v[0], s0.v[1], s0.v[2]);
        const double target[3] = { 0, -100, 0 };
        const double tof = 1500.0;
        double v0p[3], vfm[3];
        RelativeMotion::CwTwoImpulse(nn, s0, target, tof, v0p, vfm);
        RelativeMotion::Frame f; RelativeMotion::LvlhFrame(ot.r, ot.v, f);
        double dvl[3] = { v0p[0] - s0.v[0], v0p[1] - s0.v[1], v0p[2] - s0.v[2] }, dvi[3];
        RelativeMotion::LvlhToInertial(f, dvl, dvi);
        Entity* c = s.Find(craft);
        for (int k = 0; k < 3; ++k) c->rigidBody->velocity[k] += dvi[k];
        std::printf("    Δv1 %.3f m/s (LVLH %.3f %.3f %.3f), uçuş %.0f s\n", std::sqrt(dvl[0]*dvl[0]+dvl[1]*dvl[1]+dvl[2]*dvl[2]), dvl[0], dvl[1], dvl[2], tof);
        const double dt = 1.0 / 60.0;
        const int frames = int(tof / dt + 0.5);
        RelativeMotion::State now;
        for (int i = 0; i < frames; ++i)
        {
            CelestialFrame::Update(s, CelestialFrame::JulianDate(s.environment, w.GetDiagnostics().time));
            w.Update(s, dt);
            if ((i + 1) % (frames / 5) == 0)
            {
                const double jd = CelestialFrame::JulianDate(s.environment, w.GetDiagnostics().time);
                CelestialFrame::Update(s, jd);
                rel(jd, now, ot, oc);
                const RelativeMotion::State m = RelativeMotion::CwPropagate(nn, RelativeMotion::State{ { s0.r[0], s0.r[1], s0.r[2] }, { v0p[0], v0p[1], v0p[2] } }, w.GetDiagnostics().time);
                std::printf("    t %.0f s: fizik (%.1f, %.1f, %.1f) model (%.1f, %.1f, %.1f) fark %.2f m\n", w.GetDiagnostics().time,
                    now.r[0], now.r[1], now.r[2], m.r[0], m.r[1], m.r[2], Dist(now.r, m.r));
            }
        }
        const double miss = Dist(now.r, target);
        const double bound = SecondOrderBound((s0.r[0]*s0.r[0]+s0.r[1]*s0.r[1]+s0.r[2]*s0.r[2]) / rr, nn * tof) + 5.0;
        Check(miss < bound, "fizikte varış ıskası (m), sınır: doğrusallaştırma + 5 m", miss, bound);
    }
    std::printf("Sonuç: %s (%d hata)\n", fails ? "BAŞARISIZ" : "TAMAM", fails);
    return fails;
}
}

NEBULA_TEST(cw, "Clohessy–Wiltshire: Kepler ve gerçek fizikle karşılaştırma, iki itkili hedefleme", Run, true)
