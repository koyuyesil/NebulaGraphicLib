#include "IncidentMeter.h"

#include "../../Engine/Scene/Scene.h"

#include <cmath>

namespace NebulaApp
{
    double IncidentIlluminance(const Nebula::Scene& scene, const Nebula::Math::DVec3& camera)
    {
        const Nebula::SceneEnvironment& env = scene.environment;
        if (!env.celestialFrame) return -1.0;
        // Atmosfer içi: gökyüzü de aydınlatır (yansıyan ölçüm).
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.atmosphere) continue;
            const double dx = camera.x - e.transform.position.x, dy = camera.y - e.transform.position.y, dz = camera.z - e.transform.position.z;
            const double top = e.atmosphere->equatorialRadius + double(e.atmosphere->height);
            if (dx * dx + dy * dy + dz * dz < top * top) return -1.0;
        }
        // Güneş yönü (sahne eksenleri; PbrRenderer ile aynı açı tanımı: azimut +Z'den +X'e, yükseklik ufuktan).
        constexpr double Pi = 3.14159265358979323846;
        const double az = double(env.sunAzimuthDeg) * Pi / 180.0, el = double(env.sunElevationDeg) * Pi / 180.0;
        const double s[3] = { std::cos(el) * std::sin(az), std::sin(el), std::cos(el) * std::cos(az) };
        // Silindirik gölge: Güneş'e giden ışın (t > 0) bir gök cismi küresine çarpıyor mu (Güneş'in kendisi hariç).
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.marker || e.marker->bodyRadius <= 0.0) continue;
            if (e.celestial && e.celestial->body == 0) continue;
            const double m[3] = { e.transform.position.x - camera.x, e.transform.position.y - camera.y, e.transform.position.z - camera.z };
            const double t = m[0] * s[0] + m[1] * s[1] + m[2] * s[2];
            if (t <= 0.0) continue;   // cisim Güneş'in tersinde
            const double p[3] = { m[0] - t * s[0], m[1] - t * s[1], m[2] - t * s[2] };
            const double R = e.marker->bodyRadius;
            if (p[0] * p[0] + p[1] * p[1] + p[2] * p[2] < R * R) return 0.0;
        }
        return env.sunIlluminanceLux > 0.0f ? double(env.sunIlluminanceLux) : 100000.0;
    }
}
