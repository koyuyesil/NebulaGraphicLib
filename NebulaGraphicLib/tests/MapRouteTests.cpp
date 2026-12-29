// NebulaTests (maproute): harita görünümünün rota öngörüsü ve odak seçimi, Scenes/ArtemisII/AyaGecis.nscene üzerinde.
//   - Yanmadan önce planlanan yol: ayrılış, Ay'ın yanından geçiş (hedef 6 544 km), Dünya'ya dönüş; Ay geçiş anındaki yerinde.
//   - Yanmadan sonra itkisiz yolun öngörüsü aynı geçişi verir; öngörü yalnız gerektiğinde yeniden çözülür.
//   - Çizginin ara değeri N-cisim yayılımıyla örtüşür, araç çizginin üstündedir; ateşlemede ve yanma sürerken çizgi sıçramaz.
//   - Alçak yörüngede (Test/Yorunge) öngörü yoktur (konik yeter).
//   - Odak: PageDown bütün gök cisimlerini ve aracı dolaşır, kamera seçilen cismi izler; Tab hedefi/yörünge seçeneği geri döner.
#include "TestRegistry.h"
#include "Engine/Control/KeyLayout.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Physics/Ephemeris.h"
#include "Engine/Physics/TrajectoryForecast.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Runtime/Camera/MapView.h"
#include "Runtime/Scene/SceneRuntime.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>

