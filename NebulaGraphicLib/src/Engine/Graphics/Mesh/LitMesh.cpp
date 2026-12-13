#include "LitMesh.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>
#include <tuple>
#include <utility>

namespace Nebula::Geometry
{
    namespace
    {
        struct D3 { double x = 0, y = 0, z = 0; };
        D3 ToD(const Vec3& v) { return { v.x, v.y, v.z }; }
        D3 Sub(const D3& a, const D3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
        D3 Add(const D3& a, const D3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
        D3 Mul(const D3& a, double s) { return { a.x * s, a.y * s, a.z * s }; }
        D3 Cross(const D3& a, const D3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
        double Dot(const D3& a, const D3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
        double Len(const D3& a) { return std::sqrt(Dot(a, a)); }
        D3 Norm(const D3& a) { const double l = Len(a); return l > 0 ? Mul(a, 1.0 / l) : D3{ 0, 1, 0 }; }

        // İki köşe arasındaki açı (radyan), sayısal olarak kararlı biçim: atan2(|a×b|, a·b).
        double AngleBetween(const D3& a, const D3& b) { return std::atan2(Len(Cross(a, b)), Dot(a, b)); }

        // Konum anahtarı: 1e-5 ızgarasına yuvarlanır. Dikişte sin/cos ile yeniden hesaplanan köşeler (ör. cos 2π ≈ 1 − 1e-7)
        // aynı nokta sayılır; böylece UV dikişli küre ve simit kapalı ağ olarak tanınır ve normaller dikişte yumuşak kalır.
        using PointKey = std::tuple<long long, long long, long long>;
        PointKey KeyOf(const Vec3& v)
        {
            constexpr double q = 1e5;
            return { std::llround(v.x * q), std::llround(v.y * q), std::llround(v.z * q) };
        }
    }

    std::vector<VertexAttribute> LitVertexLayout()
    {
        return {
            { VertexAttributeSemantic::Position, 0, 0, 3 },
            { VertexAttributeSemantic::Normal, 1, 3 * sizeof(float), 3 },
            { VertexAttributeSemantic::TexCoord0, 2, 6 * sizeof(float), 2 },
        };
    }

    std::vector<VertexAttribute> LitVertexChunkLayout()
    {
        std::vector<VertexAttribute> layout = LitVertexLayout();
        layout.push_back({ VertexAttributeSemantic::TexCoord1, 3, 8 * sizeof(float), 2 });
        layout.push_back({ VertexAttributeSemantic::TexCoord2, 4, 10 * sizeof(float), 3 });
        return layout;
    }

    MeshDescription BuildLitMeshDescription(const PrimitiveData& data, float creaseAngleDegrees, LitMeshInfo* info)
    {
        MeshDescription m;
        m.layout = LitVertexLayout();
        m.vertexStrideBytes = LitVertexFloats * sizeof(float);
        m.topology = PrimitiveTopology::Triangles;
        const size_t triangleCount = data.triangles.size() / 3;
        const bool hasUVs = data.uvs.size() == data.vertices.size() && !data.uvs.empty();
        const bool hasNormals = data.normals.size() == data.vertices.size() && !data.normals.empty();
        if (info) *info = { hasUVs, 0, triangleCount };
        if (data.pointCloud || triangleCount == 0) return m;

        // Yüz normalleri (birim) ve her köşenin iç açısı.
        std::vector<D3> faceNormal(triangleCount);
        std::vector<std::array<double, 3>> cornerAngle(triangleCount);
        for (size_t t = 0; t < triangleCount; ++t)
        {
            const D3 p[3] = { ToD(data.vertices[data.triangles[t * 3]]), ToD(data.vertices[data.triangles[t * 3 + 1]]),
                ToD(data.vertices[data.triangles[t * 3 + 2]]) };
            faceNormal[t] = Norm(Cross(Sub(p[1], p[0]), Sub(p[2], p[0])));
            for (int c = 0; c < 3; ++c)
                cornerAngle[t][c] = AngleBetween(Sub(p[(c + 1) % 3], p[c]), Sub(p[(c + 2) % 3], p[c]));
        }

        // Konuma göre köşe grupları: aynı noktadaki farklı dizinler (UV dikişi) de normal paylaşımına katılır.
        std::map<PointKey, std::vector<std::pair<size_t, int>>> cornersAtPoint; // (üçgen, köşe)
        for (size_t t = 0; t < triangleCount; ++t)
            for (int c = 0; c < 3; ++c)
                cornersAtPoint[KeyOf(data.vertices[data.triangles[t * 3 + c]])].push_back({ t, c });

        const double cosCrease = std::cos(std::clamp(static_cast<double>(creaseAngleDegrees), 0.0, 180.0) * 3.14159265358979323846 / 180.0);
        // Çıkış köşeleri: (kaynak dizin, nicelenmiş normal) çifti başına bir köşe.
        std::map<std::tuple<uint32_t, int, int, int>, uint32_t> outIndex;
        auto emit = [&](uint32_t source, const D3& n) -> uint32_t {
            const auto q = [](double v) { return static_cast<int>(std::lround(v * 1e4)); };
            const auto key = std::make_tuple(source, q(n.x), q(n.y), q(n.z));
            const auto it = outIndex.find(key);
            if (it != outIndex.end()) return it->second;
            const Vec3& p = data.vertices[source];
            const Vec2 uv = hasUVs ? data.uvs[source] : Vec2{ 0.0f, 0.0f };
            m.vertices.insert(m.vertices.end(), { p.x, p.y, p.z, static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z), uv.x, uv.y });
            const uint32_t index = static_cast<uint32_t>(m.vertices.size() / LitVertexFloats - 1);
            outIndex.emplace(key, index);
            return index;
        };

        m.indices.reserve(data.triangles.size());
        for (size_t t = 0; t < triangleCount; ++t)
        {
            for (int c = 0; c < 3; ++c)
            {
                const uint32_t source = data.triangles[t * 3 + c];
                D3 n;
                if (hasNormals)
                {
                    n = Norm(ToD(data.normals[source]));
                }
                else
                {
                    for (const auto& [ot, oc] : cornersAtPoint[KeyOf(data.vertices[source])])
                        if (Dot(faceNormal[ot], faceNormal[t]) >= cosCrease - 1e-9)
                            n = Add(n, Mul(faceNormal[ot], cornerAngle[ot][oc]));
                    n = Len(n) > 1e-12 ? Norm(n) : faceNormal[t];
                }
                m.indices.push_back(emit(source, n));
            }
        }
        if (info) info->vertexCount = m.vertices.size() / LitVertexFloats;
        return m;
    }

    PreparedLitMesh PrepareLitMesh(const PrimitiveData& data, float creaseAngleDegrees)
    {
        PreparedLitMesh out;
        out.mass = ComputeMassProperties(data);
        out.cullBackFaces = CanCullBackFaces(out.mass);
        if (out.cullBackFaces && !out.mass.outwardOriented)
        {
            PrimitiveData flipped = data;
            FlipWinding(flipped);
            out.mesh = BuildLitMeshDescription(flipped, creaseAngleDegrees, &out.info);
        }
        else
        {
            out.mesh = BuildLitMeshDescription(data, creaseAngleDegrees, &out.info);
        }
        return out;
    }
}
