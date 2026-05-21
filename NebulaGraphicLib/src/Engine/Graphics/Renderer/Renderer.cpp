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

    void Renderer::Submit(std::shared_ptr<Mesh> mesh, std::shared_ptr<Material> material)
    {
        if (!mesh || !material)
        {
            throw std::invalid_argument("Renderer::Submit requires a mesh and material.");
        }

        m_commandBuffer.Add(DrawCommand{ std::move(mesh), std::move(material) });
    }

    void Renderer::Flush()
    {
        m_backend->Execute(m_commandBuffer);
        m_commandBuffer.Clear();
    }

    void Renderer::EndFrame()
    {
        m_backend->EndFrame();
    }

    void Renderer::Shutdown()
    {
        m_commandBuffer.Clear();
        m_backend->Shutdown();
        m_initialized = false;
    }

    void Renderer::SetAntiAliasingEnabled(bool enabled)
    {
        m_backend->SetAntiAliasingEnabled(enabled);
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
