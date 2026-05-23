#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Nebula
{
    enum class BackendType
    {
        OpenGL,
        DirectX11
    };

    enum class ShaderLanguage
    {
        GLSL,
        HLSL
    };

    enum class PrimitiveTopology
    {
        Triangles,
        Lines,
        Points
    };

    enum class VertexAttributeSemantic
    {
        Position,
        Normal,
        TexCoord0,
        Color0
    };

    enum class TextureFormat
    {
        RGBA8
    };

    struct VertexAttribute
    {
        VertexAttributeSemantic semantic{};
        uint32_t location = 0;
        uint32_t offset = 0;
        uint32_t componentCount = 0;
    };

    struct MeshDescription
    {
        std::vector<float> vertices;
        std::vector<uint32_t> indices;
        std::vector<VertexAttribute> layout;
        uint32_t vertexStrideBytes = 0;
        PrimitiveTopology topology = PrimitiveTopology::Triangles;
    };

    struct TextureDescription
    {
        uint32_t width = 1;
        uint32_t height = 1;
        TextureFormat format = TextureFormat::RGBA8;
        std::vector<std::byte> pixels;
    };

    struct ShaderDescription
    {
        ShaderLanguage language{};
        std::string vertexSource;
        std::string fragmentOrPixelSource;
        std::string debugName;
    };

    class BackendResource
    {
    public:
        virtual ~BackendResource() = default;
    };

    class Mesh
    {
    public:
        Mesh(MeshDescription description, std::shared_ptr<BackendResource> nativeResource);

        const MeshDescription& GetDescription() const;
        const std::shared_ptr<BackendResource>& GetNativeResource() const;

    private:
        MeshDescription m_description;
        std::shared_ptr<BackendResource> m_nativeResource;
    };

    class Texture
    {
    public:
        Texture(TextureDescription description, std::shared_ptr<BackendResource> nativeResource);

        const TextureDescription& GetDescription() const;
        const std::shared_ptr<BackendResource>& GetNativeResource() const;

    private:
        TextureDescription m_description;
        std::shared_ptr<BackendResource> m_nativeResource;
    };

    class Shader
    {
    public:
        Shader(ShaderDescription description, std::shared_ptr<BackendResource> nativeResource);

        const ShaderDescription& GetDescription() const;
        const std::shared_ptr<BackendResource>& GetNativeResource() const;

    private:
        ShaderDescription m_description;
        std::shared_ptr<BackendResource> m_nativeResource;
    };

    class Material
    {
    public:
        explicit Material(std::shared_ptr<Shader> shader);

        const std::shared_ptr<Shader>& GetShader() const;
        void SetAlbedoTexture(std::shared_ptr<Texture> texture);
        const std::shared_ptr<Texture>& GetAlbedoTexture() const;

    private:
        std::shared_ptr<Shader> m_shader;
        std::shared_ptr<Texture> m_albedoTexture;
    };
}
