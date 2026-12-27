#include "MapView.h"
#include "../../Engine/Control/KeyLayout.h"

#include "../../Engine/Orbital/OrbitSelection.h"
#include "../../Engine/Physics/CelestialFrame.h"
#include "../../Engine/Physics/TrajectoryForecast.h"
#include "../../Engine/Vehicle/PilotAssist.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;

        // Odaktaki nesnenin yörüngesi: ana cisim, durum (ana cisme göre r, eylemsiz v) ve kadraj yarıçapı.
        struct Focus
        {
            Nebula::EntityId id = Nebula::InvalidEntity, body = Nebula::InvalidEntity;
            double r[3] = { 0, 0, 0 }, v[3] = { 0, 0, 0 };
            double bodyRadius = 1.0, extent = 0.0;
        };

        // Kadraj yarıçapı: elipste yeröte yarıçapı a(1 + e), açık yörüngede (ya da yörünge cismi kesiyorsa) anlık uzaklık;
        // en az cismin iki yarıçapı (Curtis §2.5–2.7: e vektörü, a = −μ / 2ε).
        double Extent(double gm, const double r[3], const double v[3], double bodyRadius)
        {
            const double rn = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
            const double v2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
            double extent = rn;
            const double energy = 0.5 * v2 - gm / std::max(rn, 1.0);
            if (gm > 0.0 && energy < 0.0)
            {
                const double rv = r[0] * v[0] + r[1] * v[1] + r[2] * v[2];
                double ev[3];
                for (int k = 0; k < 3; ++k) ev[k] = ((v2 - gm / rn) * r[k] - rv * v[k]) / gm;
                const double e = std::sqrt(ev[0] * ev[0] + ev[1] * ev[1] + ev[2] * ev[2]);
                extent = (-gm / (2.0 * energy)) * (1.0 + e);
            }
            return std::max(extent, 2.0 * bodyRadius);
        }

        bool FocusOf(const Nebula::Scene& scene, const Nebula::PilotAssist& pilot, double time, Focus& f)
        {
            namespace OS = Nebula::OrbitSelection;
            f = Focus{};
            // Tab hedefi: yörüngesi hesaplanabiliyor ve ana cismi sahnedeyse.
            if (pilot.target != Nebula::InvalidEntity && pilot.target != pilot.vehicle)
                if (const Nebula::Entity* t = scene.Find(pilot.target))
                {
                    OS::Orbit o;
                    if (OS::Compute(scene, *t, Nebula::CelestialFrame::JulianDate(scene.environment, time), o) && scene.Find(o.primaryEntity))
                    {
                        f.id = t->id;
                        f.body = o.primaryEntity;
                        for (int k = 0; k < 3; ++k) { f.r[k] = o.r[k]; f.v[k] = o.v[k]; }
                        const Nebula::Entity* b = scene.Find(o.primaryEntity);
                        f.bodyRadius = std::max(b->marker && b->marker->bodyRadius > 0.0 ? b->marker->bodyRadius : o.primaryRadius, 1.0);
                        f.extent = Extent(o.gm, f.r, f.v, f.bodyRadius);
                        return true;
                    }
                }
            // Oyuncunun aracı: pilotun yörünge özeti.
            const Nebula::OrbitSummary& o = pilot.Orbit();
            if (!o.valid || o.bodyEntity == Nebula::InvalidEntity || !scene.Find(o.bodyEntity)) return false;
            f.id = pilot.vehicle;
            f.body = o.bodyEntity;
            f.bodyRadius = std::max(o.bodyRadius, 1.0);
            pilot.OrbitVectors(f.r, f.v);
            f.extent = 2.0 * f.bodyRadius;
            if (std::isfinite(o.apoapsisAltitude)) f.extent = std::max(f.extent, o.apoapsisAltitude + f.bodyRadius);
            else if (const Nebula::Entity* v = scene.Find(pilot.vehicle))
            {
                const DVec3 d = v->transform.position - scene.Find(o.bodyEntity)->transform.position;
                f.extent = std::max(f.extent, std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z));
            }
            return true;
        }

        void Frame(MapViewState& state, const Focus& f, OrbitCamera& camera, Nebula::EntityId own)
        {
            state.body = f.body;
            state.focus = f.id;
            state.manual = false;
            state.routeFrame = f.id == own && state.routeExtent > 0.0;
            if (state.routeFrame) state.body = state.routeBody;
            state.minDistance = float(1.5 * f.bodyRadius);
            // Kadraj: yörüngenin en uzak noktası (yarıçap extent) dikey görüş açısının %80'ine sığar.
            const double halfFov = std::clamp(double(camera.fovDeg), 5.0, 120.0) * 0.5 * Pi / 180.0;
            const double extent = state.routeFrame ? 1.8 * state.routeExtent : f.extent;   // pay: alttaki odak çubuğu ve görev yayı
            camera.distance = float(std::min(extent / (0.8 * std::tan(halfFov)), double(OrbitCamera::MaxDistance)));
            // Bakış: yörünge normalinden 30° eğik (düzlem kenardan görünüp çizgiye dönmesin); eğiklik nesnenin karşı yanına.
            const double* r = f.r;
            const double* v = f.v;
            const double h[3] = { r[1] * v[2] - r[2] * v[1], r[2] * v[0] - r[0] * v[2], r[0] * v[1] - r[1] * v[0] };
            const double hn = std::sqrt(h[0] * h[0] + h[1] * h[1] + h[2] * h[2]), rn = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
            if (hn > 0.0 && rn > 0.0)
            {
                constexpr double Tilt = 30.0 * Pi / 180.0;
                double u[3];
                for (int k = 0; k < 3; ++k) u[k] = std::cos(Tilt) * h[k] / hn - std::sin(Tilt) * r[k] / rn;
                camera.yawDeg = float(std::atan2(u[0], u[2]) * 180.0 / Pi);
                camera.pitchDeg = std::clamp(float(std::asin(std::clamp(u[1], -1.0, 1.0)) * 180.0 / Pi), -89.0f, 89.0f);
            }
        }
    }

    void UpdateMapView(MapViewState& state, const Nebula::ScriptInputState& keys, const Nebula::Scene& scene,
        const Nebula::PilotAssist& pilot, OrbitCamera& camera, bool cockpit, double simulationTime)
    {
        if (Nebula::KeyLayout::Pressed(keys, Nebula::GameAction::Map)) { ToggleMapView(state, scene, pilot, camera, cockpit, simulationTime); return; }
        if (!state.open) return;
        const int step = Nebula::KeyLayout::Pressed(keys, Nebula::GameAction::MapFocusNext) ? 1 : Nebula::KeyLayout::Pressed(keys, Nebula::GameAction::MapFocusPrevious) ? -1 : 0;
        if (step != 0)
        {
            const std::vector<Nebula::EntityId> options = MapFocusOptions(scene, pilot);
            const auto at = std::find(options.begin(), options.end(), state.manual ? state.body : Nebula::InvalidEntity);
            const int n = int(options.size()), i = at == options.end() ? 0 : int(at - options.begin());
            SelectMapFocus(state, options[size_t(((i + step) % n + n) % n)], scene, pilot, camera, simulationTime);
            return;
        }
        if (state.manual && !scene.Find(state.body)) SelectMapFocus(state, Nebula::InvalidEntity, scene, pilot, camera, simulationTime);
        // Odak değişti (Tab): yeni yörüngeyi kadrajla. Aynı odakta oyuncunun yakınlaştırması korunur.
        const Nebula::EntityId want = pilot.target != Nebula::InvalidEntity && pilot.target != pilot.vehicle ? pilot.target : pilot.vehicle;
        if (want == state.focus) return;
        Focus f;
        if (FocusOf(scene, pilot, simulationTime, f) && f.id != state.focus) Frame(state, f, camera, pilot.vehicle);
        else state.focus = want;   // yörüngesiz hedef: odak eskisi kalır, yeniden denenmez
    }

    void ToggleMapView(MapViewState& state, const Nebula::Scene& scene, const Nebula::PilotAssist& pilot, OrbitCamera& camera, bool cockpit,
        double simulationTime)
    {
        if (state.open)
        {
            state.open = false;
            state.focus = Nebula::InvalidEntity;
            camera.distance = state.savedDistance;
            camera.yawDeg = state.savedYawDeg;
            camera.pitchDeg = state.savedPitchDeg;
            return;
        }
        Focus f;
        if (cockpit || !FocusOf(scene, pilot, simulationTime, f)) return;
        state.open = true;
        state.savedDistance = camera.distance;
        state.savedYawDeg = camera.yawDeg;
        state.savedPitchDeg = camera.pitchDeg;
        Frame(state, f, camera, pilot.vehicle);
    }

    void SetMapRoute(MapViewState& state, const Nebula::TrajectoryForecast& f, const Nebula::Scene& scene, double simulationTime)
    {
        state.routeBody = f.valid ? f.center : Nebula::InvalidEntity;
        state.flybyBody = f.valid ? f.body : Nebula::InvalidEntity;
        state.flybyDistance = f.valid ? f.closestDistance : 0.0;
        if (!f.valid || f.samples.empty()) { state.routeExtent = 0.0; state.routeFrame = false; return; }
        // Rotayı saran kutunun ortası ve oradan en uzak nokta (eylemsiz eksenlerde), sonra sahne eksenlerine.
        double lo[3] = { 0, 0, 0 }, hi[3] = { 0, 0, 0 }, mid[3];
        for (const auto& q : f.samples) for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], q.r[k]); hi[k] = std::max(hi[k], q.r[k]); }
        for (int k = 0; k < 3; ++k) mid[k] = 0.5 * (lo[k] + hi[k]);
        double far2 = 0.0;
        for (const auto& q : f.samples)
        {
            const double d[3] = { q.r[0] - mid[0], q.r[1] - mid[1], q.r[2] - mid[2] };
            far2 = std::max(far2, d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        }
        state.routeExtent = std::sqrt(far2);
        const Nebula::CelestialFrame::FrameState o = Nebula::CelestialFrame::OrientationAt(scene.environment, Nebula::CelestialFrame::JulianDate(scene.environment, simulationTime));
        const double* R = o.toLocal;
        state.routeCenter = { R[0] * mid[0] + R[1] * mid[1] + R[2] * mid[2], R[3] * mid[0] + R[4] * mid[1] + R[5] * mid[2], R[6] * mid[0] + R[7] * mid[1] + R[8] * mid[2] };
    }

    std::vector<Nebula::EntityId> MapFocusOptions(const Nebula::Scene& scene, const Nebula::PilotAssist& pilot)
    {
        std::vector<Nebula::EntityId> out{ Nebula::InvalidEntity };
        for (const Nebula::Entity& e : scene.Entities())
            if (e.active && e.marker && e.marker->bodyRadius > 0.0) out.push_back(e.id);
        for (Nebula::EntityId id : { pilot.vehicle, pilot.target })
            if (const Nebula::Entity* e = scene.Find(id); e && e->active && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
        return out;
    }

    void SelectMapFocus(MapViewState& state, Nebula::EntityId id, const Nebula::Scene& scene, const Nebula::PilotAssist& pilot, OrbitCamera& camera,
        double simulationTime)
    {
        if (!state.open) return;
        const Nebula::Entity* e = scene.Find(id);
        if (!e)
        {
            Focus f;
            if (FocusOf(scene, pilot, simulationTime, f)) Frame(state, f, camera, pilot.vehicle);
            return;
        }
        state.manual = true;
        state.body = id;
        const double halfFov = std::clamp(double(camera.fovDeg), 5.0, 120.0) * 0.5 * Pi / 180.0;
        const double radius = e->marker ? e->marker->bodyRadius : 0.0;
        double extent = 10.0 * radius;
        if (id == state.flybyBody) extent = std::max(extent, 3.0 * state.flybyDistance);   // yakın geçişin eğrisi kadraja sığsın
        if (radius <= 0.0)   // araç ya da uydu: çevresindeki yörünge parçası
        {
            Focus f;
            extent = FocusOf(scene, pilot, simulationTime, f) ? 0.5 * std::max(f.bodyRadius, std::sqrt(f.r[0] * f.r[0] + f.r[1] * f.r[1] + f.r[2] * f.r[2])) : 1.0e6;
        }
        state.minDistance = radius > 0.0 ? float(1.5 * radius) : 20.0f;
        camera.distance = float(std::min(extent / (0.8 * std::tan(halfFov)), double(OrbitCamera::MaxDistance)));
    }

    void ApplyMapView(const MapViewState& state, const Nebula::Scene& scene, OrbitCamera& camera)
    {
        if (!state.open) return;
        if (const Nebula::Entity* b = scene.Find(state.body)) camera.target = state.routeFrame && !state.manual ? b->transform.position + state.routeCenter : b->transform.position;
    }
}
