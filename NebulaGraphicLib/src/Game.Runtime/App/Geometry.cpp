#include "Geometry.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace Nebula::App
{
    namespace
    {
        constexpr float Pi = 3.14159265358979323846f;
        Vec3 Normalize(Vec3 v){ const float m=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z); return {v.x/m,v.y/m,v.z/m}; }
        uint32_t midpoint(uint32_t a,uint32_t b,std::vector<Vertex>& verts,std::map<std::pair<uint32_t,uint32_t>,uint32_t>& cache){ auto k=std::minmax(a,b); auto it=cache.find(k); if(it!=cache.end()) return it->second; Vec3 p{(verts[a].position.x+verts[b].position.x)*0.5f,(verts[a].position.y+verts[b].position.y)*0.5f,(verts[a].position.z+verts[b].position.z)*0.5f}; p=Normalize(p); verts.push_back({p}); uint32_t idx=(uint32_t)verts.size()-1; cache[k]=idx; return idx; }
    }

    IcosphereMesh::IcosphereMesh(int level) : m_level(level) {}
    UVSphereMesh::UVSphereMesh(int stacks, int slices) : m_stacks(stacks), m_slices(slices) {}

    void IcosphereMesh::Build()
    {
        m_vertices.clear(); m_indices.clear();
        const float t=(1.0f+std::sqrt(5.0f))*0.5f;
        std::vector<Vec3> base={{-1,t,0},{1,t,0},{-1,-t,0},{1,-t,0},{0,-1,t},{0,1,t},{0,-1,-t},{0,1,-t},{t,0,-1},{t,0,1},{-t,0,-1},{-t,0,1}};
        for(auto& p:base) m_vertices.push_back({Normalize(p)});
        m_indices={0,11,5,0,5,1,0,1,7,0,7,10,0,10,11,1,5,9,5,11,4,11,10,2,10,7,6,7,1,8,3,9,4,3,4,2,3,2,6,3,6,8,3,8,9,4,9,5,2,4,11,6,2,10,8,6,7,9,8,1};
        if(m_level==1){ std::map<std::pair<uint32_t,uint32_t>,uint32_t> cache; std::vector<uint32_t> out; out.reserve(m_indices.size()*4); for(size_t i=0;i<m_indices.size();i+=3){ uint32_t a=m_indices[i],b=m_indices[i+1],c=m_indices[i+2]; uint32_t ab=midpoint(a,b,m_vertices,cache),bc=midpoint(b,c,m_vertices,cache),ca=midpoint(c,a,m_vertices,cache); out.insert(out.end(),{a,ab,ca,b,bc,ab,c,ca,bc,ab,bc,ca}); } m_indices=std::move(out);}    }

    void UVSphereMesh::Build()
    {
        m_vertices.clear(); m_indices.clear();
        for(int stack=0; stack<=m_stacks; ++stack){ float v=(float)stack/(float)m_stacks; float phi=v*Pi; float y=std::cos(phi); float r=std::sin(phi); for(int slice=0; slice<=m_slices; ++slice){ float u=(float)slice/(float)m_slices; float theta=u*2.0f*Pi; m_vertices.push_back({{r*std::cos(theta), y, r*std::sin(theta)}}); }}
        for(int stack=0; stack<m_stacks; ++stack){ for(int slice=0; slice<m_slices; ++slice){ uint32_t i0=stack*(m_slices+1)+slice,i1=i0+1,i2=(stack+1)*(m_slices+1)+slice,i3=i2+1; if(stack!=0){ m_indices.insert(m_indices.end(),{i0,i2,i1}); } if(stack!=m_stacks-1){ m_indices.insert(m_indices.end(),{i1,i2,i3}); } }}
    }

    void CubeMesh::Build()
    {
        m_vertices = {
            {{-1.0f, -1.0f, -1.0f}}, {{1.0f, -1.0f, -1.0f}}, {{1.0f, 1.0f, -1.0f}}, {{-1.0f, 1.0f, -1.0f}},
            {{-1.0f, -1.0f, 1.0f}},  {{1.0f, -1.0f, 1.0f}},  {{1.0f, 1.0f, 1.0f}},  {{-1.0f, 1.0f, 1.0f}}
        };
        m_indices = {
            0,1,2, 0,2,3,
            4,6,5, 4,7,6,
            0,4,5, 0,5,1,
            1,5,6, 1,6,2,
            2,6,7, 2,7,3,
            3,7,4, 3,4,0
        };
    }

    MeshPtr GeometryFactory::CreateIcosphere(int level){ std::string k="ico_"+std::to_string(level); auto it=m_cache.find(k); if(it!=m_cache.end()) return it->second; auto m=std::make_shared<IcosphereMesh>(level); m->Build(); m_cache[k]=m; return m; }
    MeshPtr GeometryFactory::CreateUVSphere(int stacks, int slices){ std::string k="uv_"+std::to_string(stacks)+"_"+std::to_string(slices); auto it=m_cache.find(k); if(it!=m_cache.end()) return it->second; auto m=std::make_shared<UVSphereMesh>(stacks,slices); m->Build(); m_cache[k]=m; return m; }
    MeshPtr GeometryFactory::CreateCube(){ const std::string k="cube"; auto it=m_cache.find(k); if(it!=m_cache.end()) return it->second; auto m=std::make_shared<CubeMesh>(); m->Build(); m_cache[k]=m; return m; }
}
