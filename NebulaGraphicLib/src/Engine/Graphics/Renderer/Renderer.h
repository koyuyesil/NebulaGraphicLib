#pragma once

#include "../Backends/IRenderBackend.h"
#include "../RenderCore/CommandBuffer.h"
#include "Resources.h"

#include <memory>

namespace Nebula
{
    class Renderer
    {
    public:
        explicit Renderer(std::unique_ptr<IRenderBackend> backend);
        ~Renderer();

        Renderer(const Renderer&) = delete;
        Renderer& operator=(const Renderer&) = delete;

        void Initialize(const BackendInitInfo& initInfo);
        void BeginFrame(float clearR, float clearG, float clearB, float clearA);
        void Submit(std::shared_ptr<Mesh> mesh, std::shared_ptr<Material> material);
        void Flush();
        void EndFrame();
        void Shutdown();
        void SetAntiAliasingEnabled(bool enabled);

        std::shared_ptr<Mesh> CreateMesh(const MeshDescription& description);
        std::shared_ptr<Texture> CreateTexture(const TextureDescription& description);
        std::shared_ptr<Shader> CreateShader(const ShaderDescription& description);
        std::shared_ptr<Material> CreateMaterial(std::shared_ptr<Shader> shader);

    private:
        std::unique_ptr<IRenderBackend> m_backend;
        CommandBuffer m_commandBuffer;
        bool m_initialized = false;
    };
}
