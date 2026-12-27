// NebulaTests (artemis): Artemis II bölümleri oyunun gerçek yolunda, otonom denetimle (insanla aynı arayüz: ControlChannel).
//   - "Ay'a geçiş (TLI)": Scenes/ArtemisII/AyaGecis.nscene. Otonomi ileri yönelime döner, yanmayı yerberiden yanmanın yarısı
//     kadar önce başlatır, hedef özgül enerjiye (serbest dönüş çözümü; Apollo IGM'nin enerji kesmesi gibi) ulaşınca keser.
//     Sonlu yanma oyunun fiziğiyle (VehicleController + PhysicsWorld) yürür. Sonra yörünge N-cisim yayıcıyla Ay'a dek
//     sürülür: yakın geçiş bölümün başarı bandında (2 000–20 000 km) olmalı. Yanma süresi ve Δv NASA'nın 5 dk 49 s ve
//     388 m/s'siyle karşılaştırılır.
//   - "Ay yakın geçişi": Scenes/ArtemisII/AyYakinGecisi.nscene başlangıcında öngörülen geçiş hedef bandın dışında.
#include "TestRegistry.h"
#define NOMINMAX
#include <windows.h>
#include "Engine/Control/ControlChannel.h"
#include "Engine/Orbital/NBodyPropagator.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Physics/StandardAtmosphere.h"
#include "Engine/Vehicle/VehicleController.h"
#include "Engine/Vehicle/VehicleDynamics.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Engine/Vehicle/PilotAssist.h"
#include "../../example/AyGorevi/Tools/SceneBuilder/MissionScenes.h"
#include "Engine/Vehicle/AscentGuidance.h"
#include "Runtime/Scene/SceneRuntime.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
    using namespace Nebula;
    namespace CF = CelestialFrame;
    using Body = Ephemeris::Body;
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }
    double Norm(const double a[3]) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

    EntityId FindNamed(const Scene& s, const char* name)
    {
        for (const Entity& e : s.Entities()) if (e.name == name) return e.id;
        return 0;
    }

    // Aracın Dünya merkezli eylemsiz (J2000) durumu
    bool Inertial(const Scene& s, const Entity& e, double t, Orbital::CartesianState& out)
    {
        const double jd = CF::JulianDate(s.environment, t);
        double r[3], v[3];
        if (!CF::LocalState(s, e, jd, r, v)) return false;
        CF::LocalToInertial(CF::FrameAt(s.environment, jd), r, v, out.r, out.v);
        return true;
    }

    int Run([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
    {
        setvbuf(stdout, nullptr, _IONBF, 0);
        fails = 0;
        SetCurrentDirectoryA(argv[1]);
        const double mu = Ephemeris::Info(Body::Earth).gm, moonRadius = Ephemeris::Info(Body::Moon).radius;
        const NebulaApp::ArtemisTrajectory traj = NebulaApp::SolveArtemisTrajectory();
        Check(traj.ok, "serbest dönüş çözümü", traj.ok, 1);
        if (!traj.ok) return 1;
        const Orbital::NBodyPropagator prop = NebulaApp::ArtemisPropagator();

        // ---- U.S. Standard Atmosphere 1976 (NOAA-S/T 76-1562, Tablo I) ----
        {
            struct Row { double h, T, p, rho; };
            const Row rows[] = { { 0.0, 288.15, 101325.0, 1.2250 }, { 11000.0, 216.77, 22700.0, 0.36480 },
                { 20000.0, 216.65, 5529.3, 0.088910 }, { 50000.0, 270.65, 79.779, 1.0269e-3 }, { 86000.0, 186.87, 0.37338, 6.958e-6 } };
            double worst = 0.0;
            for (const Row& r : rows)
            {
                const StandardAtmosphere::Properties a = StandardAtmosphere::At(r.h);
                worst = std::fmax(worst, std::fabs(a.pressure / r.p - 1.0));
                worst = std::fmax(worst, std::fabs(a.density / r.rho - 1.0));
            }
            Check(worst < 3e-3, "standart atmosfer basınç ve yoğunluk (tabloya göre en büyük bağıl hata)", worst, 3e-3);
            const double r400 = StandardAtmosphere::At(400e3).density;
            Check(std::fabs(r400 / 2.803e-12 - 1.0) < 1e-6, "400 km yoğunluğu (kg/m³)", r400, 2.803e-12);
        }

        // ---- Kalkış: otonom tırmanma, oyun fiziğiyle MECO ve çekirdek ayrılmasına dek ----
        {
            // Sahne dosyasından (kaydetme/okuma da sınanır); yoksa hazır sahneden.
            Scene s;
            std::string loadError;
            if (!SceneSerializer::Load(s, "Scenes/ArtemisII/Kalkis.nscene", &loadError)) { std::printf("yük: %s\n", loadError.c_str()); return 1; }
            const EntityId orion = FindNamed(s, "Orion");
            Check(orion && s.Find(orion)->vehicle && s.Find(orion)->vehicle->ascent, "kalkış sahnesi: araç ve tırmanma programı", orion ? 1 : 0, 1);
            if (!orion) return 1;
            NebulaApp::SceneRuntime rt;
            rt.Reset();
            rt.pilot.vehicle = orion;
            NebulaApp::FrameInput input;
            // Kare süresi (s): "artemis --dt 0.04" ile oyundaki kare hızında denenir.
            const float dt = (argc >= 4 && std::string(argv[2]) == "--dt") ? float(std::atof(argv[3])) : 1.0f / 60.0f;
            {
                const Entity& o = *s.Find(orion);
                const double m0 = VehicleDynamics::TotalMass(o.vehicle->spec, VehicleDynamics::Initial(o.vehicle->spec, nullptr));
                std::printf("  kalkış kütlesi %.0f t (NASA 2 608 t), SRB son itkisi %.2f MN\n", m0 / 1000.0, o.vehicle->spec.stages[0].thrustEnd / 1e6);
            }
            double srbSep = -1.0, lasSep = -1.0, sajSep = -1.0, maxQ = 0.0, maxQTime = 0.0, maxAccel = 0.0;
            // Ayrılmış katlar (SceneRuntime yolu: ayırma motoru itkisi her karede uygulanmalı): LAS'ın araca göre en büyük
            // eksenel önü, SRB'nin 2 s sonraki yanal uzaklığı, temaslar.
            double lasLead = -1e9, srbLateral2 = 0.0;
            int stageContacts = 0;
            auto relative = [&](const Entity& o, const char* name, double& axial, double& lateral) {
                const EntityId id = FindNamed(s, name);
                if (!id) return false;
                const Entity& p = *s.Find(id);
                double R[9];
                VehicleDynamics::BodyToWorld(o.vehicle->state, R);
                const double d[3] = { p.transform.position.x - o.transform.position.x, p.transform.position.y - o.transform.position.y,
                    p.transform.position.z - o.transform.position.z };
                const double b[3] = { R[0] * d[0] + R[3] * d[1] + R[6] * d[2], R[1] * d[0] + R[4] * d[1] + R[7] * d[2], R[2] * d[0] + R[5] * d[1] + R[8] * d[2] };
                axial = b[1];
                lateral = std::hypot(b[0], b[2]);
                return true;
            };
            int lastStage = 0;
            AscentPhase lastPhase = AscentPhase::Idle;
            double vPrev = 0.0;
            for (int frame = 0; frame < int(700.0f / dt); ++frame)
            {
                rt.Update(s, input, dt, nullptr);
                const Entity& o = *s.Find(orion);
                const double t = rt.physics.GetDiagnostics().time;
                const AscentStatus& st = rt.ascent.Status();
                const int first = o.vehicle->state.firstAttached;
                if (first != lastStage)
                {
                    std::printf("  T+%6.1f s: kat ayrıldı → bağlı ilk kat %d, yükseklik %.1f km\n", t, first, o.vehicle->air.altitude / 1e3);
                    const std::string& gone = o.vehicle->spec.stages[lastStage].entity;
                    if (lastStage == 0) srbSep = t;
                    if (gone.rfind("Kaplama", 0) == 0) sajSep = t;
                    if (gone == "Kaçış kulesi") lasSep = t;
                    lastStage = first;
                }
                if (lasSep > 0.0 && t < lasSep + 8.0)
                {
                    double ax = 0.0, lat = 0.0;
                    if (relative(o, "Kaçış kulesi", ax, lat)) lasLead = std::fmax(lasLead, ax);
                }
                if (srbSep > 0.0 && srbLateral2 == 0.0 && t >= srbSep + 2.0)
                {
                    double ax = 0.0, lat = 0.0;
                    if (relative(o, "SRB sol", ax, lat)) srbLateral2 = lat;
                }
                if (frame == int(10.0f / dt))
                {
                    // Egzoz dumanı (ExhaustEffects): T+10 s'de iz ve yer bulutu var, değerler sonlu.
                    const auto& items = s.particles.Items();
                    bool finite = !items.empty();
                    double maxTau = 0.0;
                    for (const Particle& p : items)
                    {
                        const double v[] = { p.position[0], p.position[1], p.position[2], p.velocity[0], p.velocity[1], p.velocity[2],
                            p.air[0], p.air[1], p.air[2], p.life, p.tau, p.radius, p.diffusion, p.opticalDepth, p.color[0] };
                        for (double x : v) finite = finite && std::isfinite(x);
                        maxTau = std::fmax(maxTau, p.opticalDepth);
                    }
                    if (!items.empty())
                    {
                        const Particle& q = items.back();
                        const Entity& ov = *s.Find(orion);
                        const double* vv = ov.rigidBody->velocity;
                        const double vn = std::sqrt(vv[0] * vv[0] + vv[1] * vv[1] + vv[2] * vv[2]);
                        double below = 0.0;
                        for (int k = 0; k < 3; ++k) below += (q.position[k] - ((&ov.transform.position.x)[k])) * vv[k] / vn;
                        Check(below < -20.0, "egzoz dumanı aracın arkasında (hız yönünde uzaklık, m)", below, -20.0);
                        std::printf("  duman: %zu parçacık, en son: r0 %.1f m, K %.1f m²/s, τ0 %.1f, ömür %.0f s, v %.0f m/s, hava %.1f m/s\n", items.size(),
                            q.radius, q.diffusion, q.opticalDepth, q.life, std::sqrt(q.velocity[0] * q.velocity[0] + q.velocity[1] * q.velocity[1] + q.velocity[2] * q.velocity[2]),
                            std::sqrt(q.air[0] * q.air[0] + q.air[1] * q.air[1] + q.air[2] * q.air[2]));
                    }
                    Check(finite, "egzoz dumanı parçacıkları var ve sonlu (T+10 s)", double(items.size()), maxTau);
                }
                if (st.phase != lastPhase)
                {
                    std::printf("  T+%6.1f s: %s\n", t, AscentPhaseName(st.phase));
                    lastPhase = st.phase;
                }
                if (o.vehicle->air.valid && o.vehicle->air.dynamicPressure > maxQ) { maxQ = o.vehicle->air.dynamicPressure; maxQTime = t; }
                Orbital::CartesianState x;
                Inertial(s, o, t, x);
                const double vn = Norm(x.v);
                if (frame > 0 && st.phase != AscentPhase::Coast && st.phase != AscentPhase::Done) maxAccel = std::fmax(maxAccel, (vn - vPrev) / dt);
                vPrev = vn;
                if (frame % int(30.0f / dt) == 0)
                    std::printf("    T+%5.0f s  %-20s h %7.1f km  v %7.1f m/s  q %6.1f kPa  M %5.2f  yunuslama %5.1f°  kütle %7.1f t  tgo %5.0f s\n", t,
                        AscentPhaseName(st.phase), o.vehicle->air.altitude / 1e3, vn, o.vehicle->air.dynamicPressure / 1e3, o.vehicle->air.mach,
                        st.pitchDeg, o.rigidBody->mass / 1e3, st.timeToGo);
                if (st.phase == AscentPhase::Done || st.phase == AscentPhase::Failed) break;
            }
            const AscentStatus& st = rt.ascent.Status();
            const Entity& o = *s.Find(orion);
            Orbital::CartesianState x;
            Inertial(s, o, rt.physics.GetDiagnostics().time, x);
            const double r = Norm(x.r), v2 = Norm(x.v) * Norm(x.v);
            const double a = 1.0 / (2.0 / r - v2 / mu);
            double h[3] = { x.r[1] * x.v[2] - x.r[2] * x.v[1], x.r[2] * x.v[0] - x.r[0] * x.v[2], x.r[0] * x.v[1] - x.r[1] * x.v[0] };
            const double e = std::sqrt(std::fmax(0.0, 1.0 - Norm(h) * Norm(h) / (mu * a)));
            const double pe = (a * (1.0 - e) - 6378137.0) / 1e3, ap = (a * (1.0 + e) - 6378137.0) / 1e3;
            const double inc = std::acos(h[2] / Norm(h)) * 57.29577951308232;
            std::printf("  MECO T+%.1f s (NASA 8:01 = 481 s), SRB ayrılması T+%.1f s (NASA 2:09), kaplamalar T+%.1f s (NASA 3:13), LAS T+%.1f s (NASA 3:30)\n",
                st.cutoffTime, srbSep, sajSep, lasSep);
            std::printf("  en büyük dinamik basınç %.1f kPa (T+%.0f s), en büyük ivme %.2f g\n", maxQ / 1e3, maxQTime, maxAccel / 9.80665);
            std::printf("  ilk yörünge %.1f × %.1f km, eğim %.2f° (NASA 27,9 × 2 220,9 km)\n", pe, ap, inc);
            Check(st.phase == AscentPhase::Done, "güdüm MECO ve çekirdek ayrılmasını tamamladı", double(int(st.phase)), double(int(AscentPhase::Done)));
            Check(std::fabs(srbSep - 129.0) < 15.0, "SRB ayrılma anı (s)", srbSep, 129);
            Check(std::fabs(sajSep - 193.0) < 5.0, "servis modülü kaplamaları atılma anı (s)", sajSep, 193);
            Check(std::fabs(lasSep - 210.0) < 5.0, "LAS atılma anı (s)", lasSep, 210);
            for (const FreeStageState& fs : o.vehicle->freeStages) stageContacts += fs.contacts;
            // LAS: atma motoru 178 kN / 7 711 kg = 23 m/s², yığın ~12,6 m/s² → 1,5 s'de ~15 m/s bağıl, önde ≥ 20 m (bağlıyken 9,9 m).
            Check(lasLead > 20.0, "LAS atma motoruyla araçtan öne çıkar (eksenel, m)", lasLead, 20.0);
            // SRB: 8 × 89 kN × 0,8 s / 98 t ≈ 5,8 m/s yanal → 2 s'de bağlı konumdan (6,4 m) en az ~5 m uzak.
            Check(srbLateral2 > 11.0, "SRB ayırma motorlarıyla yana açılır (2 s sonra yanal, m)", srbLateral2, 11.0);
            Check(stageContacts == 0, "ayrılan katlar araca çarpmaz (temas sayısı)", stageContacts, 0);
            Check(std::fabs(st.cutoffTime - 481.0) < 40.0, "MECO anı (s)", st.cutoffTime, 481);
            Check(std::fabs(pe - 27.91) < 10.0, "yerberi (km)", pe, 27.91);
            Check(std::fabs(ap - 2220.9) < 50.0, "yeröte (km)", ap, 2220.9);
        }

        // ---- Yörünge: ICPS yerberi ve yeröte yükseltme (otonom apsis manevraları), Orion ayrılması ----
        {
            Scene s;
            std::string err;
            if (!SceneSerializer::Load(s, "Scenes/Test/Yorunge.nscene", &err)) { std::printf("yük: %s\n", err.c_str()); return 1; }
            const EntityId orion = FindNamed(s, "Orion");
            Check(orion && s.Find(orion)->vehicle && s.Find(orion)->vehicle->maneuvers, "yörünge sahnesi: araç ve manevra programı", orion ? 1 : 0, 1);
            if (!orion) return 1;
            NebulaApp::SceneRuntime rt;
            rt.Reset();
            rt.pilot.vehicle = orion;
            NebulaApp::FrameInput input;
            const float dt = 1.0f / 60.0f;
            double burnStart[2] = { -1.0, -1.0 }, burnEnd[2] = { -1.0, -1.0 }, sepTime = -1.0;
            ManeuverPhase last = ManeuverPhase::Idle;
            // Süzülüşte 50× (fiziksel kademe): manevra yanmaya yaklaşınca kendisi yavaşlatır.
            for (int frame = 0; frame < 60 * 3600; ++frame)
            {
                const ManeuverStatus& st = rt.maneuver.Status();
                if (st.phase == ManeuverPhase::Coast && rt.timeWarp.Rate() < 50.0 && st.timeToBurn > 600.0) rt.timeWarp.Increase(s, rt.physics);
                rt.Update(s, input, dt, nullptr);
                const double t = rt.physics.GetDiagnostics().time;
                const ManeuverStatus& now = rt.maneuver.Status();
                if (now.phase != last)
                {
                    std::printf("  t=%8.1f s: %-22s yerberi %7.1f km  yeröte %8.1f km  Δv %6.1f m/s  yanma %5.0f s\n", t, ManeuverPhaseName(now.phase),
                        now.periapsisAltitude / 1e3, now.apoapsisAltitude / 1e3, now.deltaV, now.burnDuration);
                    if (now.phase == ManeuverPhase::Burn && now.burn < 2) burnStart[now.burn] = t;
                    if (last == ManeuverPhase::Burn && now.completedBurns >= 1 && now.completedBurns <= 2) burnEnd[now.completedBurns - 1] = t;
                    if (now.phase == ManeuverPhase::Done) sepTime = t;
                    last = now.phase;
                }
                if (now.phase == ManeuverPhase::Done || now.phase == ManeuverPhase::Failed) break;
            }
            const ManeuverStatus& st = rt.maneuver.Status();
            std::printf("  yerberi yükseltme %.0f s, yeröte yükseltme %.0f s (NASA ~18 dk); ayrılma t=%.0f s; yörünge %.1f × %.0f km\n",
                burnEnd[0] - burnStart[0], burnEnd[1] - burnStart[1], sepTime, st.periapsisAltitude / 1e3, st.apoapsisAltitude / 1e3);
            Check(st.phase == ManeuverPhase::Done && st.completedBurns == 2, "iki yanma ve ayrılma tamamlandı", st.completedBurns, 2);
            Check(std::fabs(st.periapsisAltitude - NebulaApp::ArtemisHeoPerigee) < 20e3, "yerberi (km)", st.periapsisAltitude / 1e3, 185);
            Check(std::fabs(st.apoapsisAltitude - NebulaApp::ArtemisHeoApogee) < 1500e3, "yeröte (km)", st.apoapsisAltitude / 1e3, 70000);
            Check(std::fabs(burnEnd[1] - burnStart[1] - 1080.0) < 240.0, "yeröte yükseltme süresi NASA'ya yakın (s)", burnEnd[1] - burnStart[1], 1080);
            const Entity& o = *s.Find(orion);
            Check(o.vehicle->state.firstAttached >= int(o.vehicle->spec.stages.size()), "ICPS ayrıldı", o.vehicle->state.firstAttached, int(o.vehicle->spec.stages.size()));
        }

        // ---- Dönüş: RTC-3, servis modülü ayrılması, ince ayar, giriş arayüzü (oyun fiziği) ----
        {
            Scene s;
            std::string err;
            if (!SceneSerializer::Load(s, "Scenes/ArtemisII/Donus.nscene", &err)) { std::printf("yük: %s\n", err.c_str()); return 1; }
            const EntityId orion = FindNamed(s, "Orion");
            Check(orion && s.Find(orion)->vehicle && s.Find(orion)->vehicle->entry, "dönüş sahnesi: kapsül ve giriş programı", orion ? 1 : 0, 1);
            if (!orion) return 1;
            NebulaApp::SceneRuntime rt;
            rt.Reset();
            rt.pilot.vehicle = orion;
            NebulaApp::FrameInput input;
            const float dt = 1.0f / 60.0f;
            const double rEI = 6378137.0 + 121920.0;
            EntryPhase last = EntryPhase::Idle;
            double fpa = 0.0, speed = 0.0, eiTime = -1.0, sepTime = -1.0, startFpa = 0.0, rtcFpa = 0.0;
            for (int frame = 0; frame < 60 * 3600; ++frame)
            {
                const EntryStatus& st = rt.entry.Status();
                // Süzülüşte 100× (fiziksel): beceri olaylara yaklaşınca kendisi yavaşlatır.
                if ((st.phase == EntryPhase::AwaitSeparation || st.phase == EntryPhase::Coast) && rt.timeWarp.Rate() < 100.0 && frame % 4 == 0)
                    rt.timeWarp.Increase(s, rt.physics);
                rt.Update(s, input, dt, nullptr);
                const double t = rt.physics.GetDiagnostics().time;
                const EntryStatus& now = rt.entry.Status();
                if (frame == 1) startFpa = now.prediction.fpaDeg;
                if (now.phase != last)
                {
                    std::printf("  t=%8.1f s: %-30s öngörülen γ %7.3f°  EI'ye %7.0f s  Δv %.2f m/s\n", t, EntryPhaseName(now.phase),
                        now.prediction.fpaDeg, now.prediction.timeToInterface, now.correctionDv);
                    if (last == EntryPhase::Burn) rtcFpa = now.prediction.fpaDeg;
                    last = now.phase;
                }
                if (now.separated && sepTime < 0.0) sepTime = t;
                Orbital::CartesianState x;
                Inertial(s, *s.Find(orion), t, x);
                if (Norm(x.r) <= rEI)
                {
                    eiTime = t;
                    speed = Norm(x.v);
                    fpa = std::asin((x.r[0] * x.v[0] + x.r[1] * x.v[1] + x.r[2] * x.v[2]) / (Norm(x.r) * speed)) * 57.29577951308232;
                    break;
                }
            }
            const Entity& o = *s.Find(orion);
            std::printf("  başta öngörülen γ %.2f°, RTC-3 sonrası %.3f°; SM ayrılması EI − %.0f s; EI'de γ %.3f°, hız %.0f m/s (t=%.0f s)\n",
                startFpa, rtcFpa, eiTime - sepTime, fpa, speed, eiTime);
            {
                const double jd = CF::JulianDate(s.environment, eiTime);
                const double minutes = (jd - 2461141.0 - 0.5) * 1440.0;   // 11 Nisan 2026 00:00 UTC'ye göre
                std::printf("  EI anı 10 Nisan %02d:%02d UTC (NASA 23:53)\n", int(24 * 60 + minutes) / 60 % 24, int(24 * 60 + minutes) % 60);
            }
            Check(eiTime > 0.0, "giriş arayüzüne varıldı", eiTime, 0);
            Check(std::fabs(fpa - NebulaApp::ArtemisEntryFpaDeg) < 0.1, "EI uçuş yolu açısı hedefte (°)", fpa, NebulaApp::ArtemisEntryFpaDeg);
            Check(std::fabs(eiTime - sepTime - 1200.0) < 120.0, "SM ayrılması EI'den ~20 dk önce (s)", eiTime - sepTime, 1200);
            Check(o.vehicle->state.firstAttached >= int(o.vehicle->spec.stages.size()), "servis modülü ve kanatlar ayrıldı", o.vehicle->state.firstAttached, int(o.vehicle->spec.stages.size()));
            Check(std::fabs(speed - 11000.0) < 300.0, "EI hızı ay dönüşü düzeyinde (m/s)", speed, 11000);
        }

        // ---- TLI ----
        {
            Scene s;
            std::string err;
            if (!SceneSerializer::Load(s, "Scenes/ArtemisII/AyaGecis.nscene", &err)) { std::printf("yük: %s\n", err.c_str()); return 1; }
            const EntityId orion = FindNamed(s, "Orion");
            Check(orion && s.Find(orion)->vehicle, "Orion motor aracı", orion ? 1 : 0, 1);
            if (!orion) return 1;
            s.Find(orion)->vehicle->maneuvers.reset();   // bu bölüm dış otonomiyi sınar; motorun kendi programı `transfer` testinde
            NebulaApp::SceneRuntime rt;
            rt.Reset();
            rt.pilot.vehicle = orion;
            rt.control.SetController(ControlSource::Autonomy);   // sürekli girdiler (gaz) otonomiden
            NebulaApp::FrameInput input;
            const float dt = 1.0f / 60.0f;
            const double vt = Norm(traj.solution.postBurn.v), rt0 = Norm(traj.solution.postBurn.r);
            const double targetEnergy = 0.5 * vt * vt - mu / rt0;
            // Yanmanın başı: sahne t = 0 yerberiden 900 + 174,5 s önce; yanma yerberiye 174,5 s kala başlar.
            constexpr double BurnStart = 900.0;
            {
                VehicleCommand c;
                c.attitudeMode = static_cast<int>(AttitudeMode::Prograde);
                rt.control.Submit(ControlSource::Autonomy, c);
                rt.Update(s, input, dt, nullptr);
            }
            const double fuel0 = s.Find(orion)->vehicle->state.fuel, mass0 = s.Find(orion)->rigidBody->mass;
            double burnBegin = -1.0, burnEnd = -1.0, energy = 0.0;
            for (int frame = 0; frame < 60 * 2400 && burnEnd < 0.0; ++frame)
            {
                const double t = rt.physics.GetDiagnostics().time;
                Orbital::CartesianState x;
                Inertial(s, *s.Find(orion), t, x);
                energy = 0.5 * Norm(x.v) * Norm(x.v) - mu / Norm(x.r);
                VehicleCommand c;
                if (t >= BurnStart)
                {
                    if (burnBegin < 0.0) burnBegin = t;
                    if (energy >= targetEnergy) burnEnd = t;
                    else c.throttle = 1.0f;
                }
                rt.control.Submit(ControlSource::Autonomy, c);
                rt.Update(s, input, dt, nullptr);
            }
            const Entity& o = *s.Find(orion);
            const double used = fuel0 - o.vehicle->state.fuel;
            const double dv = 316.0 * 9.80665 * std::log(mass0 / (mass0 - used));
            std::printf("  TLI: yanma %.0f s (NASA 349 s), yakıt %.0f kg, Δv %.1f m/s (NASA 388 m/s)\n", burnEnd - burnBegin, used, dv);
            Check(burnEnd > 0.0, "yanma hedef enerjide kesildi", burnEnd, 0);
            Check(std::fabs(burnEnd - burnBegin - 349.0) < 40.0, "yanma süresi NASA'ya yakın (s)", burnEnd - burnBegin, 349);
            Check(std::fabs(dv - 388.0) < 30.0, "TLI Δv NASA'ya yakın (m/s)", dv, 388);
            // Yanmadan sonra: oyunun durumu → Ay'a en yakın (N-cisim)
            Orbital::CartesianState x;
            const double t = rt.physics.GetDiagnostics().time;
            Inertial(s, o, t, x);
            const double jd = CF::JulianDate(s.environment, t);
            const Orbital::Approach a = prop.ClosestApproach(jd, x, jd + 6.0, Body::Moon);
            const double alt = (a.distance - moonRadius) / 1e3;
            std::printf("  yanmadan sonra öngörülen yakın geçiş %.0f km, hedef andan %.2f saat farkla\n", alt, (a.jd - traj.target.jdClosest) * 24.0);
            Check(a.found && alt > 2000.0 && alt < 20000.0, "Ay yakın geçişi bölümün başarı bandında (km)", alt, 6544);
        }

        // ---- Ay yakın geçişi: başlangıç ----
        {
            Scene s;
            std::string err;
            if (!SceneSerializer::Load(s, "Scenes/ArtemisII/AyYakinGecisi.nscene", &err)) { std::printf("yük: %s\n", err.c_str()); return 1; }
            const Entity* o = s.Find(FindNamed(s, "Orion"));
            Orbital::CartesianState x;
            Check(o && Inertial(s, *o, 0.0, x), "Orion durumu", o ? 1 : 0, 1);
            const double jd = s.environment.epochJd;
            const Orbital::Approach a = prop.ClosestApproach(jd, x, jd + 2.0, Body::Moon);
            const double alt = (a.distance - moonRadius) / 1e3;
            std::printf("  bölüm başında öngörülen yakın geçiş %.0f km (hedef 6 000–7 100), %.1f saat sonra\n", alt, (a.jd - jd) * 24.0);
            Check(a.found && (alt < 6000.0 || alt > 7100.0) && alt > 1000.0, "başlangıçta düzeltme gerekir, çarpma yok (km)", alt, 6544);
        }

        std::printf("\nSonuç: %s (%d hata)\n", fails == 0 ? "TAMAM" : "BAŞARISIZ", fails);
        return fails == 0 ? 0 : 1;
    }
}

NEBULA_TEST(artemis, "Artemis II bölümleri: standart atmosfer, otonom kalkış, yerberi/yeröte yükseltme TLI ve dönüş/SM ayrılması (oyun fiziği), Ay yakın geçişi başlangıcı", Run, false)