namespace
{
    using namespace Nebula;
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }
    EntityId Named(const Scene& s, const char* name)
    {
        for (const Entity& e : s.Entities()) if (e.name == name) return e.id;
        return InvalidEntity;
    }
    double Len(const double a[3]) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

    ForecastImpulse Plan(const NebulaApp::SceneRuntime& rt)
    {
        ForecastImpulse i;
        const ManeuverStatus& m = rt.maneuver.Status();
        if (!rt.maneuver.Active() || m.impulseTime < 0.0) return i;
        i.time = std::max(m.impulseTime, rt.physics.GetDiagnostics().time);
        for (int k = 0; k < 3; ++k) i.dv[k] = m.impulse[k];
        return i;
    }

    // q noktasının yola en kısa uzaklığı (t çevresinde ± 20 000 s aranır).
    double OffPath(const TrajectoryForecast& f, double t, const double q[3])
    {
        double lo = std::max(f.knots.front().time, t - 20000.0), hi = t + 20000.0, best = 1e300;
        for (int pass = 0; pass < 4; ++pass)
        {
            const double step = (hi - lo) / 200.0;
            double at = lo;
            for (int i = 0; i <= 200; ++i)
            {
                double r[3];
                f.Position(lo + i * step, TrajectoryForecast::Path::Craft, r);
                const double d[3] = { r[0] - q[0], r[1] - q[1], r[2] - q[2] };
                if (Len(d) < best) { best = Len(d); at = lo + i * step; }
            }
            lo = std::max(f.knots.front().time, at - step);
            hi = at + step;
        }
        return best;
    }

    int Run(int, char**)
    {
        fails = 0;
        const double moonRadius = Ephemeris::Info(Ephemeris::Body::Moon).radius;
        Scene s;
        std::string error;
        if (!SceneSerializer::Load(s, "Scenes/ArtemisII/AyaGecis.nscene", &error)) { std::printf("  %s\n", error.c_str()); return 1; }
        const EntityId orion = Named(s, "Orion"), moon = Named(s, "Ay");
        NebulaApp::SceneRuntime rt;
        rt.Reset();
        rt.pilot.vehicle = orion;
        const float dt = 1.0f / 60.0f;
        for (int i = 0; i < 10; ++i) rt.Update(s, {}, dt, nullptr);

        // ---- Planlanan yol ----
        TrajectoryForecaster forecaster;
        double now = rt.physics.GetDiagnostics().time;
        const auto t0 = std::chrono::steady_clock::now();
        TrajectoryForecast f = forecaster.Update(s, s.Find(orion), now, Plan(rt));
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::printf("  planlanan yol: %zu örnek, %.1f ms; en yakın %.0f km, %.2f gün; bitiş %d, %.0f km, %.2f gün\n", f.samples.size(), ms, (f.closestDistance - moonRadius) / 1e3,
            f.closestTime / 86400.0, int(f.end), f.endRadius / 1e3, f.endTime / 86400.0);
        Check(f.valid && f.planned && f.body == moon, "yanmadan önce planlanan yol Ay'dan geçer", f.valid, 1);
        if (!f.valid) return 1;
        Check(std::fabs(f.closestDistance - moonRadius - 6544e3) < 150e3, "planlanan yakın geçiş (km)", (f.closestDistance - moonRadius) / 1e3, 6544);
        double current[3];
        const double jd = CelestialFrame::JulianDate(s.environment, now);
        Ephemeris::Centric(Ephemeris::Body::Earth, Ephemeris::Body::Moon, jd, current);
        const double moved[3] = { f.bodyAtClosest[0] - current[0], f.bodyAtClosest[1] - current[1], f.bodyAtClosest[2] - current[2] };
        Check(Len(moved) > 2e8, "Ay geçiş anında bugünkünden uzakta: yol gelecekteki yerine göre (km)", Len(moved) / 1e3, 2e5);
        Check(f.enter > 0 && f.exit > f.enter && f.exit + 1 < f.samples.size(), "ayrılış, geçiş ve dönüş parçaları var", double(f.exit - f.enter), 1);
        double kink = 0.0;   // komşu parçalar arasındaki en büyük dönüş: çizgi köşeli görünmemeli
        for (size_t i = 2; i < f.samples.size(); ++i)
        {
            if (std::fabs(f.samples[i - 1].time - f.impulseTime) < 1.0) continue;
            double a[3], b[3];
            for (int k = 0; k < 3; ++k) { a[k] = f.samples[i - 1].r[k] - f.samples[i - 2].r[k]; b[k] = f.samples[i].r[k] - f.samples[i - 1].r[k]; }
            if (Len(a) < 1.0 || Len(b) < 1.0) continue;
            kink = std::max(kink, std::acos(std::clamp((a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) / (Len(a) * Len(b)), -1.0, 1.0)) * 57.29577951308232);
        }
        Check(kink < 5.0, "çizgi pürüzsüz: komşu parçalar arası dönüş (°)", kink, 5);
        for (int i = 0; i < 120; ++i) { rt.Update(s, {}, dt, nullptr); forecaster.Update(s, s.Find(orion), rt.physics.GetDiagnostics().time, Plan(rt)); }
        Check(forecaster.Solves() == 1, "süzülüşte öngörü yeniden çözülmez", forecaster.Solves(), 1);

        // ---- Çizginin ara değeri ----
        {
            const double jdNow = CelestialFrame::JulianDate(s.environment, now);
            const Orbital::NBodyPropagator nbody = ScenePropagator(s, CelestialFrame::Attractors(s, jdNow));
            double worst = 0.0;
            for (size_t i = 1; i < f.knots.size(); ++i)
            {
                const TrajectoryForecast::Knot& k0 = f.knots[i - 1];
                const double half = 0.5 * (f.knots[i].time - k0.time);
                if (half <= 0.0) continue;
                Orbital::CartesianState c;
                std::copy(k0.r, k0.r + 3, c.r);
                std::copy(k0.v, k0.v + 3, c.v);
                nbody.PropagateSeconds(CelestialFrame::JulianDate(s.environment, k0.time), c, half);
                double r[3];
                f.Position(i, k0.time + half, TrajectoryForecast::Path::Craft, r);
                for (int k = 0; k < 3; ++k) r[k] -= c.r[k];
                worst = std::max(worst, Len(r));
            }
            Check(worst < 5.0, "çizginin ara değeri N-cisim yoluyla örtüşür (m)", worst, 5);
        }

        // ---- Odak seçimi ----
        {
            NebulaApp::OrbitCamera camera;
            NebulaApp::MapViewState map;
            now = rt.physics.GetDiagnostics().time;
            NebulaApp::SetMapRoute(map, f, s, now);
            const auto press = [&](GameAction a) {
                ScriptInputState keys{};
                KeyLayout::Press(keys, a);
                NebulaApp::UpdateMapView(map, keys, s, rt.pilot, camera, false, now);
                NebulaApp::ApplyMapView(map, s, rt.pilot, camera, now);
            };
            press(GameAction::Map);
            Check(map.open && !map.manual, "harita açıldı", map.open, 1);
            {
                // Rotanın her noktası dikey görüş açısının içinde (kamera hedefi rotanın ortası).
                const double reach = camera.distance * std::sin(camera.fovDeg * 0.5 / 57.29577951308232);
                Check(map.routeFrame && reach > map.routeExtent, "kadraj rotanın tamamını kapsar (km)", reach / 1e3, map.routeExtent / 1e3);
            }
            const std::vector<EntityId> options = NebulaApp::MapFocusOptions(s, rt.pilot);
            std::set<EntityId> seen;
            bool follows = true;
            for (size_t i = 1; i < options.size(); ++i)
            {
                press(GameAction::MapFocusNext);
                const Entity* b = s.Find(map.body);
                follows = follows && map.manual && b && std::fabs(camera.target.x - b->transform.position.x) < 1.0 && camera.distance >= map.minDistance;
                seen.insert(map.body);
            }
            Check(seen.size() == options.size() - 1 && options.size() >= 11, "PageDown bütün cisimleri ve aracı dolaştı", double(seen.size()), double(options.size() - 1));
            Check(follows, "kamera seçilen cismi izler", follows, 1);
            press(GameAction::MapFocusNext);
            Check(!map.manual, "tur sonunda yörünge kadrajına döner", !map.manual, 1);
            press(GameAction::MapFocusPrevious);
            Check(map.manual && map.body == options.back(), "PageUp geriye gider", double(map.body), double(options.back()));
            NebulaApp::SelectMapFocus(map, moon, s, rt.pilot, camera, now);
            Check(map.body == moon && camera.distance > f.closestDistance, "Ay odağında geçiş eğrisi kadraja sığar (km)", camera.distance / 1e3, f.closestDistance / 1e3);
            press(GameAction::Map);
            Check(!map.open, "harita kapandı", !map.open, 1);
        }

        // ---- Yanma ve sonrası ----
        double onLine = 0.0, shift = 0.0;
        while (rt.maneuver.Active() && rt.physics.GetDiagnostics().time < 2000.0)
        {
            if (rt.maneuver.Status().phase == ManeuverPhase::Coast && rt.timeWarp.Level() < 4) rt.timeWarp.Increase(s, rt.physics);
            rt.Update(s, {}, dt, nullptr);
            now = rt.physics.GetDiagnostics().time;
            const int solves = forecaster.Solves();
            const TrajectoryForecast before = forecaster.Current();
            const TrajectoryForecast& next = forecaster.Update(s, s.Find(orion), now, rt.PlannedImpulse());
            Orbital::CartesianState c;
            if (InertialState(s, *s.Find(orion), CelestialFrame::JulianDate(s.environment, now), c))
            {
                double r[3];
                next.Position(now, TrajectoryForecast::Path::Craft, r);
                for (int k = 0; k < 3; ++k) r[k] -= c.r[k];
                if (rt.maneuver.Status().phase != ManeuverPhase::Burn) onLine = std::max(onLine, Len(r));
            }
            if (forecaster.Solves() == solves) continue;
            double r[3];
            before.Position(now + 86400.0, TrajectoryForecast::Path::Craft, r);
            shift = std::max(shift, OffPath(next, now + 86400.0, r));
        }
        Check(onLine < 10.0, "süzülüşte araç çizginin üstünde (m)", onLine, 10);
        Check(shift < 150e3, "ateşlemede ve yanmada çizgi sıçramaz: bir gün sonraki en büyük kayma (km)", shift / 1e3, 150);
        now = rt.physics.GetDiagnostics().time;
        f = forecaster.Update(s, s.Find(orion), now, Plan(rt));
        Check(rt.maneuver.Status().phase == ManeuverPhase::Done, "yanma tamamlandı", int(rt.maneuver.Status().phase), int(ManeuverPhase::Done));
        Check(f.valid && !f.planned && std::fabs(f.closestDistance - moonRadius - 6544e3) < 20e3, "yanmadan sonra öngörülen geçiş (km)", (f.closestDistance - moonRadius) / 1e3, 6544);

        // ---- Kamera kipleri: dönen sahne eksenlerinde (kalkış) yıldızlar yerinde durur ----
        {
            Scene k;
            if (!SceneSerializer::Load(k, "Scenes/Test/Yorunge.nscene", &error)) { std::printf("  %s\n", error.c_str()); return 1; }
            const EntityId craft = Named(k, "Orion"), earth = Named(k, "Dünya");
            NebulaApp::SceneRuntime r;
            r.Reset();
            r.pilot.vehicle = craft;
            r.Update(k, {}, dt, nullptr);
            NebulaApp::OrbitCamera camera;
            NebulaApp::MapViewState map;
            using Mode = NebulaApp::MapCameraMode;
            const double start = r.physics.GetDiagnostics().time;
            NebulaApp::ToggleMapView(map, k, r.pilot, camera, false, start);
            NebulaApp::SelectMapFocus(map, craft, k, r.pilot, camera, start);
            // Bakışın yıldızlara göre yönü ve araca/Dünya'ya göre yeri; sahne ekseni Dünya'yla döner sayılır (frameRotating).
            const auto star = [&](double t, double out[3]) {
                NebulaApp::ApplyMapView(map, k, r.pilot, camera, t);
                const auto o = camera.Offset();
                const double v[3] = { o.x, o.y, o.z }, n = Len(v);
                const CelestialFrame::FrameState f = CelestialFrame::OrientationAt(k.environment, CelestialFrame::JulianDate(k.environment, t));
                for (int c = 0; c < 3; ++c) out[c] = (f.toLocal[c] * v[0] + f.toLocal[3 + c] * v[1] + f.toLocal[6 + c] * v[2]) / n;
            };
            const auto angle = [](const double a[3], const double b[3]) { return std::acos(std::clamp(a[0] * b[0] + a[1] * b[1] + a[2] * b[2], -1.0, 1.0)) * 57.29577951308232; };
            k.environment.frameRotating = true;
            NebulaApp::SelectMapFocus(map, InvalidEntity, k, r.pilot, camera, start);
            NebulaApp::SelectMapFocus(map, craft, k, r.pilot, camera, start);
            double a[3], b[3];
            star(start, a);
            star(start + 6.0 * 3600.0, b);
            Check(angle(a, b) < 0.01, "yıldızlara sabit: Dünya 90° dönerken bakış yıldızlara göre dönmez (°)", angle(a, b), 0.01);
            star(start, a);
            NebulaApp::SelectMapCamera(map, Mode::Orbit, k, r.pilot, camera, start);
            star(start, b);
            Check(angle(a, b) < 0.05, "kip değişince bakış yönü korunur (°)", angle(a, b), 0.05);
            NebulaApp::SelectMapCamera(map, Mode::Observer, k, r.pilot, camera, start);
            star(start, b);
            Check(angle(a, b) < 0.05, "dışarıdan izle: bakış yönü korunur (°)", angle(a, b), 0.05);
            const Math::DVec3 toEarth = camera.target - k.Find(earth)->transform.position, before = camera.EyeWorld();
            Check(Math::Length(toEarth) < 1.0, "dışarıdan izle: kamera araca değil Dünya'ya bağlı (m)", Math::Length(toEarth), 1);
            k.Find(craft)->transform.position.x += 1.0e6;
            NebulaApp::ApplyMapView(map, k, r.pilot, camera, start);
            Check(Math::Length(camera.EyeWorld() - before) < 1.0, "araç ilerleyince kamera yerinde kalır (m)", Math::Length(camera.EyeWorld() - before), 1);
            NebulaApp::PanMapView(map, camera, 100.0f, 0.0f, 900.0f);
            NebulaApp::ApplyMapView(map, k, r.pilot, camera, start);
            const Math::DVec3 panned = camera.EyeWorld() - before;
            const double want = 100.0 * 2.0 * std::tan(camera.fovDeg * 0.5 / 57.29577951308232) * camera.distance / 900.0;
            Check(std::fabs(Math::Length(panned) - want) < 1e-3 * want, "kaydırma pikselle orantılı (km)", Math::Length(panned) / 1e3, want / 1e3);
            NebulaApp::ToggleMapView(map, k, r.pilot, camera, false, start);
            NebulaApp::ApplyMapView(map, k, r.pilot, camera, start);
            Check(!camera.framed, "harita kapanınca kamera sahne eksenlerine döner", camera.framed, 0);
        }

        // ---- Alçak yörünge: öngörü gerekmez ----
        {
            Scene low;
            if (!SceneSerializer::Load(low, "Scenes/Test/Yorunge.nscene", &error)) { std::printf("  %s\n", error.c_str()); return 1; }
            const EntityId id = Named(low, "Orion");
            NebulaApp::SceneRuntime r;
            r.Reset();
            r.pilot.vehicle = id;
            r.Update(low, {}, dt, nullptr);
            Check(!ForecastTrajectory(low, *low.Find(id), 0.0).valid, "Dünya yörüngesinde rota öngörüsü yok", 0, 0);
        }
        std::printf("\nSonuç: %s (%d hata)\n", fails ? "BAŞARISIZ" : "TAMAM", fails);
        return fails ? 1 : 0;
    }
}

NEBULA_TEST(maproute, "Harita: Dünya'dan ayrılış, Ay geçişi ve dönüş rotası (N-cisim), odak cismi seçimi", Run, false)
