#pragma once

#include "Geometry.h"
#include "../../Engine/Graphics/Renderer/Renderer.h"

#include <string>

namespace Nebula::App
{
    struct TransformComponent
    {
        Vec3 position{};
        Vec3 rotationEuler{};
        Vec3 scale{1.0f,1.0f,1.0f};
        Mat4 WorldMatrix() const;
    };

    struct MaterialSystem { std::shared_ptr<Nebula::Material> wireframeMaterial; };

    enum class MeshType { Icosphere, UVSphere, Cube };

    class WireframePipeline
    {
    public:
        explicit WireframePipeline(Nebula::Renderer& renderer) : m_renderer(renderer) {}
        std::shared_ptr<Nebula::Mesh> BuildRenderMesh(const IMesh& mesh, const TransformComponent& transform, float lineThickness = 1.0f, bool depthTest = true) const;
    private:
        Nebula::Renderer& m_renderer;
    };

    struct InputSystem
    {
        bool aaTogglePressed = false;
        bool meshSwitchPressed = false;
        float moveX = 0.0f;
        float moveY = 0.0f;
        float moveZ = 0.0f;
        float yawDelta = 0.0f;
        float scaleDelta = 0.0f;
        void Poll();
    };

    struct DebugOverlay
    {
        std::string Compose(float fps, bool aa, MeshType meshType, const TransformComponent& tr) const;
    };
}
