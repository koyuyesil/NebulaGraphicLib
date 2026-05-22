#include "EngineModules.h"

#include <sstream>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#endif

namespace Nebula::App
{
    Mat4 TransformComponent::WorldMatrix() const
    {
        return Mat4::Multiply(Mat4::Multiply(Mat4::Translation(position), Mat4::RotationXYZ(rotationEuler)), Mat4::Scale(scale));
    }

    std::shared_ptr<Nebula::Mesh> WireframePipeline::BuildRenderMesh(const IMesh& mesh, const TransformComponent& transform, float, bool) const
    {
        const Mat4 world = transform.WorldMatrix();
        Nebula::MeshDescription desc{};
        desc.topology = Nebula::PrimitiveTopology::Lines;
        desc.vertexStrideBytes = sizeof(float) * 3;
        desc.layout = {{Nebula::VertexAttributeSemantic::Position,0,0,3}};
        const auto& verts = mesh.GetVertices();
        desc.vertices.reserve(verts.size() * 3);
        for (const auto& v : verts)
        {
            const float x=v.position.x,y=v.position.y,z=v.position.z;
            desc.vertices.push_back(world.m[0]*x+world.m[4]*y+world.m[8]*z+world.m[12]);
            desc.vertices.push_back(world.m[1]*x+world.m[5]*y+world.m[9]*z+world.m[13]);
            desc.vertices.push_back(world.m[2]*x+world.m[6]*y+world.m[10]*z+world.m[14]);
        }
        const auto& idx = mesh.GetIndices();
        for(size_t i=0;i+2<idx.size();i+=3){ desc.indices.insert(desc.indices.end(),{idx[i],idx[i+1],idx[i+1],idx[i+2],idx[i+2],idx[i]}); }
        return m_renderer.CreateMesh(desc);
    }

    void InputSystem::Poll()
    {
        aaTogglePressed = false; meshSwitchPressed = false;
        moveX = 0.0f; moveY = 0.0f; moveZ = 0.0f; yawDelta = 0.0f; scaleDelta = 0.0f;
#if defined(_WIN32)
        static bool lastAA=false, lastM=false;
        const bool aa = (GetAsyncKeyState(VK_CONTROL)&0x8000) && (GetAsyncKeyState(VK_NUMPAD1)&0x8000);
        const bool m = (GetAsyncKeyState('M')&0x8000);
        moveX += (GetAsyncKeyState('D') & 0x8000) ? 1.0f : 0.0f;
        moveX -= (GetAsyncKeyState('A') & 0x8000) ? 1.0f : 0.0f;
        moveY += (GetAsyncKeyState('R') & 0x8000) ? 1.0f : 0.0f;
        moveY -= (GetAsyncKeyState('F') & 0x8000) ? 1.0f : 0.0f;
        moveZ += (GetAsyncKeyState('W') & 0x8000) ? 1.0f : 0.0f;
        moveZ -= (GetAsyncKeyState('S') & 0x8000) ? 1.0f : 0.0f;
        yawDelta += (GetAsyncKeyState(VK_RIGHT) & 0x8000) ? 1.0f : 0.0f;
        yawDelta -= (GetAsyncKeyState(VK_LEFT) & 0x8000) ? 1.0f : 0.0f;
        scaleDelta += (GetAsyncKeyState(VK_UP) & 0x8000) ? 1.0f : 0.0f;
        scaleDelta -= (GetAsyncKeyState(VK_DOWN) & 0x8000) ? 1.0f : 0.0f;
        aaTogglePressed = aa && !lastAA;
        meshSwitchPressed = m && !lastM;
        lastAA=aa; lastM=m;
#endif
    }

    std::string DebugOverlay::Compose(float fps, bool aa, MeshType meshType, const TransformComponent& tr) const
    {
        std::ostringstream s;
        const char* meshName = meshType==MeshType::Icosphere ? "Icosphere" : (meshType==MeshType::UVSphere ? "UV Sphere" : "Cube");
        s << "FPS:" << fps << " | AA:" << (aa?"ON":"OFF") << " | Mesh:" << meshName
          << " | Pos(" << tr.position.x << "," << tr.position.y << "," << tr.position.z << ")"
          << " Rot(" << tr.rotationEuler.x << "," << tr.rotationEuler.y << "," << tr.rotationEuler.z << ")"
          << " Scale(" << tr.scale.x << "," << tr.scale.y << "," << tr.scale.z << ")";
        return s.str();
    }
}
