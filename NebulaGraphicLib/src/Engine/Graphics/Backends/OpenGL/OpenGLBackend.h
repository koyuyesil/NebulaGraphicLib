#pragma once

#include "../IRenderBackend.h"

#if defined(NEBULA_ENABLE_OPENGL)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif



namespace Nebula
{
    class OpenGLBackend final : public IRenderBackend
    {
    public:
        BackendType GetType() const override;
        void Initialize(const BackendInitInfo& initInfo) override;
        void BeginFrame(float clearR, float clearG, float clearB, float clearA) override;
        void Execute(const CommandBuffer& commandBuffer) override;
        void EndFrame() override;
        void Shutdown() override;
        void SetAntiAliasingEnabled(bool enabled) override;

        std::shared_ptr<Mesh> CreateMesh(const MeshDescription& description) override;
        std::shared_ptr<Texture> CreateTexture(const TextureDescription& description) override;
        std::shared_ptr<Shader> CreateShader(const ShaderDescription& description) override;
        std::shared_ptr<Material> CreateMaterial(std::shared_ptr<Shader> shader) override;

    private:
#if defined(NEBULA_ENABLE_OPENGL)
        HWND m_hwnd = nullptr;
        HDC m_hdc = nullptr;
        HGLRC m_glrc = nullptr;
#endif
        bool m_initialized = false;
        bool m_antialiasingEnabled = true;
    };
}
