#include "EngineModules.h"

#include <sstream>
#include <iostream>
#include <algorithm>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#endif

namespace Nebula::App
{
    Vec3 Camera::Forward() const
    {
        const float cp = std::cos(pitch), sp = std::sin(pitch), cy = std::cos(yaw), sy = std::sin(yaw);
        return Vec3::Normalize({sy * cp, sp, cy * cp});
    }
    Vec3 Camera::Right() const { return Vec3::Normalize(Vec3::Cross(Forward(), {0.0f, 1.0f, 0.0f})); }
    Vec3 Camera::Up() const { return Vec3::Normalize(Vec3::Cross(Right(), Forward())); }

    Mat4 TransformComponent::WorldMatrix() const
    {
        return Mat4::Multiply(Mat4::Translation(position), Mat4::Scale(scale));
    }

    std::shared_ptr<Nebula::Mesh> WireframePipeline::BuildRenderMesh(const IShape& shape, const TransformComponent& transform, const Camera& camera) const
    {
        const Mat4 world = transform.WorldMatrix();
        Nebula::MeshDescription desc{};
        desc.topology = Nebula::PrimitiveTopology::Lines;
        desc.vertexStrideBytes = sizeof(float) * 3;
        desc.layout = {{Nebula::VertexAttributeSemantic::Position, 0, 0, 3}};

        const auto& verts = shape.GetVertices();
        desc.vertices.reserve(verts.size() * 3);

        const Vec3 f = camera.Forward();
        const Vec3 r = camera.Right();
        const Vec3 u = camera.Up();
        for (const auto& v : verts)
        {
            const float x = v.position.x, y = v.position.y, z = v.position.z;
            Vec3 p{world.m[0] * x + world.m[12], world.m[5] * y + world.m[13], world.m[10] * z + world.m[14]};
            Vec3 rel = p - camera.position;
            Vec3 view{Vec3::Dot(rel, r), Vec3::Dot(rel, u), Vec3::Dot(rel, f)};
            const float z = (view.z < 0.1f) ? 0.1f : view.z;
            constexpr float invTanHalfFov = 1.0f / 0.57735026919f; // fov ~60deg
            const float ndcX = (view.x * invTanHalfFov) / z;
            const float ndcY = (view.y * invTanHalfFov) / z;
            const float ndcZ = std::min(1.0f, z / 50.0f);
            desc.vertices.insert(desc.vertices.end(), {ndcX, ndcY, ndcZ});
        }

        const auto& idx = shape.GetIndices();
        for (size_t i = 0; i + 2 < idx.size(); i += 3) desc.indices.insert(desc.indices.end(), {idx[i], idx[i + 1], idx[i + 1], idx[i + 2], idx[i + 2], idx[i]});
        return m_renderer.CreateMesh(desc);
    }

    void InputSystem::Poll()
    {
        aaTogglePressed = false; meshSwitchPressed = false;
        moveForward = 0.0f; moveRight = 0.0f; moveUp = 0.0f; yawDelta = 0.0f; pitchDelta = 0.0f;
#if defined(_WIN32)
        static bool lastAA = false, lastM = false;
        const bool aa = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_NUMPAD1) & 0x8000);
        const bool m = (GetAsyncKeyState('M') & 0x8000);

        moveForward += (GetAsyncKeyState('W') & 0x8000) ? 1.0f : 0.0f;
        moveForward -= (GetAsyncKeyState('S') & 0x8000) ? 1.0f : 0.0f;
        moveRight += (GetAsyncKeyState('D') & 0x8000) ? 1.0f : 0.0f;
        moveRight -= (GetAsyncKeyState('A') & 0x8000) ? 1.0f : 0.0f;
        moveUp += (GetAsyncKeyState('R') & 0x8000) ? 1.0f : 0.0f;
        moveUp -= (GetAsyncKeyState('F') & 0x8000) ? 1.0f : 0.0f;

        yawDelta += (GetAsyncKeyState(VK_RIGHT) & 0x8000) ? 1.0f : 0.0f;
        yawDelta -= (GetAsyncKeyState(VK_LEFT) & 0x8000) ? 1.0f : 0.0f;
        pitchDelta += (GetAsyncKeyState(VK_UP) & 0x8000) ? 1.0f : 0.0f;
        pitchDelta -= (GetAsyncKeyState(VK_DOWN) & 0x8000) ? 1.0f : 0.0f;

        aaTogglePressed = aa && !lastAA;
        meshSwitchPressed = m && !lastM;
        lastAA = aa; lastM = m;
#endif
    }

    void OSDRenderer::Initialize(void* nativeWindow)
    {
        m_nativeWindow = nativeWindow;
    }

    std::string OSDRenderer::Compose(float fps, bool aa, MeshType meshType, const Camera& camera, const TransformComponent& objectTransform) const
    {
        std::ostringstream s;
        const char* meshName = meshType == MeshType::IcosphereL1 ? "Icosphere L1" : (meshType == MeshType::UVSphere ? "UV Sphere" : "Cube");
        s << "FPS:" << fps << " | AA:" << (aa ? "ON" : "OFF") << " | Mesh:" << meshName
          << " | CamPos(" << camera.position.x << "," << camera.position.y << "," << camera.position.z << ")"
          << " CamRot(p=" << camera.pitch << ",y=" << camera.yaw << ",r=" << camera.roll << ")"
          << " | ObjPos(" << objectTransform.position.x << "," << objectTransform.position.y << "," << objectTransform.position.z << ")";
        return s.str();
    }

    void OSDRenderer::Present(const std::string& text) const
    {
#if defined(_WIN32)
        const HWND hwnd = static_cast<HWND>(m_nativeWindow);
        if (hwnd != nullptr)
        {
            SetWindowTextA(hwnd, text.c_str());
            HDC dc = GetDC(hwnd);
            if (dc != nullptr)
            {
                RECT client{};
                GetClientRect(hwnd, &client);
                RECT r{8, 8, client.right - 8, 40};
                SetBkMode(dc, OPAQUE);
                SetBkColor(dc, RGB(0, 0, 0));
                SetTextColor(dc, RGB(0, 255, 0));
                DrawTextA(dc, text.c_str(), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                ReleaseDC(hwnd, dc);
            }
        }
#endif
        std::cout << "\r" << text << "        " << std::flush;
    }
}
