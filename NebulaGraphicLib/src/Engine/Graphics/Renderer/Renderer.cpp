#include "Renderer.h"

#include <stdexcept>
#include <utility>

namespace Nebula
{
    Renderer::Renderer(std::unique_ptr<IRenderBackend> backend)
        : m_backend(std::move(backend))
    {
        if (!m_backend)
        {
            throw std::invalid_argument("Renderer requires a concrete backend.");
        }
    }

    Renderer::~Renderer()
    {
        if (m_initialized)
        {
            Shutdown();
        }
    }

    void Renderer::Initialize(const BackendInitInfo& initInfo)
    {
        m_backend->Initialize(initInfo);
        m_initialized = true;
    }

    void Renderer::BeginFrame(float clearR, float clearG, float clearB, float clearA)
    {
        m_backend->BeginFrame(clearR, clearG, clearB, clearA);
    }

    void Renderer::Submit(std::shared_ptr<Mesh> mesh, std::shared_ptr<Material> material,
        const DrawConstants& constants, const RenderState& state)
    {
        if (!mesh || !material)
        {
            throw std::invalid_argument("Renderer::Submit requires a mesh and material.");
        }

        ++m_frameStats.meshDraws;
        m_commandBuffer.Add(DrawCommand{ std::move(mesh), std::move(material), constants, state });
    }

    void Renderer::Submit(DrawCommand command)
    {
        if (!command.mesh || !command.material)
        {
            throw std::invalid_argument("Renderer::Submit requires a mesh and material.");
        }
        ++m_frameStats.meshDraws;
        m_commandBuffer.Add(std::move(command));
    }

    void Renderer::Flush()
    {
        m_backend->Execute(m_commandBuffer);
        m_commandBuffer.Clear();
    }

    void Renderer::SetFrameConstants(const FrameConstants& frame)
    {
        if (!m_commandBuffer.GetCommands().empty()) Flush(); // önceki çizimler eski sabitlerle gitsin
        m_backend->SetFrameConstants(frame);
    }

    void Renderer::EndFrame()
    {
        m_lastFrameStats = m_frameStats;
        m_frameStats = RenderFrameStats{};
        m_backend->EndFrame();
    }

    void Renderer::Shutdown()
    {
        m_commandBuffer.Clear();
        m_backend->Shutdown();
        m_initialized = false;
    }

    void Renderer::Resize(uint32_t width, uint32_t height)
    {
        if (width == 0 || height == 0)
        {
            return;
        }
        m_backend->Resize(width, height);
    }

    void Renderer::SetAntiAliasingEnabled(bool enabled)
    {
        m_backend->SetAntiAliasingEnabled(enabled);
    }

    void Renderer::SetVSyncEnabled(bool enabled)
    {
        m_backend->SetVSyncEnabled(enabled);
    }

    void Renderer::SetGpuProfiling(bool enabled) { m_backend->SetGpuProfiling(enabled); }
    bool Renderer::IsGpuProfiling() const { return m_backend->Profiler().Active(); }
    void Renderer::ResetGpuProfile() { m_backend->Profiler().Reset(); }
    const GpuProfile& Renderer::GetGpuProfile() const { return m_backend->Profiler().Result(); }

    void Renderer::MarkGpu(const char* group, const std::string& name)
    {
        if (!m_backend->Profiler().Active()) return;
        if (!m_commandBuffer.IsEmpty()) Flush();
        m_backend->Profiler().Mark(group, name);
    }

    uint32_t Renderer::GetMaxSampleCount() const
    {
        return m_backend->GetMaxSampleCount();
    }

    std::shared_ptr<RenderTarget> Renderer::CreateRenderTarget(const RenderTargetDescription& description)
    {
        return m_backend->CreateRenderTarget(description);
    }

    void Renderer::ClearDepth()
    {
        if (!m_commandBuffer.IsEmpty()) Flush();
        m_backend->ClearDepth();
    }

    void Renderer::BeginRenderPass(const std::shared_ptr<RenderTarget>& target, const float* clearColor, bool clearDepth)
    {
        // Bekleyen çizimler önceki hedefe aittir; hedef değişmeden önce gönder.
        if (!m_commandBuffer.IsEmpty())
        {
            Flush();
        }
        m_backend->BeginRenderPass(target, clearColor, clearDepth);
    }

    void Renderer::ResolveRenderTarget(const std::shared_ptr<RenderTarget>& source, const std::shared_ptr<RenderTarget>& destination)
    {
        if (!source || !destination)
        {
            throw std::invalid_argument("Renderer::ResolveRenderTarget requires source and destination.");
        }
        m_backend->ResolveRenderTarget(source, destination);
    }

    void Renderer::DrawFullscreen(const FullscreenPass& pass)
    {
        if (!pass.shader)
        {
            throw std::invalid_argument("Renderer::DrawFullscreen requires a shader.");
        }
        if (!m_commandBuffer.IsEmpty())
        {
            Flush();
        }
        ++m_frameStats.fullscreenPasses;
        m_backend->DrawFullscreen(pass);
    }

