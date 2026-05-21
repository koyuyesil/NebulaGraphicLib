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
