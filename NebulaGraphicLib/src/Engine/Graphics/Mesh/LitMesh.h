#pragma once

// Aydınlatılmış çizim için GPU mesh kurulumu (köşe normalleri + konum/normal/UV köşe biçimi).
//  - Köşe normalleri: aynı köşeyi paylaşan ve yüz normali kırılma açısından küçük açı yapan yüzlerin normalleri
//    köşe açısıyla ağırlıklandırılarak toplanır (Thürmer & Wüthrich 1998; Real-Time Rendering 4. bs. §16.3).
//    Keskin kenarlarda köşe çoğaltılır; küp keskin, küre yumuşak görünür.
// Yön: Graphics -> Geometry (kütle özellikleri MeshProcessing.h'de).

#include "../../Geometry/MeshProcessing.h"
#include "../RenderCore/Resources.h"

namespace Nebula::Geometry
{
    // Aydınlatılan mesh köşe biçimi: konum (3) + normal (3) + doku koordinatı (2) = 8 float, 32 bayt.
    // Konumlar 0, 1, 2 (GLSL location; HLSL POSITION, NORMAL, TEXCOORD0).
    constexpr uint32_t LitVertexFloats = 8;
    std::vector<VertexAttribute> LitVertexLayout();
    // Aynı düzen + ikinci doku koordinatı (konum 3; HLSL TEXCOORD1) = 10 float, 40 bayt. Nesne uzayı normal haritası
    // kendi koordinatıyla örneklenen mesh'ler için (ör. gezegen öbekleri: renk eşdikdörtgen UV, normal öbek UV'si).
    constexpr uint32_t LitVertexUV1Floats = 10;
    std::vector<VertexAttribute> LitVertexUV1Layout();

    struct LitMeshInfo
    {
        bool hasUVs = false;        // false: malzeme dokuları üç düzlemli izdüşümle örneklenir
        size_t vertexCount = 0;     // keskin kenarlarda çoğaltılmış köşelerle
        size_t triangleCount = 0;
    };

    // Dolu üçgen mesh (konum + normal + UV). Nokta bulutunda boş döner.
    MeshDescription BuildLitMeshDescription(const PrimitiveData& data, float creaseAngleDegrees, LitMeshInfo* info = nullptr);

    // Aydınlatılmış çizim için hazırlık: kütle özellikleri, içe dönük kapalı ağın dışa çevrilmesi, köşe normalleri.
    struct PreparedLitMesh
    {
        MeshDescription mesh;
        LitMeshInfo info;
        MassProperties mass;
        bool cullBackFaces = false;
    };
    PreparedLitMesh PrepareLitMesh(const PrimitiveData& data, float creaseAngleDegrees);
}
