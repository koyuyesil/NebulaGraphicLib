#pragma once

#include "../RenderCore/CommandBuffer.h"
#include "../Renderer/Resources.h"

#include <memory>

namespace Nebula
{
    struct BackendInitInfo
    {
        void* nativeWindow = nullptr;
        uint32_t width = 1280;
        uint32_t height = 720;
        bool enableDebugLayer = false;
        bool antialiasingEnabled = true;
    };

    class IRenderBackend
    {
    public:
        virtual ~IRenderBackend() = default;

        virtual BackendType GetType() const = 0;
        virtual void Initialize(const BackendInitInfo& initInfo) = 0;
        virtual void BeginFrame(float clearR, float clearG, float clearB, float clearA) = 0;
        virtual void Execute(const CommandBuffer& commandBuffer) = 0;
        virtual void EndFrame() = 0;
        virtual void Shutdown() = 0;
        virtual void SetAntiAliasingEnabled(bool enabled) = 0;

        virtual std::shared_ptr<Mesh> CreateMesh(const MeshDescription& description) = 0;
        virtual std::shared_ptr<Texture> CreateTexture(const TextureDescription& description) = 0;
        virtual std::shared_ptr<Shader> CreateShader(const ShaderDescription& description) = 0;
        virtual std::shared_ptr<Material> CreateMaterial(std::shared_ptr<Shader> shader) = 0;
    };
}