    bool Renderer::SupportsCompute() const
    {
        return m_backend->SupportsCompute();
    }

    bool Renderer::SupportsDoublePrecisionCompute() const
    {
        return m_backend->SupportsCompute() && m_backend->SupportsDoublePrecisionCompute();
    }

    std::shared_ptr<GpuBuffer> Renderer::CreateGpuBuffer(const GpuBufferDescription& description)
    {
        if (description.elementCount == 0 || description.elementSize == 0)
        {
            throw std::invalid_argument("Renderer::CreateGpuBuffer: bos buffer olusturulamaz.");
        }
        return m_backend->CreateGpuBuffer(description);
    }

    std::shared_ptr<ComputeShader> Renderer::CreateComputeShader(const ComputeShaderDescription& description)
    {
        if (!m_backend->SupportsCompute())
        {
            throw std::runtime_error("Bu backend/cihaz compute shader desteklemiyor.");
        }
        return m_backend->CreateComputeShader(description);
    }

    void Renderer::Dispatch(const ComputeDispatch& dispatch)
    {
        if (!dispatch.shader)
        {
            throw std::invalid_argument("Renderer::Dispatch requires a compute shader.");
        }
        if (!m_commandBuffer.IsEmpty())
        {
            Flush();
        }
        ++m_frameStats.computeDispatches;
        m_backend->Dispatch(dispatch);
    }

    void Renderer::DrawProcedural(const ProceduralDraw& draw)
    {
        if (!draw.shader || draw.vertexCount == 0)
        {
            return;
        }
        if (!m_commandBuffer.IsEmpty())
        {
            Flush();
        }
        ++m_frameStats.proceduralDraws;
        m_frameStats.proceduralVertices += draw.vertexCount;
        m_backend->DrawProcedural(draw);
    }

    void Renderer::ReadGpuBuffer(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount, void* destination)
    {
        if (!buffer || !destination || elementCount == 0) return;
        const auto& d = buffer->GetDescription();
        if (static_cast<uint64_t>(firstElement) + elementCount > d.elementCount)
        {
            throw std::out_of_range("Renderer::ReadGpuBuffer: aralik buffer disinda.");
        }
        if (!m_commandBuffer.IsEmpty())
        {
            Flush();
        }
        m_backend->ReadGpuBuffer(buffer, firstElement, elementCount, destination);
    }

    void Renderer::WriteGpuBuffer(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount, const void* source)
    {
        if (!buffer || !source || elementCount == 0) return;
        const auto& d = buffer->GetDescription();
        if (static_cast<uint64_t>(firstElement) + elementCount > d.elementCount)
        {
            throw std::out_of_range("Renderer::WriteGpuBuffer: aralik buffer disinda.");
        }
        m_backend->WriteGpuBuffer(buffer, firstElement, elementCount, source);
    }

    uint32_t Renderer::BeginReadback(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount)
    {
        if (!buffer || elementCount == 0) return 0;
        const auto& d = buffer->GetDescription();
        if (static_cast<uint64_t>(firstElement) + elementCount > d.elementCount)
        {
            throw std::out_of_range("Renderer::BeginReadback: aralik buffer disinda.");
        }
        if (!m_commandBuffer.IsEmpty())
        {
            Flush();
        }
        return m_backend->BeginReadback(buffer, firstElement, elementCount);
    }

    bool Renderer::TryCompleteReadback(uint32_t ticket, void* destination)
    {
        if (ticket == 0 || !destination) return false;
        return m_backend->TryCompleteReadback(ticket, destination);
    }

    std::string Renderer::GetDeviceDescription() const
    {
        return m_backend->GetDeviceDescription();
    }

    uint64_t Renderer::GetRenderTargetUITexture(const std::shared_ptr<RenderTarget>& target) const
    {
        return m_backend->GetRenderTargetUITexture(target);
    }

    bool Renderer::ReadRenderTarget(const std::shared_ptr<RenderTarget>& target, std::vector<float>& rgba, uint32_t& width, uint32_t& height)
    {
        return m_backend->ReadRenderTarget(target, rgba, width, height);
    }

    bool Renderer::IsRenderTargetBottomUp() const
    {
        return m_backend->IsRenderTargetBottomUp();
    }

    BackendType Renderer::GetBackendType() const
    {
        return m_backend->GetType();
    }

    BackendNativeHandles Renderer::GetNativeHandles() const
    {
        return m_backend->GetNativeHandles();
    }

    std::shared_ptr<Mesh> Renderer::CreateMesh(const MeshDescription& description)
    {
        return m_backend->CreateMesh(description);
    }

    std::shared_ptr<Texture> Renderer::CreateTexture(const TextureDescription& description)
    {
        return m_backend->CreateTexture(description);
    }

    std::shared_ptr<Shader> Renderer::CreateShader(const ShaderDescription& description)
    {
        return m_backend->CreateShader(description);
    }

    std::shared_ptr<Material> Renderer::CreateMaterial(std::shared_ptr<Shader> shader)
    {
        return m_backend->CreateMaterial(std::move(shader));
    }
}
