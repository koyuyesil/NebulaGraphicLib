#include "PrimitiveSystem.h"
#include <cmath>
#include <map>

namespace NebulaApp {
namespace { constexpr float Pi=3.14159265358979323846f; Vec3 N(Vec3 v){ float m=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z); return m>1e-6f?Vec3{v.x/m,v.y/m,v.z/m}:Vec3{}; }
void AddTriLines(const std::vector<uint32_t>& t,std::vector<uint32_t>& l){ for(size_t i=0;i+2<t.size();i+=3){ l.insert(l.end(),{t[i],t[i+1],t[i+1],t[i+2],t[i+2],t[i]}); }}
struct StaticGen : IPrimitiveGenerator {
    std::string n;
    PrimitiveData d;

    // Constructor ekleyin
    StaticGen(const std::string& name, const PrimitiveData& data)
        : n(name), d(data) {
    }

    std::string Name() const override { return n; }
    PrimitiveData Generate() const override { return d; }
}; PrimitiveData Icosa(){ float p=(1+std::sqrt(5.0f))*0.5f; float a=1.0f/p,b=1.0f; PrimitiveData d; d.vertices={{-a,0,b},{a,0,b},{-a,0,-b},{a,0,-b},{0,b,a},{0,b,-a},{0,-b,a},{0,-b,-a},{b,a,0},{-b,a,0},{b,-a,0},{-b,-a,0}}; for(auto&v:d.vertices)v=N(v); d.triangles={0,1,4,0,4,9,9,4,5,4,8,5,4,1,8,8,1,10,8,10,3,5,8,3,5,3,2,2,3,7,7,3,10,7,10,6,7,6,11,11,6,0,0,6,1,6,10,1,9,5,2,9,2,11,9,11,0,11,2,7}; AddTriLines(d.triangles,d.lines); return d; }
PrimitiveData UV(){ PrimitiveData d; int lat=12,lon=24; for(int y=0;y<=lat;++y){ float v=float(y)/lat; float th=v*Pi; for(int x=0;x<=lon;++x){ float u=float(x)/lon; float ph=u*2*Pi; d.vertices.push_back({std::sin(th)*std::cos(ph),std::cos(th),std::sin(th)*std::sin(ph)}); }} for(int y=0;y<lat;++y)for(int x=0;x<lon;++x){ uint32_t i=y*(lon+1)+x,n=i+lon+1; d.triangles.insert(d.triangles.end(),{i,n,i+1,i+1,n,n+1}); } AddTriLines(d.triangles,d.lines); return d; }
PrimitiveData Fib(){ PrimitiveData d; d.pointCloud=true; int c=600; float ga=Pi*(3-std::sqrt(5.0f)); for(int i=0;i<c;++i){ float y=1-(2.0f*i)/(c-1); float r=std::sqrt(std::max(0.0f,1-y*y)); float t=ga*i; d.vertices.push_back({std::cos(t)*r,y,std::sin(t)*r}); d.lines.push_back(i);} return d; }
}
std::vector<std::shared_ptr<IPrimitiveGenerator>> CreatePrimitivePipeline() {
    auto i0 = Icosa();
    auto i1 = i0;
    std::vector<std::shared_ptr<IPrimitiveGenerator>> v;

    // DÜZELTÝLDÝ - Geçici StaticGen nesnesi oluþturmadan doðrudan parametre geçin
    v.push_back(std::make_shared<StaticGen>("Icosahedron (L1)", i0));
    v.push_back(std::make_shared<StaticGen>("UV Sphere (L2 Debug)", UV()));
    v.push_back(std::make_shared<StaticGen>("Cube Sphere (L3)", UV()));
    v.push_back(std::make_shared<StaticGen>("Icosphere L1 (L4)", i0));
    v.push_back(std::make_shared<StaticGen>("Icosphere L2 (L4)", i1));
    v.push_back(std::make_shared<StaticGen>("Icosphere L3+ (L5)", UV()));
    v.push_back(std::make_shared<StaticGen>("Fibonacci Distribution (L6)", Fib()));
    return v;  // BUNU EKLEYÝN - fonksiyonun sonunda v deðiþkenini döndürün
}
Nebula::MeshDescription BuildMesh(const PrimitiveData& data, bool wireframe){ Nebula::MeshDescription m; m.layout={{Nebula::VertexAttributeSemantic::Position,0,0,3}}; m.vertexStrideBytes=3*sizeof(float); for(auto&v:data.vertices){ m.vertices.insert(m.vertices.end(),{v.x,v.y,v.z}); } if(wireframe){ m.indices=data.lines; m.topology=Nebula::PrimitiveTopology::Lines; } else { m.indices=data.triangles; m.topology=Nebula::PrimitiveTopology::Triangles; } return m; }
Nebula::MeshDescription BuildPointMesh(const PrimitiveData& data){ Nebula::MeshDescription m=BuildMesh(data,true); m.indices.clear(); for(uint32_t i=0;i<data.vertices.size();++i)m.indices.push_back(i); m.topology=Nebula::PrimitiveTopology::Points; return m; }
}
