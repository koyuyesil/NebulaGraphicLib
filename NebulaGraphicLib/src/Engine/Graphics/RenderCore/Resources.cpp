#include "Resources.h"

#include <utility>

namespace Nebula
{
    Mesh::Mesh(MeshDescription description, std::shared_ptr<BackendResource> nativeResource)
        : m_description(std::move(description)), m_nativeResource(std::move(nativeResource))
    {
    }

    const MeshDescription& Mesh::GetDescription() const
    {
        return m_description;
    }

    const std::shared_ptr<BackendResource>& Mesh::GetNativeResource() const
    {
        return m_nativeResource;
    }

    Texture::Texture(TextureDescription description, std::shared_ptr<BackendResource> nativeResource)
        : m_description(std::move(description)), m_nativeResource(std::move(nativeResource))
    {
        // Pikseller GPU'ya yüklendi: CPU kopyası tutulmaz (büyük renk haritalarında yüzlerce MB).
        m_description.pixels.clear();
        m_description.pixels.shrink_to_fit();
    }

    const TextureDescription& Texture::GetDescription() const
    {
        return m_description;
    }

    const std::shared_ptr<BackendResource>& Texture::GetNativeResource() const
    {
        return m_nativeResource;
    }

    Shader::Shader(ShaderDescription description, std::shared_ptr<BackendResource> nativeResource)
        : m_description(std::move(description)), m_nativeResource(std::move(nativeResource))
    {
    }

    const ShaderDescription& Shader::GetDescription() const
    {
        return m_description;
    }

    const std::shared_ptr<BackendResource>& Shader::GetNativeResource() const
    {
        return m_nativeResource;
    }

    GpuBuffer::GpuBuffer(GpuBufferDescription description, std::shared_ptr<BackendResource> nativeResource)
        : m_description(std::move(description)), m_nativeResource(std::move(nativeResource))
    {
        m_description.initialData = nullptr; // yalnızca oluşturma anında geçerli; işaretçiyi saklama
    }

    const GpuBufferDescription& GpuBuffer::GetDescription() const
    {
        return m_description;
    }

    const std::shared_ptr<BackendResource>& GpuBuffer::GetNativeResource() const
    {
        return m_nativeResource;
    }

    ComputeShader::ComputeShader(ComputeShaderDescription description, std::shared_ptr<BackendResource> nativeResource)
        : m_description(std::move(description)), m_nativeResource(std::move(nativeResource))
    {
    }

    const ComputeShaderDescription& ComputeShader::GetDescription() const
    {
        return m_description;
    }

    const std::shared_ptr<BackendResource>& ComputeShader::GetNativeResource() const
    {
        return m_nativeResource;
    }

    RenderTarget::RenderTarget(RenderTargetDescription description, std::shared_ptr<BackendResource> nativeResource)
        : m_description(std::move(description)), m_nativeResource(std::move(nativeResource))
    {
    }

    const RenderTargetDescription& RenderTarget::GetDescription() const
    {
        return m_description;
    }

    const std::shared_ptr<BackendResource>& RenderTarget::GetNativeResource() const
    {
        return m_nativeResource;
    }

    Material::Material(std::shared_ptr<Shader> shader)
        : m_shader(std::move(shader))
    {
    }

    const std::shared_ptr<Shader>& Material::GetShader() const
    {
        return m_shader;
    }

    void Material::SetAlbedoTexture(std::shared_ptr<Texture> texture)
    {
        m_albedoTexture = std::move(texture);
    }

    const std::shared_ptr<Texture>& Material::GetAlbedoTexture() const
    {
        return m_albedoTexture;
    }
}
