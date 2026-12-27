#pragma once

#include "../Backends/IRenderBackend.h"
#include "../RenderCore/CommandBuffer.h"
#include "../RenderCore/Resources.h"

#include <memory>

namespace Nebula
{
    // Kare başına GPU iş sayaçları (İstatistik penceresi).
    struct RenderFrameStats
    {
        uint32_t meshDraws = 0;         // Submit (mesh çizim çağrısı)
        uint32_t fullscreenPasses = 0;  // post-process / ışın izleme tam ekran geçişleri
        uint32_t proceduralDraws = 0;   // vertex pulling çizimleri (GPU simülasyonları)
        uint64_t proceduralVertices = 0;
        uint32_t computeDispatches = 0;
        uint32_t DrawCalls() const { return meshDraws + fullscreenPasses + proceduralDraws; }
    };

    class Renderer
    {
    public:
        // Son tamamlanan karenin sayaçları (EndFrame'de güncellenir).
        const RenderFrameStats& GetLastFrameStats() const { return m_lastFrameStats; }
        explicit Renderer(std::unique_ptr<IRenderBackend> backend);
        ~Renderer();

        Renderer(const Renderer&) = delete;
        Renderer& operator=(const Renderer&) = delete;

        void Initialize(const BackendInitInfo& initInfo);
        void BeginFrame(float clearR, float clearG, float clearB, float clearA);
        void Submit(std::shared_ptr<Mesh> mesh, std::shared_ptr<Material> material,
            const DrawConstants& constants = {}, const RenderState& state = {});
        // Dokulu çizim (malzeme dokuları DrawCommand::textures içinde).
        void Submit(DrawCommand command);
        void Flush();
        // Bekleyen çizimleri gönderir, ardından kare sabitlerini değiştirir (sonraki Submit'ler bunları görür).
        void SetFrameConstants(const FrameConstants& frame);
        void EndFrame();
        void Shutdown();
        void Resize(uint32_t width, uint32_t height);
        void SetAntiAliasingEnabled(bool enabled);
        void SetVSyncEnabled(bool enabled);

        uint32_t GetMaxSampleCount() const;
        std::shared_ptr<RenderTarget> CreateRenderTarget(const RenderTargetDescription& description);
        void BeginRenderPass(const std::shared_ptr<RenderTarget>& target, const float* clearColor, bool clearDepth);
        // Bekleyen çizimleri gönderir, sonra bağlı hedefin derinliğini temizler.
        void ClearDepth();
        void ResolveRenderTarget(const std::shared_ptr<RenderTarget>& source, const std::shared_ptr<RenderTarget>& destination);
        void DrawFullscreen(const FullscreenPass& pass);

        bool SupportsCompute() const;
        bool SupportsDoublePrecisionCompute() const;
        std::shared_ptr<GpuBuffer> CreateGpuBuffer(const GpuBufferDescription& description);
        std::shared_ptr<ComputeShader> CreateComputeShader(const ComputeShaderDescription& description);
        void Dispatch(const ComputeDispatch& dispatch);
        void DrawProcedural(const ProceduralDraw& draw);
        void ReadGpuBuffer(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount, void* destination);
        void WriteGpuBuffer(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount, const void* source);
        // Eşzamansız okuma (bkz. IRenderBackend): 0 = geçersiz bilet.
        uint32_t BeginReadback(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount);
        bool TryCompleteReadback(uint32_t ticket, void* destination);
        std::string GetDeviceDescription() const;
        // GPU süre ölçümü: etiket başına süre, çizim ve üçgen sayısı (RenderCore/GpuProfiler.h).
        void SetGpuProfiling(bool enabled);
        bool IsGpuProfiling() const;
        void ResetGpuProfile();
        const GpuProfile& GetGpuProfile() const;
        // Renderer dışından yapılan çizimler (ör. ImGui) için etiket.
        void MarkGpu(const char* group, const std::string& name);
        uint64_t GetRenderTargetUITexture(const std::shared_ptr<RenderTarget>& target) const;
        bool IsRenderTargetBottomUp() const;
        // Hedefin (nullptr: back buffer) rengi, ilk satır üstte (bkz. IRenderBackend::ReadRenderTarget).
        bool ReadRenderTarget(const std::shared_ptr<RenderTarget>& target, std::vector<float>& rgba, uint32_t& width, uint32_t& height);

        BackendType GetBackendType() const;
        BackendNativeHandles GetNativeHandles() const;

        std::shared_ptr<Mesh> CreateMesh(const MeshDescription& description);
        std::shared_ptr<Texture> CreateTexture(const TextureDescription& description);
        std::shared_ptr<Shader> CreateShader(const ShaderDescription& description);
        std::shared_ptr<Material> CreateMaterial(std::shared_ptr<Shader> shader);

    private:
        std::unique_ptr<IRenderBackend> m_backend;
        CommandBuffer m_commandBuffer;
        bool m_initialized = false;
        RenderFrameStats m_frameStats;
        RenderFrameStats m_lastFrameStats;
    };
}
