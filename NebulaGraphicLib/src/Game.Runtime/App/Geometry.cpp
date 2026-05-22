#include "Geometry.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace Nebula::App
{
    namespace
    {
        constexpr float Pi = 3.14159265358979323846f;

        uint32_t midpoint(uint32_t a, uint32_t b, std::vector<Vertex>& verts, std::map<std::pair<uint32_t, uint32_t>, uint32_t>& cache)
        {
            const auto key = std::minmax(a, b);
            if (const auto it = cache.find(key); it != cache.end()) return it->second;
            Vec3 p = (verts[a].position + verts[b].position) * 0.5f;
            p = Vec3::Normalize(p);
            verts.push_back({p});
            const uint32_t idx = static_cast<uint32_t>(verts.size() - 1);
            cache[key] = idx;
            return idx;
        }
    }

    UVSphere::UVSphere(int stacks, int slices) : m_stacks(stacks), m_slices(slices) {}

    void IcosphereL1::generateMesh()
    {
        m_vertices.clear();
        m_indices.clear();
        const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
        std::vector<Vec3> base = {{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}};
        for (auto& p : base) m_vertices.push_back({Vec3::Normalize(p)});

        m_indices = {0,11,5,0,5,1,0,1,7,0,7,10,0,10,11,1,5,9,5,11,4,11,10,2,10,7,6,7,1,8,3,9,4,3,4,2,3,2,6,3,6,8,3,8,9,4,9,5,2,4,11,6,2,10,8,6,7,9,8,1};
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> cache;
        std::vector<uint32_t> out;
        out.reserve(m_indices.size() * 4);
        for (size_t i = 0; i < m_indices.size(); i += 3)
        {
            const uint32_t a = m_indices[i], b = m_indices[i + 1], c = m_indices[i + 2];
            const uint32_t ab = midpoint(a, b, m_vertices, cache), bc = midpoint(b, c, m_vertices, cache), ca = midpoint(c, a, m_vertices, cache);
            out.insert(out.end(), {a, ab, ca, b, bc, ab, c, ca, bc, ab, bc, ca});
        }
        m_indices = std::move(out);
    }

    void UVSphere::generateMesh()
    {
        m_vertices.clear();
        m_indices.clear();
        for (int stack = 0; stack <= m_stacks; ++stack)
        {
            const float v = static_cast<float>(stack) / static_cast<float>(m_stacks);
            const float phi = v * Pi;
            const float y = std::cos(phi);
            const float r = std::sin(phi);
            for (int slice = 0; slice <= m_slices; ++slice)
            {
                const float u = static_cast<float>(slice) / static_cast<float>(m_slices);
                const float theta = u * 2.0f * Pi;
                m_vertices.push_back({{r * std::cos(theta), y, r * std::sin(theta)}});
            }
        }
        for (int stack = 0; stack < m_stacks; ++stack)
            for (int slice = 0; slice < m_slices; ++slice)
            {
                const uint32_t i0 = stack * (m_slices + 1) + slice, i1 = i0 + 1, i2 = (stack + 1) * (m_slices + 1) + slice, i3 = i2 + 1;
                if (stack != 0) m_indices.insert(m_indices.end(), {i0, i2, i1});
                if (stack != m_stacks - 1) m_indices.insert(m_indices.end(), {i1, i2, i3});
            }
    }

    void Cube::generateMesh()
    {
        m_vertices = {{{-1, -1, -1}}, {{1, -1, -1}}, {{1, 1, -1}}, {{-1, 1, -1}}, {{-1, -1, 1}}, {{1, -1, 1}}, {{1, 1, 1}}, {{-1, 1, 1}}};
        m_indices = {0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
    }

    ShapePtr GeometryFactory::CreateIcosphereL1() { const std::string k = "ico_l1"; if (auto it = m_cache.find(k); it != m_cache.end()) return it->second; auto s = std::make_shared<IcosphereL1>(); s->generateMesh(); m_cache[k] = s; return s; }
    ShapePtr GeometryFactory::CreateUVSphere(int stacks, int slices) { const std::string k = "uv_" + std::to_string(stacks) + "_" + std::to_string(slices); if (auto it = m_cache.find(k); it != m_cache.end()) return it->second; auto s = std::make_shared<UVSphere>(stacks, slices); s->generateMesh(); m_cache[k] = s; return s; }
    ShapePtr GeometryFactory::CreateCube() { const std::string k = "cube"; if (auto it = m_cache.find(k); it != m_cache.end()) return it->second; auto s = std::make_shared<Cube>(); s->generateMesh(); m_cache[k] = s; return s; }
}
