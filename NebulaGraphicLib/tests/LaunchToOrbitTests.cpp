// NebulaTests (launchtoorbit): Artemis II'nin ilk bölümü tek sahnedir (Scenes/ArtemisII/Kalkis.nscene). Kalkıştan Orion'un
// ICPS'ten ayrılmasına dek oyun fiziğiyle koşulur:
//  [1] Kanatlar ve konuk araç baştan sahnededir; uçuş boyunca varlık sayısı artmaz (hiçbir şey sonradan belirmez).
//  [2] Tırmanış, yerberi ve yeröte yükseltme ile ayrılma başarı bandında; çekirdek kat ayrılınca StageSpec::after uygulanır.
//  [3] Konuk atmosfere girmez; Orion'la süzülüşte bir kez, gündüz tarafında birkaç dakika karşılaşır; hedef listesinde yoktur.
//  [4] Sonraki bölüme (TLI) kesintisiz devir yeni varlık eklemez; varılan yörüngenin yerberisinden Ay'a gidilebilir.
// "--dt <s>": başka kare süresiyle (oyundaki kare hızı). Varsayılan 1/60 s. Güdüm motoru zamanlı keser (Vehicle/BurnCutoff.h):
// kat ayırma ve yön komutları fizik saatinin sabit çevrimindedir (SceneRuntime::GuidanceStep): yörünge ve konuğun uzaklığı bütün
// kare hızlarında aynıdır. Kısa karşılaştırma: framerate testi.
#include "TestRegistry.h"
#include "../../example/AyGorevi/Tools/SceneBuilder/MissionScenes.h"
#include "Engine/Orbital/NBodyPropagator.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Engine/Vehicle/AscentGuidance.h"
#include "Runtime/Scene/SceneHandoff.h"
#include "Runtime/Scene/SceneRuntime.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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

    const Entity* Named(const Scene& s, const char* name)
    {
        for (const Entity& e : s.Entities()) if (e.name == name) return &e;
        return nullptr;
    }

    double Distance(const Geometry::DVec3& a, const Geometry::DVec3& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

    int Run(int argc, char** argv)
    {
        failures = 0;
        const float dt = (argc >= 4 && std::string(argv[2]) == "--dt") ? static_cast<float>(std::atof(argv[3])) : 1.0f / 60.0f;
        constexpr const char* Guest = "PITIPITIPIW PIW PIW";
        constexpr double EarthRadius = 6378137.0;
        Scene s;
        std::string error;
        if (!SceneSerializer::Load(s, "Scenes/ArtemisII/Kalkis.nscene", &error)) { std::printf("  %s\n", error.c_str()); return 1; }

        std::printf("[1] Başlangıç\n");
        int wings = 0;
        for (const Entity& e : s.Entities()) if (e.appendage && e.name.rfind("Kanat", 0) == 0) ++wings;
        Check(wings == 12, "katlı kanat parçaları (4 × 3)", wings, 12);
        Check(Named(s, Guest) != nullptr, "konuk araç baştan sahnede", Named(s, Guest) ? 1 : 0, 1);
        const Entity* o = Named(s, "Orion");
        if (!o || !o->vehicle || !Named(s, Guest) || !Named(s, "Dünya")) { Check(false, "Orion, konuk ve Dünya sahnede", 0, 1); return 1; }
        const EntityId orion = o->id, guest = Named(s, Guest)->id, earth = Named(s, "Dünya")->id;
        const size_t initial = s.Entities().size();

        NebulaApp::SceneRuntime rt;
        rt.Reset();
        rt.pilot.vehicle = orion;
        NebulaApp::FrameInput input;
        size_t most = initial;
        double guestLowest = 1e12, closeTime = 0.0, previousT = 0.0, sunHeight = -2.0, nearest = 1e12, nearestTime = 0.0, nextReport = 600.0, t = 0.0, radiusAfter = 0.0;
        double coastStart = -1.0;
        int completed = 0;
        long flameFrames = 0;
        double insertionApogee = 0.0;
        ManeuverPhase last = ManeuverPhase::Idle;
        // Üst sınır 3 saatlik görev süresi: son yanma NASA'da T+1 sa 48 dk'da, ayrılma 300 s sonra.
        for (long frame = 0; frame < static_cast<long>(3600.0f / dt) && t < 3.0 * 3600.0; ++frame)
        {
            const ManeuverStatus& before = rt.maneuver.Status();
            if (before.phase == ManeuverPhase::Coast && rt.timeWarp.Rate() < 50.0 && before.timeToBurn > 600.0) rt.timeWarp.Increase(s, rt.physics);
            rt.Update(s, input, dt, nullptr);
            t = rt.physics.GetDiagnostics().time;
            most = std::max(most, s.Entities().size());
            const Entity& v = *s.Find(orion);
            const Entity& g = *s.Find(guest);
            const Geometry::DVec3 c = s.Find(earth)->transform.position;
            guestLowest = std::min(guestLowest, Distance(g.transform.position, c) - EarthRadius);
            const double d = Distance(g.transform.position, v.transform.position);
            if (d < 600.0) closeTime += t - previousT;
            previousT = t;
            if (d < nearest)
            {
                nearest = d;
                nearestTime = t;
                const double az = s.environment.sunAzimuthDeg * 0.017453292519943295, el = s.environment.sunElevationDeg * 0.017453292519943295;
                const Geometry::DVec3 p = v.transform.position;
                sunHeight = ((p.x - c.x) * std::cos(el) * std::sin(az) + (p.y - c.y) * std::sin(el) + (p.z - c.z) * std::cos(el) * std::cos(az)) / Distance(p, c);
            }
            const ManeuverStatus& now = rt.maneuver.Status();
            if (now.phase == ManeuverPhase::Burn)
                if (const Entity* flame = Named(s, "ICPS/alev"); flame && flame->meshRenderer && flame->meshRenderer->visible) ++flameFrames;
            if (now.phase != last)
            {
                std::printf("    T+%7.1f s: %-22s yerberi %7.1f km  yeröte %8.1f km  konuk %.0f m\n", t, ManeuverPhaseName(now.phase),
                    now.periapsisAltitude / 1e3, now.apoapsisAltitude / 1e3, d);
                if (coastStart < 0.0) { coastStart = t; radiusAfter = v.vehicle->spec.radius; }
                last = now.phase;
            }
            if (now.completedBurns != completed)
            {
                completed = now.completedBurns;
                if (completed == 1) { insertionApogee = now.apoapsisAltitude; }
            }
            if (t >= nextReport) { std::printf("    T+%7.0f s: konuk uzaklığı %.0f m\n", t, d); nextReport += 600.0; }
            if (now.phase == ManeuverPhase::Done || now.phase == ManeuverPhase::Failed || rt.ascent.Status().phase == AscentPhase::Failed) break;
        }
        const ManeuverStatus& st = rt.maneuver.Status();
        const Entity& v = *s.Find(orion);
        Check(most == initial, "uçuş boyunca varlık eklenmedi (en çok)", static_cast<double>(most), static_cast<double>(initial));

        std::printf("[2] Kalkıştan ayrılmaya\n");
        Check(st.phase == ManeuverPhase::Done && st.completedBurns == 2, "iki yanma ve ICPS ayrılması (yanma sayısı)", st.completedBurns, 2);
        Check(std::fabs(st.periapsisAltitude - 185e3) < 20e3, "yerberi (km)", st.periapsisAltitude / 1e3, 185);
        Check(std::fabs(st.apoapsisAltitude - 70000e3) < 1500e3, "yeröte (km)", st.apoapsisAltitude / 1e3, 70000);
        Check(std::fabs(insertionApogee - 2210.55e3) < 0.5e3, "tırmanışın yerötesi, bütün kare hızlarında aynı (km)", insertionApogee / 1e3, 2210.55);
        Check(std::fabs(radiusAfter - 2.5) < 1e-9, "çekirdek kat ayrılınca Orion'un eylemsizlik yarıçapı (m)", radiusAfter, 2.5);
        Check(v.vehicle->chaseAxes && v.vehicle->configuration == 1, "takip kamerası bir kez yeniden kuruldu", v.vehicle->configuration, 1);

        Check(flameFrames > 0, "yanmada ICPS motorunun alevi görünür (kare)", static_cast<double>(flameFrames), 1);

        std::printf("[3] Konuk araç\n");
        Check(guestLowest > 150e3, "en alçak yüksekliği (km)", guestLowest / 1e3, 150);
        Check(std::fabs(nearest - 120.0) < 40.0, "karşılaşmada en yakın uzaklık (m)", nearest, 120);
        Check(closeTime > 120.0 && closeTime < 360.0, "600 m'den yakın geçen süre (s)", closeTime, 240);
        Check(sunHeight > 0.2, "karşılaşma gündüz tarafında (Güneş yüksekliğinin sinüsü)", sunHeight, 0.2);
        Check(!s.Find(guest)->marker, "konuğun işareti yok (hedef listesine ve yörünge çizgilerine girmez)", s.Find(guest)->marker ? 1 : 0, 0);
        std::printf("    en yakın %.0f m, T+%.0f s\n", nearest, nearestTime);

        std::printf("[4] Sonraki bölüme devir\n");
        Scene next;
        if (!SceneSerializer::Load(next, "Scenes/ArtemisII/AyaGecis.nscene", &error)) { std::printf("  %s\n", error.c_str()); return 1; }
        const NebulaApp::HandoffResult h = NebulaApp::HandoffScene(s, t, next);
        Check(h.ok, "devir yapıldı", h.ok ? 1 : 0, 1);
        for (size_t i = s.Entities().size(); i < next.Entities().size(); ++i) std::printf("    eklenen: %s\n", next.Entities()[i].name.c_str());
        Check(next.Entities().size() == s.Entities().size(), "devirde varlık eklenmedi", static_cast<double>(next.Entities().size()),
            static_cast<double>(s.Entities().size()));
        {
            // N-cisim: ayrılmadan sonraki yerberide (~24 saat) ileri yönde Δv; Ay'a en yakın geçiş bölümün bandında (2 000–20 000 km) olabilmeli.
            const Orbital::NBodyPropagator p = NebulaApp::ArtemisPropagator();
            const double jd = CF::JulianDate(s.environment, t);
            double r[3], w[3], perigee = -1.0;
            Orbital::CartesianState x;
            CF::LocalState(s, *s.Find(orion), jd, r, w);
            CF::LocalToInertial(CF::FrameAt(s.environment, jd), r, w, x.r, x.v);
            double lastRadial = 1.0;
            p.PropagateSeconds(jd, x, 30.0 * 3600.0, [&](double seconds, const Orbital::CartesianState& q) {
                const double radial = q.r[0] * q.v[0] + q.r[1] * q.v[1] + q.r[2] * q.v[2];
                const bool found = seconds > 12.0 * 3600.0 && lastRadial < 0.0 && radial >= 0.0;
                lastRadial = radial;
                if (found) { perigee = seconds; x = q; }
                return !found;
            });
            double best = 1e12, bestDv = 0.0;
            if (perigee > 0.0)
                for (double dv = 370.0; dv <= 410.0; dv += 1.0)
                {
                    Orbital::CartesianState y = x;
                    const double n = std::hypot(x.v[0], x.v[1], x.v[2]);
                    for (int k = 0; k < 3; ++k) y.v[k] += dv * x.v[k] / n;
                    const double jd1 = jd + perigee / 86400.0;
                    const Orbital::Approach a = p.ClosestApproach(jd1, y, jd1 + 7.0, Ephemeris::Body::Moon);
                    const double altitude = a.distance - Ephemeris::Info(Ephemeris::Body::Moon).radius;
                    if (a.found && std::fabs(altitude - 6544e3) < std::fabs(best - 6544e3)) { best = altitude; bestDv = dv; }
                }
            std::printf("    sonraki yerberi T+%.2f sa (NASA TLI 25,2 sa); Δv %.0f m/s ile Ay'a en yakın %.0f km\n", (t + perigee) / 3600.0, bestDv, best / 1e3);
            Check(best > 2000e3 && best < 20000e3, "canlı yörüngeden Ay yakın geçişi (km)", best / 1e3, 6544);
        }
        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(launchtoorbit, "Artemis II ilk bölüm: kalkış ve yörünge tek sahnede, hiçbir nesne sonradan belirmez", Run, true)
