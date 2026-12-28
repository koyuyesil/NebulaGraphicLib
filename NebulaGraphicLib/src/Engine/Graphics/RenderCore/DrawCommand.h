#pragma once

#include "Resources.h"

#include <array>
#include <memory>

namespace Nebula
{
    enum class DepthMode
    {
        TestWrite,  // Derinlik testi + yazma (opak geometri)
        TestOnly,   // Sadece test (saydam katmanlar)
        Disabled,   // Derinlik yok (X-Ray, overlay)
        Occluded    // Yalnız örtülü parçalar: test "daha uzak" (GREATER), yazma yok. Gizli çizgi gösterimi: bir yüzeyin
                    // arkasında kalan çizgi kısmı ayrı (soluk) çizilir (Real-Time Rendering 4. bs. §15.4, hidden line)
    };

    enum class BlendMode
    {
        Opaque,
        Alpha,
        Additive,
        Multiply,   // hedef × kaynak rengi (geçirgenlik: arkadaki ışığı süzer); hedef alfası korunur
        Premultiplied,  // önçarpımlı "over" (Porter & Duff 1984): kaynak + hedef × (1 − α_kaynak). Işıyan ve soğuran ortam:
                        // renk = yayılan ışık, α = 1 − geçirgenlik
        DualSource      // çift kaynaklı: kaynak0 + hedef × kaynak1 (D3D11 SRC1_COLOR, OpenGL 3.3 GL_SRC1_COLOR). Renk kanalı başına
                        // ayrı geçirgenliği olan ortam tek geçişte: SV_Target0 = yayılan ışık, SV_Target1 = geçirgenlik
    };

    // Arka yüz ayıklama. Ön yüz: ekranda saat yönünün tersine (CCW) dizilen üçgen (her iki API'de aynı kural).
    enum class CullMode
    {
        None,
        Back,
        Front
    };

    struct RenderState
    {
        DepthMode depth = DepthMode::TestWrite;
        BlendMode blend = BlendMode::Opaque;
        // Dolgu yüzeylerini biraz geriye iter; üstüne çizilen çizgiler z-fighting yapmaz.
        bool depthBias = false;
        CullMode cull = CullMode::None;
        // Çizilen parçalar şablon tamponunda (stencil) "örtülü" işaretlenir. ClearDepth işareti korur; yalnız BeginRenderPass siler.
        bool markCovered = false;
    };

    // Shader'a giden ham sabit bloğu: 16 adet vec4/float4 (256 bayt).
    // GLSL'de "uniform vec4 u_Data[16]", HLSL'de "cbuffer { float4 d[16]; }" olarak okunur.
    // Matrisler sütun-öncelikli (column-major) saklanır.
    struct DrawConstants
    {
        static constexpr size_t VectorCount = 16;
        std::array<float, VectorCount * 4> data{};
    };

    // Malzeme dokuları için yuva sayısı. HLSL: Texture2D t0..t5 + örnekleyici s1 (sarmalı, üç doğrusal + yönsüz);
    // GLSL: sampler2D u_Tex0..u_Tex5 (birim 0..5). Boş yuva bağlanmaz; shader bayrakla kullanılıp kullanılmadığını bilir.
    constexpr size_t MaxMaterialTextures = 8;

    struct DrawCommand
    {
        std::shared_ptr<Mesh> mesh;
        std::shared_ptr<Material> material;
        DrawConstants constants{};
        RenderState state{};
        std::array<std::shared_ptr<Texture>, MaxMaterialTextures> textures{};
        std::shared_ptr<Texture> detail;   // yüzey ayrıntısı: HLSL t14 (s1), GLSL u_Detail (birim 14)
        // Dizin aralığı (alt mesh). indexCount == 0: mesh'in tamamı.
        uint32_t firstIndex = 0;
        uint32_t indexCount = 0;
        // Örnekleme (instancing): instanceCount > 0 ise mesh bu kadar kez çizilir; köşe gölgelendiricisi örnek verisini tampondan
        // SV_InstanceID / gl_InstanceID ile okur (HLSL: VS StructuredBuffer t0, GLSL: SSBO binding 0). SupportsCompute gerekir.
        std::shared_ptr<GpuBuffer> instances;
        uint32_t instanceCount = 0;
        const char* profileLabel = nullptr;   // GpuProfiler etiketi ("tür/ad"; çizim bitene dek yaşamalı); yoksa shader adı
    };

