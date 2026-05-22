#pragma once

#include "Geometry.h"
#include "MathTypes.h"
#include "../../Engine/Graphics/Renderer/Renderer.h"

#include <string>

namespace Nebula::App
{
    struct Camera
    {
        Vec3 position{0.0f, 0.0f, -4.0f};
        float yaw = 0.0f;
        float pitch = 0.0f;
        float roll = 0.0f;

        Vec3 Forward() const;
        Vec3 Right() const;
        Vec3 Up() const;
    };

    struct TransformComponent
    {
        Vec3 position{};
        Vec3 scale{1.0f,1.0f,1.0f};
        Mat4 WorldMatrix() const;
    };

    struct MaterialSystem { std::shared_ptr<Nebula::Material> wireframeMaterial; };

    enum class MeshType { IcosphereL1, UVSphere, Cube };

    class WireframePipeline
    {
    public:
        explicit WireframePipeline(Nebula::Renderer& renderer) : m_renderer(renderer) {}
        std::shared_ptr<Nebula::Mesh> BuildRenderMesh(const IShape& shape, const TransformComponent& transform, const Camera& camera) const;
    private:
        Nebula::Renderer& m_renderer;
    };

    struct InputSystem
    {
        bool aaTogglePressed = false;
        bool meshSwitchPressed = false;
        float moveForward = 0.0f;
        float moveRight = 0.0f;
        float moveUp = 0.0f;
        float yawDelta = 0.0f;
        float pitchDelta = 0.0f;
        void Poll();
    };

    struct OSDRenderer
    {
        void Initialize(void* nativeWindow);
        std::string Compose(float fps, bool aa, MeshType meshType, const Camera& camera, const TransformComponent& objectTransform) const;
        void Present(const std::string& text) const;
    private:
        void* m_nativeWindow = nullptr;
    };
}
