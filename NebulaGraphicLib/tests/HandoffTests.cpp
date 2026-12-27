// NebulaTests (handoff): bölüm devri (Runtime/Scene/SceneHandoff). Kalkış bölümü oyun fiziğiyle çekirdek ayrılmasına dek
// koşulur, sonra Yörünge sahnesine (Scenes/Test) kesintisiz geçilir. Oyunda bu iki aşama tek sahnedir; burada kanatlar ve konuk
// canlı sahneden çıkarılır ki devrin eksik içeriği (zamanlı eklenti, konuk araç) eklemesi sınansın:
//  [1] Orion'un eylemsiz (J2000, Dünya merkezli) konumu ve hızı devirde korunur.
//  [2] Yeni sahnenin çağı canlı ana çekilir; kanatların açılma anı görev saatinde T+18 dk'da kalır.
//  [3] Konuk Soyuz, Kepler ile ilerletildiğinde buluşma anında (T+21 dk) Orion'a 150–400 m (hazır sahne 250 m).
//  [4] Devirden sonra benzetim sürer: 10 s sonra Orion'un yüksekliği sürekli (sıçrama yok).
#include "TestRegistry.h"
#include <chrono>
#include "Engine/Orbital/Kepler.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Engine/Vehicle/AscentGuidance.h"
#include "Runtime/Project/MissionPackage.h"
#include "Runtime/Scene/SceneHandoff.h"
#include "Runtime/Scene/SceneRuntime.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace
{
    using namespace Nebula;
    namespace CF = Nebula::CelestialFrame;
    int failures = 0;
    void Check(bool ok, const char* what, double measured, double limit)
    {
        std::printf("  %s: %s  (ölçülen %.6g, beklenen/sınır %.6g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }

    Entity* Named(Scene& s, const char* name)
    {
        for (Entity& e : s.Entities()) if (e.name == name) return &e;
        return nullptr;
    }

    // Eylemsiz durum (merkeze göreli), sahne jd anındayken.
    void Inertial(const Scene& s, const Entity& e, double jd, double ri[3], double vi[3])
    {
        const CF::FrameState f = CF::FrameAt(s.environment, jd);
        const Entity* c = CF::FindCenter(s);
        const double r[3] = { e.transform.position.x - c->transform.position.x, e.transform.position.y - c->transform.position.y,
            e.transform.position.z - c->transform.position.z };
        const double v[3] = { e.rigidBody->velocity[0], e.rigidBody->velocity[1], e.rigidBody->velocity[2] };
        CF::LocalToInertial(f, r, v, ri, vi);
    }

    double Dist(const double a[3], const double b[3])
    {
        return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
    }

    int Run(int, char**)
    {
        failures = 0;
        Scene live;
        if (!SceneSerializer::Load(live, "Scenes/ArtemisII/Kalkis.nscene", nullptr)) { std::printf("  Kalkis.nscene yok\n"); return 1; }
        {
            auto& list = live.Entities();
            list.erase(std::remove_if(list.begin(), list.end(), [](const Entity& e) {
                return e.name.rfind("Kanat", 0) == 0 || e.name.rfind("PITIPITIPIW", 0) == 0; }), list.end());
        }
        Entity* o = Named(live, "Orion");
        if (!o) return 1;
        NebulaApp::SceneRuntime rt;
        rt.Reset();
        rt.pilot.vehicle = o->id;
        NebulaApp::FrameInput input;
        const float dt = 1.0f / 60.0f;
        double t = 0.0;
        for (int frame = 0; frame < int(700.0f / dt); ++frame)
        {
            rt.Update(live, input, dt, nullptr);
            t = rt.physics.GetDiagnostics().time;
            if (rt.ascent.Status().phase == AscentPhase::Done && t > rt.ascent.Status().cutoffTime + 5.0) break;
        }
        std::printf("  kalkış koşuldu: t = %.1f s\n", t);
        o = Named(live, "Orion");
        const double jdLive = live.environment.epochJd + t / 86400.0;
        double r0[3], v0[3];
        Inertial(live, *o, jdLive, r0, v0);

        Scene next;
        if (!SceneSerializer::Load(next, "Scenes/Test/Yorunge.nscene", nullptr)) { std::printf("  Yorunge.nscene yok\n"); return 1; }
        const NebulaApp::HandoffResult h = NebulaApp::HandoffScene(live, t, next);
        Check(h.ok, "devir yapıldı", h.ok ? 1 : 0, 1);
        if (!h.ok) return 1;

        std::printf("[1] Orion'un durumu\n");
        Entity* no = Named(next, "Orion");
        double r1[3], v1[3];
        Inertial(next, *no, jdLive, r1, v1);
        Check(Dist(r0, r1) < 1.0, "eylemsiz konum farkı (m)", Dist(r0, r1), 1.0);
        Check(Dist(v0, v1) < 0.01, "eylemsiz hız farkı (m/s)", Dist(v0, v1), 0.01);

        std::printf("[2] Saat ve zamanlı içerik\n");
        const double launchJd = NebulaApp::JulianDateFromIso("2026-04-01T22:35:00Z");
        Check(std::fabs((next.environment.epochJd - live.environment.epochJd) * 86400.0) < 1e-3, "yeni çağ = canlı çağ (s)",
            (next.environment.epochJd - live.environment.epochJd) * 86400.0, 0.0);
        const Entity* wing = Named(next, "Kanat 1 kök");
        const double deployMet = wing ? (next.environment.epochJd - launchJd) * 86400.0 + wing->appendage->deployStart : -1.0;
        Check(std::fabs(deployMet - 1080.0) < 1.0, "kanat açılması görev saatinde (s, T+18 dk)", deployMet, 1080.0);

        std::printf("[3] Konuk Soyuz\n");
        const Entity* soyuz = nullptr;
        for (const Entity& e : next.Entities()) if (e.name == "PITIPITIPIW PIW PIW") soyuz = &e;   // lambalar ayrı varlık
        Check(soyuz != nullptr, "Soyuz yeni sahnede", soyuz ? 1 : 0, 1);
        if (soyuz)
        {
            double rs[3], vs[3];
            Inertial(next, *soyuz, jdLive, rs, vs);
            const double mu = CF::Attractors(next, jdLive)[0].gm;
            const double toMeet = 1260.0 - (jdLive - launchJd) * 86400.0;
            Kepler::State a0, b0, a1, b1;
            for (int k = 0; k < 3; ++k) { a0.r[k] = r1[k]; a0.v[k] = v1[k]; b0.r[k] = rs[k]; b0.v[k] = vs[k]; }
            Kepler::Propagate(mu, a0, toMeet, a1);
            Kepler::Propagate(mu, b0, toMeet, b1);
            const double d = Dist(a1.r, b1.r);
            Check(d > 150.0 && d < 400.0, "buluşmada Soyuz–Orion uzaklığı (m)", d, 250.0);
        }

        std::printf("[4] Devirden sonra benzetim\n");
        {
            Entity* n0 = Named(next, "Orion");
            const double alt0 = std::sqrt(r1[0] * r1[0] + r1[1] * r1[1] + r1[2] * r1[2]);
            NebulaApp::SceneRuntime rt2;
            rt2.Reset();
            rt2.pilot.vehicle = n0->id;
            rt2.physics.SetTime(t);
            for (int frame = 0; frame < 600; ++frame) rt2.Update(next, input, dt, nullptr);
            const double t2 = rt2.physics.GetDiagnostics().time - t;
            double r2[3], v2[3];
            Inertial(next, *Named(next, "Orion"), jdLive + t2 / 86400.0, r2, v2);
            const double alt2 = std::sqrt(r2[0] * r2[0] + r2[1] * r2[1] + r2[2] * r2[2]);
            // Yarıçapın 10 s'deki değişimi ikinci mertebeden: Δr ≈ v_r t + ½ (v_t²/r − μ/r²) t² (kutupsal ivme r̈ = r θ̇² − μ/r²).
            const double vr = (r1[0] * v1[0] + r1[1] * v1[1] + r1[2] * v1[2]) / alt0;
            const double v2n = v1[0] * v1[0] + v1[1] * v1[1] + v1[2] * v1[2];
            const double mu = CF::Attractors(next, jdLive)[0].gm;
            const double expected = vr * t2 + 0.5 * ((v2n - vr * vr) / alt0 - mu / (alt0 * alt0)) * t2 * t2;
            Check(std::fabs((alt2 - alt0) - expected) < 5.0, "yarıçap sürekliliği (m, iki cisim öngörüsünden sapma)", (alt2 - alt0) - expected, 5.0);
        }
        std::printf("[4b] Devirden sonra RCS: iticiler bağlı, dönme iticilerle durur\n");
        {
            Entity* n0 = Named(next, "Orion");
            int flames = 0;
            for (const Entity& e : next.Entities()) if (e.name == "Orion/alev") ++flames;
            Check(flames == 33, "Orion itici alevi (1 ana + 24 RCS + 8 yardımcı)", flames, 33);
            Check(std::fabs(n0->vehicle->spec.radius - 2.5) < 1e-9, "Orion eylemsizlik yarıçapı yörünge bölümünden (m)", n0->vehicle->spec.radius, 2.5);
            // Kendine bırakılmış dönme (0,02 rad/s ≈ 1,1°/s her eksende): yönelim tutma (SAS, varsayılan kip) yalnız RCS ile durdurur
            // ve tutulan yönelime döndürür. ICPS bağlıyken yunuslama/sapma ivmesi ~4·10⁻⁴ rad/s² (eylemsizlik ~3·10⁶ kg·m²).
            for (int k = 0; k < 3; ++k) n0->vehicle->state.omega[k] = (k == 1 ? -0.02 : 0.02);
            NebulaApp::SceneRuntime rt4;
            rt4.Reset();
            rt4.pilot.vehicle = n0->id;
            rt4.physics.SetTime(rt.physics.GetDiagnostics().time);
            float peakLevel = 0.0f;
            for (int frame = 0; frame < int(300.0f / dt); ++frame)
            {
                rt4.Update(next, input, dt, nullptr);
                for (float l : Named(next, "Orion")->vehicle->state.rcsLevels) peakLevel = std::max(peakLevel, l);
                if (frame % 1800 == 0)
                {
                    const VehicleComponent& q = *Named(next, "Orion")->vehicle;
                    std::printf("    t+%4.0f s: ω = (%.4f %.4f %.4f), kip %s, bağlı ilk kat %d\n", frame * dt, q.state.omega[0], q.state.omega[1],
                        q.state.omega[2], AttitudeModeName(rt4.pilot.mode), int(q.state.firstAttached));
                }
            }
            const VehicleComponent& v = *Named(next, "Orion")->vehicle;
            const double w = std::sqrt(v.state.omega[0] * v.state.omega[0] + v.state.omega[1] * v.state.omega[1] + v.state.omega[2] * v.state.omega[2]);
            Check(v.rcsEntities.size() == 24, "RCS eyleyicisi (itici varlığı)", double(v.rcsEntities.size()), 24);
            Check(peakLevel > 0.5f, "RCS iticileri ateşledi (en büyük düzey)", peakLevel, 0.5);
            Check(w < 5e-4, "300 s sonra açısal hız (rad/s; Orion + ICPS yığını, tork yalnız 220 N iticilerden)", w, 5e-4);
        }
        std::printf("[5] Devirden sonra uzun koşu (buluşma anını geçer: T+1300 s)\n");
        {
            Entity* n0 = Named(next, "Orion");
            NebulaApp::SceneRuntime rt3;
            rt3.Reset();
            rt3.pilot.vehicle = n0->id;
            rt3.physics.SetTime(rt.physics.GetDiagnostics().time);
            const double start = rt3.physics.GetDiagnostics().time;
            using Clock = std::chrono::steady_clock;
            const Clock::time_point a = Clock::now();
            auto seconds = [&]() { return std::chrono::duration<double>(Clock::now() - a).count(); };
            double lastReport = start;
            while (rt3.physics.GetDiagnostics().time < 1300.0)
            {
                rt3.Update(next, input, 0.05f, nullptr);
                const double now = rt3.physics.GetDiagnostics().time;
                if (now - lastReport >= 100.0)
                {
                    std::printf("    t = %.0f s, duvar %.1f s, varlık %zu\n", now, seconds(), next.Entities().size());
                    lastReport = now;
                }
            }
            const double wall = seconds();
            Check(wall < 60.0, "T+1300'e varış süresi (duvar saati, s)", wall, 60.0);
        }
        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(handoff, "Bölüm devri: Kalkış → Yörünge kesintisiz geçiş (durum, saat, konuk araç)", Run, true)
