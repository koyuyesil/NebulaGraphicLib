#pragma once

#include "../IRenderBackend.h"

#if defined(NEBULA_ENABLE_OPENGL)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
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
        void SetFrameConstants(const FrameConstants& frame) override;
        void Execute(const CommandBuffer& commandBuffer) override;
        void EndFrame() override;
        void Shutdown() override;
        void Resize(uint32_t width, uint32_t height) override;
        void SetAntiAliasingEnabled(bool enabled) override;
        void SetVSyncEnabled(bool enabled) override;
        BackendNativeHandles GetNativeHandles() const override;

        uint32_t GetMaxSampleCount() const override;
        std::shared_ptr<RenderTarget> CreateRenderTarget(const RenderTargetDescription& description) override;
        void BeginRenderPass(const std::shared_ptr<RenderTarget>& target, const float* clearColor, bool clearDepth) override;
        void ClearDepth() override;
        void ResolveRenderTarget(const std::shared_ptr<RenderTarget>& source, const std::shared_ptr<RenderTarget>& destination) override;
        void DrawFullscreen(const FullscreenPass& pass) override;

        bool SupportsCompute() const override;
        bool SupportsDoublePrecisionCompute() const override;
        std::shared_ptr<GpuBuffer> CreateGpuBuffer(const GpuBufferDescription& description) override;
        std::shared_ptr<ComputeShader> CreateComputeShader(const ComputeShaderDescription& description) override;
        void Dispatch(const ComputeDispatch& dispatch) override;
        void DrawProcedural(const ProceduralDraw& draw) override;
        void ReadGpuBuffer(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount, void* destination) override;
        void WriteGpuBuffer(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount, const void* source) override;
        uint32_t BeginReadback(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount) override;
        bool TryCompleteReadback(uint32_t ticket, void* destination) override;
        std::string GetDeviceDescription() const override;
        void SetGpuProfiling(bool enabled) override;
        GpuProfiler& Profiler() override { return m_profiler; }
        uint64_t GetRenderTargetUITexture(const std::shared_ptr<RenderTarget>& target) const override;
        bool IsRenderTargetBottomUp() const override;
        bool ReadRenderTarget(const std::shared_ptr<RenderTarget>& target, std::vector<float>& rgba, uint32_t& width, uint32_t& height) override;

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
        uint32_t m_width = 0;          // back buffer boyutu
        uint32_t m_height = 0;
        uint32_t m_passWidth = 0;      // aktif render pass hedefinin boyutu
        uint32_t m_passHeight = 0;
        uint32_t m_currentFramebuffer = 0;
        uint32_t m_emptyVertexArray = 0; // tam ekran üçgen için (core profil bağlı bir VAO ister)
        uint32_t m_maxSampleCount = 1;
        bool m_initialized = false;
        bool m_antialiasingEnabled = true;
        bool m_supportsCompute = false;
        bool m_supportsDoubles = false;
        std::string m_deviceDescription;
        GpuProfiler m_profiler;
        float m_maxAnisotropy = 1.0f;          // 1: yönsüz süzgeç desteklenmiyor
        FrameConstants m_frame;                // u_Frame[64] + gölge haritası
        uint32_t m_frameVersion = 1;           // program başına "bu sürüm yüklendi mi" takibi
    };
}
