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
        Color0,
        Tangent,
        TexCoord1,  // ikinci doku koordinatı (HLSL TEXCOORD1)
        TexCoord2   // üçüncü (HLSL TEXCOORD2), ör. geomorph farkı
    };

    enum class TextureFormat
    {
        RGBA8,
        R8,         // tek kanal (bulut örtüsü gibi haritalar): RGBA'nın dörtte biri bellek
        RGBA16F,    // HDR render hedefleri için (doğrusal renk, 1.0 üstü değerler)
        RGBA32F,    // tam duyarlık ara değerler (ör. pozlama ölçümü, histogram sayımları); küçük hedefler için
        RGBA8_SRGB, // renk dokuları (taban renk, yayılım): örneklenirken donanım sRGB → doğrusal çevirir (IEC 61966-2-1)
        BC7_SRGB,   // blok sıkıştırmalı renk (BlockCompression.h): pixels hazır mip zincirini taşır (generateMips: zincir var). SupportsCompute gerekir
        Depth32F    // yalnız derinlik, shader'da okunabilir (gölge haritası)
    };

    inline bool IsDepthFormat(TextureFormat format) { return format == TextureFormat::Depth32F; }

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
        // Tam mip zinciri (kutu süzgeçli 2×2 indirgeme, donanımda üretilir). Uzaktan bakılan dokularda örtüşmeyi
        // (aliasing) önler; üç doğrusal + yönsüz (anisotropic) süzgeçle örneklenir (Real-Time Rendering 4. bs., §6.2.2).
        bool generateMips = true;
        // Doku koordinatı [0, 1] dışında: tekrar (varsayılan) ya da kenara sıkıştırma. OpenGL'de dokunun kendi ayarıdır;
        // D3D11'de örnekleyici gölgelendiricide seçilir (s1 tekrar, s3 sıkıştırma), bu alan orada yalnız bilgi amaçlıdır.
        bool clampToEdge = false;
        std::string debugName;
    };

    struct ShaderDescription
    {
        ShaderLanguage language{};
        std::string vertexSource;
        std::string fragmentOrPixelSource;
        std::string debugName;
        // false: vertex shader köşe verisi okumaz (ör. SV_VertexID / gl_VertexID ile tam ekran üçgen).
        bool usesVertexInput = true;
        // Vertex shader'ın okuduğu öznitelikler (D3D11 giriş düzeni; OpenGL mesh'in VAO'sunu kullanır).
        // Boşsa yalnız konum (float3, ofset 0). Mesh'in köşe adımı (stride) daha geniş olabilir: fazla öznitelikler yok sayılır.
        std::vector<VertexAttribute> inputLayout;
    };

    // Ekran dışı çizim hedefi: renk dokusu + isteğe bağlı derinlik.
    // sampleCount > 1 ise MSAA'dır; shader'da okunmadan önce tek örnekli bir hedefe resolve edilmelidir.
    // format == Depth32F: renksiz, yalnız derinlik hedefi (gölge haritası); derinlik shader'da okunabilir.
    struct RenderTargetDescription
    {
        uint32_t width = 1;
        uint32_t height = 1;
        TextureFormat format = TextureFormat::RGBA16F;
        uint32_t sampleCount = 1;
        bool withDepth = false;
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

    // GPU üzerinde yaşayan yapılandırılmış veri buffer'ı (HLSL StructuredBuffer / GLSL std430 SSBO).
    // Compute shader'lar okur/yazar; vertex shader'lar SV_VertexID / gl_VertexID ile okuyabilir (vertex pulling).
    struct GpuBufferDescription
    {
        uint32_t elementSize = 16;   // bayt; std430 uyumu için 16'nın katı önerilir (float4)
        uint32_t elementCount = 0;
        bool unorderedAccess = true; // compute shader yazabilsin (UAV / yazılabilir SSBO)
        const void* initialData = nullptr;
        std::string debugName;
    };

    class GpuBuffer
    {
    public:
        GpuBuffer(GpuBufferDescription description, std::shared_ptr<BackendResource> nativeResource);

        const GpuBufferDescription& GetDescription() const;
        const std::shared_ptr<BackendResource>& GetNativeResource() const;

    private:
        GpuBufferDescription m_description;
        std::shared_ptr<BackendResource> m_nativeResource;
    };

    struct ComputeShaderDescription
    {
        ShaderLanguage language{};
        std::string source;          // HLSL giriş noktası: CSMain (cs_5_0). GLSL: #version 430 + main()
        std::string debugName;
    };

    class ComputeShader
    {
    public:
        ComputeShader(ComputeShaderDescription description, std::shared_ptr<BackendResource> nativeResource);

        const ComputeShaderDescription& GetDescription() const;
        const std::shared_ptr<BackendResource>& GetNativeResource() const;

    private:
        ComputeShaderDescription m_description;
        std::shared_ptr<BackendResource> m_nativeResource;
    };

    class RenderTarget
    {
    public:
        RenderTarget(RenderTargetDescription description, std::shared_ptr<BackendResource> nativeResource);

        const RenderTargetDescription& GetDescription() const;
        const std::shared_ptr<BackendResource>& GetNativeResource() const;

    private:
        RenderTargetDescription m_description;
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