    // Kare (geçiş) sabitleri: kamera, ışıklar, gölge matrisi — çizim başına değil geçiş başına bir kez gönderilir.
    // HLSL: cbuffer FrameData : register(b1) { float4 f[64]; }   GLSL: uniform vec4 u_Frame[64];
    // Gölge haritası: HLSL Texture2D t8 + karşılaştırmalı örnekleyici s2 (SampleCmp);
    //                 GLSL sampler2DShadow u_ShadowMap (birim 8). Düzen, onu kullanan shader'da belgelenir.
    struct FrameConstants
    {
        static constexpr size_t VectorCount = 64;
        std::array<float, VectorCount * 4> data{};
        std::shared_ptr<RenderTarget> shadowMap; // Depth32F hedef; yoksa bağlanmaz
        // Atmosfer geçirgenlik tablosu: HLSL Texture2D t9 (örnekleyici s0, doğrusal + kenara sıkıştırma);
        // GLSL sampler2D u_AtmoLut (birim 9). Yoksa bağlanmaz.
        std::shared_ptr<Texture> atmosphere;
        // Ön pozlama değeri (PostProcessChain::Exposure, 1×1, r = log2 E): HLSL Texture2D t10, GLSL u_Exposure (birim 10).
        // Yoksa bağlanmaz; okuyan shader'a ayrıca bir bayrakla bildirilir.
        std::shared_ptr<RenderTarget> exposure;
        // Bulut örtüsü (eşdikdörtgen, gövde çerçevesi): HLSL Texture2D t11 (malzeme örnekleyicisi s1, sarmalı);
        // GLSL sampler2D u_Clouds (birim 11). Yoksa bağlanmaz.
        std::shared_ptr<Texture> clouds;
        // Ortam ışığı SH9 katsayıları (EnvironmentProbe, 9×1 RGBA32F): HLSL Texture2D t12, GLSL u_EnvSH (birim 12).
        std::shared_ptr<RenderTarget> environment;
        // Önceden süzülmüş aynasal ortam atlası (EnvironmentProbe): HLSL Texture2D t13, GLSL u_EnvSpecular (birim 13).
        std::shared_ptr<RenderTarget> environmentSpecular;
        // Kalınlığı olan bulutlar (Pbr/CloudShaders.h; görüntü + gölge haritası): HLSL Texture2D t15, GLSL u_CloudLayer (birim 15).
        std::shared_ptr<RenderTarget> cloudLayer;
        // Havadan perspektif tablosu (Pbr/AerialShaders.h): HLSL Texture2D t16 (s0), GLSL u_Aerial (birim 16).
        std::shared_ptr<RenderTarget> aerial;
    };
    constexpr uint32_t ShadowMapSlot = 8;
    constexpr uint32_t AtmosphereSlot = 9;
    constexpr uint32_t ExposureSlot = 10;
    constexpr uint32_t CloudSlot = 11;
    constexpr uint32_t EnvironmentSlot = 12;
    constexpr uint32_t EnvironmentSpecularSlot = 13;
    constexpr uint32_t DetailSlot = 14;
    constexpr uint32_t CloudLayerSlot = 15;
    constexpr uint32_t AerialSlot = 16;

    // Buffer bağlama düzeni (her iki API'de aynı):
    //   HLSL: okunan buffer'lar StructuredBuffer t0..t3, yazılanlar RWStructuredBuffer u0..u3, sabitler cbuffer b0.
    //   GLSL: okunanlar SSBO binding 0..3, yazılanlar SSBO binding 4..7, sabitler uniform vec4 u_Data[16].
    constexpr size_t MaxBufferBindings = 4;

    struct ComputeDispatch
    {
        std::shared_ptr<ComputeShader> shader;
        std::array<std::shared_ptr<GpuBuffer>, MaxBufferBindings> readBuffers{};
        std::array<std::shared_ptr<GpuBuffer>, MaxBufferBindings> writeBuffers{};
        DrawConstants constants{};
        uint32_t groupsX = 1;
        uint32_t groupsY = 1;
        uint32_t groupsZ = 1;
    };

    // Köşe buffer'ı olmadan çizim: vertex shader verisini GPU buffer'larından SV_VertexID / gl_VertexID ile okur
    // (vertex pulling). Parçacıklar gibi compute ile üretilen veriyi CPU'ya hiç dokunmadan çizmek için.
    struct ProceduralDraw
    {
        std::shared_ptr<Shader> shader;      // usesVertexInput = false olmalı
        std::array<std::shared_ptr<GpuBuffer>, MaxBufferBindings> buffers{}; // VS'de t0..t3 / binding 0..3
        DrawConstants constants{};
        RenderState state{};
        PrimitiveTopology topology = PrimitiveTopology::Triangles;
        uint32_t vertexCount = 0;
    };

    // Tam ekran geçişi (post-process): tek bir üçgen ekranı kaplar, köşeleri vertex shader
    // SV_VertexID / gl_VertexID'den üretir (köşe buffer'ı yok). Girdi dokuları t0/t1 (HLSL)
    // ve u_Tex0/u_Tex1 (GLSL) olarak, doğrusal filtreli + kenara kenetli örnekleyiciyle okunur.
    struct FullscreenPass
    {
        static constexpr size_t MaxInputs = 3;
        std::shared_ptr<Shader> shader;
        std::array<std::shared_ptr<RenderTarget>, MaxInputs> inputs{};
        std::shared_ptr<Texture> texture;   // isteğe bağlı doku (ör. arama tablosu): HLSL t3, GLSL u_Tex3
        std::array<std::shared_ptr<Texture>, 2> extraTextures{};   // HLSL t4, t5; GLSL u_Tex4, u_Tex5
        DrawConstants constants{};
        BlendMode blend = BlendMode::Opaque;
        // Yalnız hiçbir RenderState::markCovered çiziminin örtmediği örneklere yazar (şablon testi, donanımda erken elenir).
        bool uncoveredOnly = false;
    };
}
