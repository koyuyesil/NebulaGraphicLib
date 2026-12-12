#include "MeshProcessing.h"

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

    void FlipWinding(PrimitiveData& data)
    {
        for (size_t t = 0; t + 2 < data.triangles.size(); t += 3) std::swap(data.triangles[t + 1], data.triangles[t + 2]);
        for (Vec3& n : data.normals) n = { -n.x, -n.y, -n.z };
    }

    MassProperties ComputeMassProperties(const PrimitiveData& data)
    {
        MassProperties r;
        const size_t triangleCount = data.triangles.size() / 3;
        if (data.pointCloud || triangleCount == 0) return r;

        // Kapalılık: aynı konumdaki köşeler birleştirilerek (UV dikişleri ağı açmaz) kenar sayımı.
        std::map<PointKey, uint32_t> weld;
        std::vector<uint32_t> welded(data.vertices.size());
        for (size_t i = 0; i < data.vertices.size(); ++i)
            welded[i] = weld.emplace(KeyOf(data.vertices[i]), static_cast<uint32_t>(weld.size())).first->second;
        std::map<std::pair<uint32_t, uint32_t>, int> edgeUse;
        std::map<std::pair<uint32_t, uint32_t>, int> directedUse;
        for (size_t t = 0; t < triangleCount; ++t)
        {
            const uint32_t w0 = welded[data.triangles[t * 3]], w1 = welded[data.triangles[t * 3 + 1]], w2 = welded[data.triangles[t * 3 + 2]];
            if (w0 == w1 || w1 == w2 || w0 == w2) continue; // sıfır alanlı (kutup) üçgen: ağın yüzeyine katkısı yok
            for (int c = 0; c < 3; ++c)
            {
                uint32_t a = welded[data.triangles[t * 3 + c]], b = welded[data.triangles[t * 3 + (c + 1) % 3]];
                ++directedUse[{ a, b }];
                if (a > b) std::swap(a, b);
                ++edgeUse[{ a, b }];
            }
        }
        for (const auto& [edge, count] : edgeUse)
        {
            if (count == 1) ++r.openEdges;
            else if (count > 2) ++r.nonManifoldEdges;
        }
        r.closed = r.openEdges == 0 && r.nonManifoldEdges == 0;
        r.consistentWinding = true;
        for (const auto& [edge, count] : directedUse)
            if (count > 1) { r.consistentWinding = false; break; }

        // Eberly 2002: her üçgen orijinle bir dörtyüzlü oluşturur; integral alt ifadeleri (f1, f2, f3, g0..g2)
        // ile 1, x, y, z, x², y², z², xy, yz, zx hacim integralleri kesin toplanır.
        double intg[10] = {};
        auto subexpressions = [](double w0, double w1, double w2, double& f1, double& f2, double& f3, double& g0, double& g1, double& g2) {
            const double temp0 = w0 + w1;
            f1 = temp0 + w2;
            const double temp1 = w0 * w0;
            const double temp2 = temp1 + w1 * temp0;
            f2 = temp2 + w2 * f1;
            f3 = w0 * temp1 + w1 * temp2 + w2 * f2;
            g0 = f2 + w0 * (f1 + w0);
            g1 = f2 + w1 * (f1 + w1);
            g2 = f2 + w2 * (f1 + w2);
        };
        for (size_t t = 0; t < triangleCount; ++t)
        {
            const D3 p0 = ToD(data.vertices[data.triangles[t * 3]]);
            const D3 p1 = ToD(data.vertices[data.triangles[t * 3 + 1]]);
            const D3 p2 = ToD(data.vertices[data.triangles[t * 3 + 2]]);
            const D3 d = Cross(Sub(p1, p0), Sub(p2, p0));
            double f1x, f2x, f3x, g0x, g1x, g2x, f1y, f2y, f3y, g0y, g1y, g2y, f1z, f2z, f3z, g0z, g1z, g2z;
            subexpressions(p0.x, p1.x, p2.x, f1x, f2x, f3x, g0x, g1x, g2x);
            subexpressions(p0.y, p1.y, p2.y, f1y, f2y, f3y, g0y, g1y, g2y);
            subexpressions(p0.z, p1.z, p2.z, f1z, f2z, f3z, g0z, g1z, g2z);
            intg[0] += d.x * f1x;
            intg[1] += d.x * f2x;
            intg[2] += d.y * f2y;
            intg[3] += d.z * f2z;
            intg[4] += d.x * f3x;
            intg[5] += d.y * f3y;
            intg[6] += d.z * f3z;
            intg[7] += d.x * (p0.y * g0x + p1.y * g1x + p2.y * g2x);
            intg[8] += d.y * (p0.z * g0y + p1.z * g1y + p2.z * g2y);
            intg[9] += d.z * (p0.x * g0z + p1.x * g1z + p2.x * g2z);
        }
        static const double mult[10] = { 1.0 / 6, 1.0 / 24, 1.0 / 24, 1.0 / 24, 1.0 / 60, 1.0 / 60, 1.0 / 60, 1.0 / 120, 1.0 / 120, 1.0 / 120 };
        for (int i = 0; i < 10; ++i) intg[i] *= mult[i];

        // Yönelim içe dönükse (normaller içeri bakıyorsa) tüm integrallerin işareti ters çıkar: dış yönelime çevrilir.
        r.outwardOriented = intg[0] > 0.0;
        if (intg[0] < 0.0) for (double& v : intg) v = -v;
        const double volume = intg[0];
        if (!r.closed || volume <= 1e-15) return r;

        r.volume = volume;
        const double cx = intg[1] / volume, cy = intg[2] / volume, cz = intg[3] / volume;
        r.centroid = { cx, cy, cz };
        // Kütle merkezine göre (paralel eksen teoremiyle orijinden taşınarak), birim yoğunluk.
        const double ixx = intg[5] + intg[6] - volume * (cy * cy + cz * cz);
        const double iyy = intg[4] + intg[6] - volume * (cz * cz + cx * cx);
        const double izz = intg[4] + intg[5] - volume * (cx * cx + cy * cy);
        const double ixy = -(intg[7] - volume * cx * cy);
        const double iyz = -(intg[8] - volume * cy * cz);
        const double ixz = -(intg[9] - volume * cz * cx);
        r.inertia = { ixx, iyy, izz, ixy, iyz, ixz };
        r.valid = true;
        return r;
    }
}
