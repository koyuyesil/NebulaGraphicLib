#include "PrimitiveFactory.h"

#include <algorithm>
#include <cmath>

namespace Nebula::Geometry
{
    namespace
    {
        constexpr float Pi = 3.14159265358979323846f;

        Vec3 Normalize(Vec3 v)
        {
            const float magnitude = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
            if (magnitude <= 1e-6f)
            {
                return {};
            }

            return { v.x / magnitude, v.y / magnitude, v.z / magnitude };
        }

        void AddTriangleLines(const std::vector<uint32_t>& triangles, std::vector<uint32_t>& lines)
        {
            for (size_t index = 0; index + 2 < triangles.size(); index += 3)
            {
                const uint32_t i0 = triangles[index];
                const uint32_t i1 = triangles[index + 1];
                const uint32_t i2 = triangles[index + 2];
                lines.insert(lines.end(), { i0, i1, i1, i2, i2, i0 });
            }
        }

        class StaticPrimitiveGenerator final : public IPrimitiveGenerator
        {
        public:
            StaticPrimitiveGenerator(std::string name, PrimitiveData data)
                : m_name(std::move(name)), m_data(std::move(data)) {}

            std::string Name() const override { return m_name; }
            PrimitiveData Generate() const override { return m_data; }

        private:
            std::string m_name;
            PrimitiveData m_data;
        };

        PrimitiveData BuildIcosahedron() { PrimitiveData d; float p=(1+std::sqrt(5.0f))*0.5f; float a=1.0f/p,b=1.0f; d.vertices={{-a,0,b},{a,0,b},{-a,0,-b},{a,0,-b},{0,b,a},{0,b,-a},{0,-b,a},{0,-b,-a},{b,a,0},{-b,a,0},{b,-a,0},{-b,-a,0}}; for(auto&v:d.vertices)v=Normalize(v); d.triangles={0,1,4,0,4,9,9,4,5,4,8,5,4,1,8,8,1,10,8,10,3,5,8,3,5,3,2,2,3,7,7,3,10,7,10,6,7,6,11,11,6,0,0,6,1,6,10,1,9,5,2,9,2,11,9,11,0,11,2,7}; AddTriangleLines(d.triangles,d.lines); return d; }
        PrimitiveData BuildUVSphere() { PrimitiveData d; int lat=12,lon=24; for(int y=0;y<=lat;++y){ float v=float(y)/lat; float th=v*Pi; for(int x=0;x<=lon;++x){ float u=float(x)/lon; float ph=u*2*Pi; d.vertices.push_back({std::sin(th)*std::cos(ph),std::cos(th),std::sin(th)*std::sin(ph)}); }} for(int y=0;y<lat;++y)for(int x=0;x<lon;++x){ uint32_t i=y*(lon+1)+x,n=i+lon+1; d.triangles.insert(d.triangles.end(),{i,n,i+1,i+1,n,n+1}); } AddTriangleLines(d.triangles,d.lines); return d; }
        PrimitiveData BuildFibonacci() { PrimitiveData d; d.pointCloud=true; int c=600; float ga=Pi*(3-std::sqrt(5.0f)); for(int i=0;i<c;++i){ float y=1-(2.0f*i)/(c-1); float r=std::sqrt(std::max(0.0f,1-y*y)); float t=ga*i; d.vertices.push_back({std::cos(t)*r,y,std::sin(t)*r}); d.lines.push_back(i);} return d; }
    }

    std::vector<std::shared_ptr<IPrimitiveGenerator>> PrimitiveFactory::CreateDefaultPipeline()
    {
        auto l1 = BuildIcosahedron();
        auto l2 = BuildUVSphere();

        std::vector<std::shared_ptr<IPrimitiveGenerator>> generators;
        generators.push_back(std::make_shared<StaticPrimitiveGenerator>("Icosahedron (L1)", l1));
        generators.push_back(std::make_shared<StaticPrimitiveGenerator>("UV Sphere (L2 Debug)", l2));
        generators.push_back(std::make_shared<StaticPrimitiveGenerator>("Cube Sphere (L3)", l2));
        generators.push_back(std::make_shared<StaticPrimitiveGenerator>("Icosphere L1 (L4)", l1));
        generators.push_back(std::make_shared<StaticPrimitiveGenerator>("Icosphere L2 (L4)", l1));
        generators.push_back(std::make_shared<StaticPrimitiveGenerator>("Icosphere L3+ (L5)", l2));
        generators.push_back(std::make_shared<StaticPrimitiveGenerator>("Fibonacci Distribution (L6)", BuildFibonacci()));
        return generators;
    }

    MeshDescription PrimitiveFactory::BuildMesh(const PrimitiveData& data, bool wireframe)
    {
        MeshDescription mesh;
        mesh.layout = {{VertexAttributeSemantic::Position, 0, 0, 3}};
        mesh.vertexStrideBytes = 3 * sizeof(float);

        for (const auto& v : data.vertices)
        {
            mesh.vertices.insert(mesh.vertices.end(), { v.x, v.y, v.z });
        }

        mesh.indices = wireframe ? data.lines : data.triangles;
        mesh.topology = wireframe ? PrimitiveTopology::Lines : PrimitiveTopology::Triangles;
        return mesh;
    }

    MeshDescription PrimitiveFactory::BuildPointMesh(const PrimitiveData& data)
    {
        MeshDescription mesh = BuildMesh(data, true);
        mesh.indices.clear();
        for (uint32_t i = 0; i < data.vertices.size(); ++i)
        {
            mesh.indices.push_back(i);
        }
        mesh.topology = PrimitiveTopology::Points;
        return mesh;
    }
}
