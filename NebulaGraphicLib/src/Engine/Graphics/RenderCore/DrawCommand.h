#pragma once

#include "../Renderer/Resources.h"

#include <array>
#include <memory>

namespace Nebula
{
    enum class DepthMode
    {
        TestWrite,  // Derinlik testi + yazma (opak geometri)
        TestOnly,   // Sadece test (saydam katmanlar)
        Disabled    // Derinlik yok (X-Ray, overlay)
    };

    enum class BlendMode
    {
        Opaque,
        Alpha,
        Additive
    };

    struct RenderState
    {
        DepthMode depth = DepthMode::TestWrite;
        BlendMode blend = BlendMode::Opaque;
        // Dolgu yüzeylerini biraz geriye iter; üstüne çizilen çizgiler z-fighting yapmaz.
        bool depthBias = false;
    };

    // Shader'a giden ham sabit bloğu: 16 adet vec4/float4 (256 bayt).
    // GLSL'de "uniform vec4 u_Data[16]", HLSL'de "cbuffer { float4 d[16]; }" olarak okunur.
    // Matrisler sütun-öncelikli (column-major) saklanır.
    struct DrawConstants
    {
        static constexpr size_t VectorCount = 16;
        std::array<float, VectorCount * 4> data{};
    };

    struct DrawCommand
    {
        std::shared_ptr<Mesh> mesh;
        std::shared_ptr<Material> material;
        DrawConstants constants{};
        RenderState state{};
    };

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
        static constexpr size_t MaxInputs = 2;
        std::shared_ptr<Shader> shader;
        std::array<std::shared_ptr<RenderTarget>, MaxInputs> inputs{};
        DrawConstants constants{};
        BlendMode blend = BlendMode::Opaque;
    };
}
