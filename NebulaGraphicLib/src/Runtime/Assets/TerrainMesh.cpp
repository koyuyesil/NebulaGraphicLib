#include "TerrainMesh.h"

#include "../../Engine/Physics/CraterTerrain.h"

#include <cmath>
#include <cstring>

namespace NebulaApp
{
    namespace TerrainMesh
    {
        uint64_t Fingerprint(const Nebula::ColliderComponent& collider, double worldRadius)
        {
            // FNV-1a (Fowler–Noll–Vo) 64 bit
            uint64_t h = 1469598103934665603ull;
            auto mix = [&](const void* data, size_t size) {
                const unsigned char* p = static_cast<const unsigned char*>(data);
                for (size_t i = 0; i < size; ++i) { h ^= p[i]; h *= 1099511628211ull; }
            };
            mix(&worldRadius, sizeof worldRadius);
            mix(collider.reliefMap.data(), collider.reliefMap.size());
            mix(&collider.reliefBase, sizeof collider.reliefBase);
            mix(&collider.reliefScale, sizeof collider.reliefScale);
            mix(collider.reliefFrame, sizeof collider.reliefFrame);
            mix(collider.reliefPatch.data(), collider.reliefPatch.size());
            mix(collider.reliefPatchWindow, sizeof collider.reliefPatchWindow);
            mix(&collider.reliefPatchBlend, sizeof collider.reliefPatchBlend);
            for (const Nebula::CraterFeature& c : collider.craters)
            {
                mix(c.direction, sizeof c.direction);
                mix(&c.radius, sizeof c.radius);
            }
            for (const Nebula::TerrainPad& p : collider.pads)
            {
                mix(p.direction, sizeof p.direction);
                mix(&p.radius, sizeof p.radius);
                mix(&p.blend, sizeof p.blend);
                mix(&p.height, sizeof p.height);
            }
            return h;
        }

        Nebula::Geometry::PrimitiveData Build(const Nebula::ColliderComponent& collider, double worldRadius)
        {
            constexpr double Pi = 3.14159265358979323846;
            const double R = worldRadius > 0.0 ? worldRadius : 1.0;
            const Nebula::CraterTerrain::Shape shape = Nebula::CraterTerrain::MakeShape(collider, R);
            const double ratio = 1.0 + 2.0 * Pi / Segments;
            Nebula::Geometry::PrimitiveData d;
            auto vertex = [&](double theta, double phi) {
                const double st = std::sin(theta), ct = std::cos(theta), half = std::sin(theta * 0.5);
                const double u[3] = { st * std::cos(phi), ct, st * std::sin(phi) };
                double grad[3];
                const double h = Nebula::CraterTerrain::Height(shape, u, grad);
                double n[3];
                Nebula::CraterTerrain::SurfaceNormal(shape, u, h, grad, n);
                const double s = h / R;
                d.vertices.push_back({ float((1.0 + s) * u[0]), float(-2.0 * half * half + s * ct), float((1.0 + s) * u[2]) });
                d.normals.push_back({ float(n[0]), float(n[1]), float(n[2]) });
            };
            vertex(0.0, 0.0); // tepe
            int rings = 0;
            for (double theta = ThetaMin; theta <= ThetaMax * 1.0000001; theta *= ratio, ++rings)
                for (int j = 0; j < Segments; ++j) vertex(theta, 2.0 * Pi * j / Segments);
            auto at = [&](int ring, int j) { return uint32_t(1 + ring * Segments + (j % Segments)); };
            d.triangles.reserve(size_t(rings) * Segments * 6);
            // Dışa (+y) bakan, saat yönü tersine üçgenler (Planet Surface ile aynı).
            for (int j = 0; j < Segments; ++j) { d.triangles.push_back(0); d.triangles.push_back(at(0, j + 1)); d.triangles.push_back(at(0, j)); }
            for (int i = 0; i + 1 < rings; ++i)
                for (int j = 0; j < Segments; ++j)
                {
                    const uint32_t a = at(i, j), b = at(i, j + 1), c = at(i + 1, j), e = at(i + 1, j + 1);
                    d.triangles.insert(d.triangles.end(), { a, b, c, b, e, c });
                }
            // Tel kafes: her 16. halka ve her 16. ışın.
            for (int i = 0; i < rings; i += 16)
                for (int j = 0; j < Segments; ++j) { d.lines.push_back(at(i, j)); d.lines.push_back(at(i, j + 1)); }
            for (int j = 0; j < Segments; j += 16)
            {
                d.lines.push_back(0); d.lines.push_back(at(0, j));
                for (int i = 0; i + 1 < rings; ++i) { d.lines.push_back(at(i, j)); d.lines.push_back(at(i + 1, j)); }
            }
            return d;
        }
    }
}
