#include "Thrusters.h"

#include "../Physics/CelestialFrame.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace Thrusters
    {
        namespace
        {
            void Unit(const float in[3], double out[3])
            {
                const double l = std::sqrt(double(in[0]) * in[0] + double(in[1]) * in[1] + double(in[2]) * in[2]);
                for (int k = 0; k < 3; ++k) out[k] = l > 0.0 ? in[k] / l : (k == 1 ? -1.0 : 0.0);
            }
            const Entity* FindNamed(const Scene& scene, const std::string& name)
            {
                for (const Entity& e : scene.Entities())
                    if (e.active && e.name == name) return &e;
                return nullptr;
            }
        }

        float Level(const ThrusterComponent& t, const double translate[3], const double rotate[3])
        {
            double d[3];
            Unit(t.direction, d);
            const double f[3] = { -d[0], -d[1], -d[2] };
            const double m[3] = { t.mount[0], t.mount[1], t.mount[2] };
            double tau[3] = { m[1] * f[2] - m[2] * f[1], m[2] * f[0] - m[0] * f[2], m[0] * f[1] - m[1] * f[0] };
            const double tl = std::sqrt(tau[0] * tau[0] + tau[1] * tau[1] + tau[2] * tau[2]);
            const double ml = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
            for (double& x : tau) x = tl > 1e-6 * std::max(ml, 1e-9) ? x / tl : 0.0;
            double level = 0.0;
            for (int k = 0; k < 3; ++k) level += f[k] * translate[k] + tau[k] * rotate[k];
            return float(std::clamp(level, 0.0, 1.0));
        }

        void Select(Scene& scene, const std::string& vehicle, const double translate[3], const double rotate[3])
        {
            for (Entity& e : scene.Entities())
                if (e.thruster && e.thruster->group == 0 && e.thruster->vehicle == vehicle)
                    e.thruster->level = Level(*e.thruster, translate, rotate);
        }

        void SetGroupLevel(Scene& scene, const std::string& vehicle, int group, float level)
        {
            for (Entity& e : scene.Entities())
                if (e.thruster && e.thruster->group == group && e.thruster->vehicle == vehicle)
                    e.thruster->level = std::clamp(level, 0.0f, 1.0f);
        }

        void Update(Scene& scene, double time)
        {
            int index = 0;
            for (Entity& e : scene.Entities())
            {
                if (!e.thruster || !e.meshRenderer) continue;
                const ThrusterComponent& t = *e.thruster;
                const Entity* v = FindNamed(scene, t.vehicle);
                const bool on = v && t.level > 0.01f;
                e.meshRenderer->visible = on;
                ++index;
                if (!on) continue;
                double M[9];
                RotationMatrix(v->transform, M);
                double y[3];
                Unit(t.direction, y);
                // Koninin yerel eksenleri gövdede: Y = egzoz yönü, X ona dik herhangi bir birim vektör, Z = X × Y.
                const double a[3] = { std::fabs(y[0]) < 0.9 ? 1.0 : 0.0, std::fabs(y[0]) < 0.9 ? 0.0 : 1.0, 0.0 };
                const double dot = a[0] * y[0] + a[1] * y[1] + a[2] * y[2];
                double x[3] = { a[0] - dot * y[0], a[1] - dot * y[1], a[2] - dot * y[2] };
                const double xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
                for (double& c : x) c /= xl;
                const double z[3] = { x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0] };
                auto toWorld = [&](const double b[3], double w[3]) {
                    for (int r = 0; r < 3; ++r) w[r] = M[r * 3 + 0] * b[0] + M[r * 3 + 1] * b[1] + M[r * 3 + 2] * b[2];
                };
                double wx[3], wy[3], wz[3];
                toWorld(x, wx); toWorld(y, wy); toWorld(z, wz);
                const double flicker = 0.92 + 0.08 * std::sin(40.0 * time + 2.39996 * index);   // altın açı: iticiler aynı fazda değil
                const double length = t.minLength + (t.length - t.minLength) * t.level * flicker;
                const double c[3] = { t.mount[0] + y[0] * 0.5 * length, t.mount[1] + y[1] * 0.5 * length, t.mount[2] + y[2] * 0.5 * length };
                double cw[3];
                toWorld(c, cw);
                e.transform.position = Geometry::DVec3{ v->transform.position.x + cw[0], v->transform.position.y + cw[1], v->transform.position.z + cw[2] };
                e.transform.rotationDeg = CelestialFrame::EulerFromColumns(wx, wy, wz);
                // Koni primitifi: yükseklik 2, taban yarıçapı 1.
                e.transform.scale = Geometry::Vec3{ t.radius, float(0.5 * length), t.radius };
            }
        }
    }
}
