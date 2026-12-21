#include "MapView.h"

#include "../../Engine/Vehicle/PilotAssist.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    void UpdateMapView(MapViewState& state, const Nebula::ScriptInputState& keys, const Nebula::Scene& scene,
        const Nebula::PilotAssist& pilot, OrbitCamera& camera, bool cockpit)
    {
        if (keys.pressed['H']) ToggleMapView(state, scene, pilot, camera, cockpit);
    }

    void ToggleMapView(MapViewState& state, const Nebula::Scene& scene, const Nebula::PilotAssist& pilot, OrbitCamera& camera, bool cockpit)
    {
        if (state.open)
        {
            state.open = false;
            camera.distance = state.savedDistance;
            camera.yawDeg = state.savedYawDeg;
            camera.pitchDeg = state.savedPitchDeg;
            return;
        }
        const Nebula::OrbitSummary& o = pilot.Orbit();
        if (cockpit || !o.valid || o.bodyEntity == Nebula::InvalidEntity || !scene.Find(o.bodyEntity)) return;
        state.open = true;
        state.body = o.bodyEntity;
        state.savedDistance = camera.distance;
        state.savedYawDeg = camera.yawDeg;
        state.savedPitchDeg = camera.pitchDeg;
        const double R = std::max(o.bodyRadius, 1.0);
        double extent = 2.0 * R;
        if (std::isfinite(o.apoapsisAltitude)) extent = std::max(extent, o.apoapsisAltitude + R);
        else if (const Nebula::Entity* v = scene.Find(pilot.vehicle))
        {
            const DVec3 d = v->transform.position - scene.Find(o.bodyEntity)->transform.position;
            extent = std::max(extent, std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z));
        }
        state.minDistance = float(1.5 * R);
        // Kadraj: yörüngenin en uzak noktası (yarıçap extent) dikey görüş açısının %80'ine sığar.
        const double halfFov = std::clamp(double(camera.fovDeg), 5.0, 120.0) * 0.5 * 3.14159265358979323846 / 180.0;
        camera.distance = float(std::min(extent / (0.8 * std::tan(halfFov)), double(OrbitCamera::MaxDistance)));
        // Bakış: yörünge normalinden 30° eğik (düzlem kenardan görünüp çizgiye dönmesin); eğiklik aracın karşı yanına.
        double r[3], v[3], h[3];
        if (pilot.OrbitVectors(r, v))
        {
            h[0] = r[1] * v[2] - r[2] * v[1]; h[1] = r[2] * v[0] - r[0] * v[2]; h[2] = r[0] * v[1] - r[1] * v[0];
            const double hn = std::sqrt(h[0] * h[0] + h[1] * h[1] + h[2] * h[2]), rn = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
            if (hn > 0.0 && rn > 0.0)
            {
                constexpr double Tilt = 30.0 * 3.14159265358979323846 / 180.0;
                double u[3];
                for (int k = 0; k < 3; ++k) u[k] = std::cos(Tilt) * h[k] / hn - std::sin(Tilt) * r[k] / rn;
                camera.yawDeg = float(std::atan2(u[0], u[2]) * 180.0 / 3.14159265358979323846);
                camera.pitchDeg = std::clamp(float(std::asin(std::clamp(u[1], -1.0, 1.0)) * 180.0 / 3.14159265358979323846), -89.0f, 89.0f);
            }
        }
    }

    void ApplyMapView(const MapViewState& state, const Nebula::Scene& scene, OrbitCamera& camera)
    {
        if (!state.open) return;
        if (const Nebula::Entity* b = scene.Find(state.body)) camera.target = b->transform.position;
    }
}
