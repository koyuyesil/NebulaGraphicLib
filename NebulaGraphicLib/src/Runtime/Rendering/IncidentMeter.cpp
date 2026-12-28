#include "IncidentMeter.h"

#include "../../Engine/Scene/Scene.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;

        // Yarıçapları a (Güneş) ve b (cisim), merkez açıklığı c olan iki diskte Güneş'in örtülmeyen payı (açılar rad).
        double VisibleDisk(double a, double b, double c)
        {
            if (c >= a + b) return 1.0;
            if (c <= b - a) return 0.0;                                // tam tutulma
            if (c <= a - b) return 1.0 - (b * b) / (a * a);            // halkalı
            const double x = (c * c + a * a - b * b) / (2.0 * c), y = std::sqrt(std::max(a * a - x * x, 0.0));
            const double area = a * a * std::acos(std::clamp(x / a, -1.0, 1.0)) + b * b * std::acos(std::clamp((c - x) / b, -1.0, 1.0)) - c * y;
            return std::clamp(1.0 - area / (Pi * a * a), 0.0, 1.0);
        }

        double Srgb(float c) { return c <= 0.04045f ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
    }

    double SunVisibleFraction(const Nebula::Scene& scene, const Nebula::Math::DVec3& point)
    {
        const Nebula::SceneEnvironment& env = scene.environment;
        if (!env.celestialFrame) return 1.0;
        // Güneş yönü (sahne eksenleri; PbrRenderer ile aynı açı tanımı: azimut +Z'den +X'e, yükseklik ufuktan).
        const double az = double(env.sunAzimuthDeg) * Pi / 180.0, el = double(env.sunElevationDeg) * Pi / 180.0;
        const double s[3] = { std::cos(el) * std::sin(az), std::sin(el), std::cos(el) * std::cos(az) };
        double sunRadius = 0.0046524;   // rad: 1 AU'dan görünen yarıçap (sahnede Güneş varsa ondan)
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.marker || !e.celestial || e.celestial->body != 0 || e.marker->bodyRadius <= 0.0) continue;
            const double dx = e.transform.position.x - point.x, dy = e.transform.position.y - point.y, dz = e.transform.position.z - point.z;
            const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (d > e.marker->bodyRadius) sunRadius = std::asin(e.marker->bodyRadius / d);
            break;
        }
        double visible = 1.0;
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.marker || e.marker->bodyRadius <= 0.0) continue;
            if (e.celestial && e.celestial->body == 0) continue;
            const double m[3] = { e.transform.position.x - point.x, e.transform.position.y - point.y, e.transform.position.z - point.z };
            const double r = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
            if (r <= 0.0) continue;
            // Yüzeyde ya da kürenin biraz altında (elipsoit, çukur): cisim ufka kadar olan yarım küreyi örter.
            const double body = std::asin(std::min(1.0, e.marker->bodyRadius / r));
            const double x = s[1] * m[2] - s[2] * m[1], y = s[2] * m[0] - s[0] * m[2], z = s[0] * m[1] - s[1] * m[0];
            const double apart = std::atan2(std::sqrt(x * x + y * y + z * z), s[0] * m[0] + s[1] * m[1] + s[2] * m[2]);
            visible = std::min(visible, VisibleDisk(sunRadius, body, apart));
        }
        return visible;
    }

    double LampDimming(const Nebula::Scene& scene, const Nebula::Math::DVec3& point)
    {
        const double night = std::min(1.0, NightLampLuminance / std::max(double(scene.environment.LuminanceScale()), 1e-6));
        return std::max(SunVisibleFraction(scene, point), night);
    }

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
        double lux = SunVisibleFraction(scene, camera) * (env.sunIlluminanceLux > 0.0f ? double(env.sunIlluminanceLux) : 100000.0);
        const double dimming = LampDimming(scene, camera);
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.light || !e.light->enabled || !e.light->lit || e.light->intensity <= 0.0f || e.light->range <= 0.0f) continue;
            const Nebula::LightComponent& l = *e.light;
            const double dx = e.transform.position.x - camera.x, dy = e.transform.position.y - camera.y, dz = e.transform.position.z - camera.z;
            const double d2 = dx * dx + dy * dy + dz * dz, ratio2 = d2 / (double(l.range) * l.range);
            if (ratio2 >= 1.0) continue;
            const double window = (1.0 - ratio2 * ratio2) * (1.0 - ratio2 * ratio2);
            const double luma = 0.2126 * Srgb(l.color[0]) + 0.7152 * Srgb(l.color[1]) + 0.0722 * Srgb(l.color[2]);
            const double candela = luma * l.intensity * env.LuminanceScale() * (l.cyclePeriod > 0.0f ? dimming : 1.0);
            lux += candela * window / std::max(d2, 0.25);   // 0,5 m'den yakın: lamba noktasal sayılmaz
        }
        return lux;
    }
}
