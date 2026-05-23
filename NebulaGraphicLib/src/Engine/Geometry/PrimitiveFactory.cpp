#include "PrimitiveFactory.h"

#include <algorithm>
#include <cmath>

namespace Nebula::Geometry {
namespace {
constexpr float kPi = 3.14159265358979323846f;

Vec3 Normalize(Vec3 v) {
    const float m = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return m > 1e-6f ? Vec3{ v.x / m, v.y / m, v.z / m } : Vec3{};
}

void AddTriLines(const std::vector<uint32_t>& triangles, std::vector<uint32_t>& lines) {
    for (size_t i = 0; i + 2 < triangles.size(); i += 3) {
        lines.insert(lines.end(), { triangles[i], triangles[i + 1], triangles[i + 1], triangles[i + 2], triangles[i + 2], triangles[i] });
    }
}

class StaticGenerator final : public IPrimitiveGenerator {
public:
    StaticGenerator(std::string name, PrimitiveData data) : m_name(std::move(name)), m_data(std::move(data)) {}
    std::string Name() const override { return m_name; }
    PrimitiveData Generate() const override { return m_data; }
private:
    std::string m_name;
    PrimitiveData m_data;
};

PrimitiveData BuildIcosahedron() { PrimitiveData d; float p = (1 + std::sqrt(5.0f)) * 0.5f; float a = 1.0f / p, b = 1.0f; d.vertices = {{-a,0,b},{a,0,b},{-a,0,-b},{a,0,-b},{0,b,a},{0,b,-a},{0,-b,a},{0,-b,-a},{b,a,0},{-b,a,0},{b,-a,0},{-b,-a,0}}; for (auto& v : d.vertices) v = Normalize(v); d.triangles = {0,1,4,0,4,9,9,4,5,4,8,5,4,1,8,8,1,10,8,10,3,5,8,3,5,3,2,2,3,7,7,3,10,7,10,6,7,6,11,11,6,0,0,6,1,6,10,1,9,5,2,9,2,11,9,11,0,11,2,7}; AddTriLines(d.triangles, d.lines); return d; }
PrimitiveData BuildUvSphere() { PrimitiveData d; constexpr int lat = 12, lon = 24; for (int y = 0; y <= lat; ++y) { float v = float(y) / lat; float th = v * kPi; for (int x = 0; x <= lon; ++x) { float u = float(x) / lon; float ph = u * 2 * kPi; d.vertices.push_back({std::sin(th)*std::cos(ph),std::cos(th),std::sin(th)*std::sin(ph)}); } } for (int y = 0; y < lat; ++y) for (int x = 0; x < lon; ++x) { uint32_t i = y * (lon + 1) + x, n = i + lon + 1; d.triangles.insert(d.triangles.end(), {i,n,i+1,i+1,n,n+1}); } AddTriLines(d.triangles, d.lines); return d; }
PrimitiveData BuildFibonacci() { PrimitiveData d; d.pointCloud = true; constexpr int c = 600; float ga = kPi * (3 - std::sqrt(5.0f)); for (int i = 0; i < c; ++i) { float y = 1 - (2.0f * i) / (c - 1); float r = std::sqrt(std::max(0.0f, 1 - y * y)); float t = ga * i; d.vertices.push_back({ std::cos(t) * r,y,std::sin(t) * r }); } return d; }
} // namespace

std::vector<std::shared_ptr<IPrimitiveGenerator>> CreateDefaultPrimitivePipeline() {
    auto ico = BuildIcosahedron();
    std::vector<std::shared_ptr<IPrimitiveGenerator>> pipeline;
    pipeline.push_back(std::make_shared<StaticGenerator>("Icosahedron (L1)", ico));
    pipeline.push_back(std::make_shared<StaticGenerator>("UV Sphere (L2 Debug)", BuildUvSphere()));
    pipeline.push_back(std::make_shared<StaticGenerator>("Cube Sphere (L3)", BuildUvSphere()));
    pipeline.push_back(std::make_shared<StaticGenerator>("Icosphere L1 (L4)", ico));
    pipeline.push_back(std::make_shared<StaticGenerator>("Icosphere L2 (L4)", ico));
    pipeline.push_back(std::make_shared<StaticGenerator>("Icosphere L3+ (L5)", BuildUvSphere()));
    pipeline.push_back(std::make_shared<StaticGenerator>("Fibonacci Distribution (L6)", BuildFibonacci()));
    return pipeline;
}

MeshDescription BuildMeshDescription(const PrimitiveData& data, PrimitiveBuildOptions options) {
    MeshDescription m;
    m.layout = {{VertexAttributeSemantic::Position,0,0,3}};
    m.vertexStrideBytes = 3 * sizeof(float);
    for (const auto& v : data.vertices) { m.vertices.insert(m.vertices.end(), {v.x,v.y,v.z}); }
    if (options.asPoints || data.pointCloud) { m.topology = PrimitiveTopology::Points; m.indices.resize(data.vertices.size()); for (uint32_t i = 0; i < data.vertices.size(); ++i) m.indices[i] = i; return m; }
    if (options.wireframe) { m.indices = data.lines; m.topology = PrimitiveTopology::Lines; }
    else { m.indices = data.triangles; m.topology = PrimitiveTopology::Triangles; }
    return m;
}

PrimitiveData TransformPrimitive(const PrimitiveData& source, const Vec3& position, const Vec3& rotation, const Vec3& scale) {
    auto rotX=[&](Vec3 p){ float s=std::sin(rotation.x), c=std::cos(rotation.x); return Vec3{p.x,p.y*c-p.z*s,p.y*s+p.z*c}; };
    auto rotY=[&](Vec3 p){ float s=std::sin(rotation.y), c=std::cos(rotation.y); return Vec3{p.x*c+p.z*s,p.y,-p.x*s+p.z*c}; };
    auto rotZ=[&](Vec3 p){ float s=std::sin(rotation.z), c=std::cos(rotation.z); return Vec3{p.x*c-p.y*s,p.x*s+p.y*c,p.z}; };
    PrimitiveData out = source;
    for (auto& v : out.vertices) { Vec3 p{v.x,v.y,v.z}; p=rotZ(rotY(rotX(p))); p.x*=scale.x; p.y*=scale.y; p.z*=scale.z; p.x+=position.x; p.y+=position.y; p.z+=position.z; v={p.x,p.y,p.z}; }
    return out;
}

} // namespace Nebula::Geometry
