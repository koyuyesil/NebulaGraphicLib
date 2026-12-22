#include "MapView.h"
#include "../../Engine/Control/KeyLayout.h"

#include "../../Engine/Orbital/OrbitSelection.h"
#include "../../Engine/Physics/CelestialFrame.h"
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

        void Frame(MapViewState& state, const Focus& f, OrbitCamera& camera)
        {
            state.body = f.body;
            state.focus = f.id;
            state.minDistance = float(1.5 * f.bodyRadius);
            // Kadraj: yörüngenin en uzak noktası (yarıçap extent) dikey görüş açısının %80'ine sığar.
            const double halfFov = std::clamp(double(camera.fovDeg), 5.0, 120.0) * 0.5 * Pi / 180.0;
            camera.distance = float(std::min(f.extent / (0.8 * std::tan(halfFov)), double(OrbitCamera::MaxDistance)));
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
        // Odak değişti (Tab): yeni yörüngeyi kadrajla. Aynı odakta oyuncunun yakınlaştırması korunur.
        const Nebula::EntityId want = pilot.target != Nebula::InvalidEntity && pilot.target != pilot.vehicle ? pilot.target : pilot.vehicle;
        if (want == state.focus) return;
        Focus f;
        if (FocusOf(scene, pilot, simulationTime, f) && f.id != state.focus) Frame(state, f, camera);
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
        Frame(state, f, camera);
    }

    void ApplyMapView(const MapViewState& state, const Nebula::Scene& scene, OrbitCamera& camera)
    {
        if (!state.open) return;
        if (const Nebula::Entity* b = scene.Find(state.body)) camera.target = b->transform.position;
    }
}
