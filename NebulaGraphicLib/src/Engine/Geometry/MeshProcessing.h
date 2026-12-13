#pragma once

// Mesh işleme: kütle özellikleri ve yönelim. GPU köşe biçimi ve normaller: Graphics/Mesh/LitMesh.h.
//
//  - Köşe normalleri: her üçgen köşesinde, aynı köşeyi paylaşan ve yüz normali kırılma açısından (crease angle)
//    küçük açı yapan yüzlerin normalleri köşe açısıyla ağırlıklandırılarak toplanır (açı ağırlıklı ortalama:
//    Thürmer & Wüthrich 1998; Real-Time Rendering 4. bs. §16.3). Keskin kenarlarda köşe çoğaltılır, böylece
//    küp keskin, küre yumuşak görünür.
//  - Kütle özellikleri: kapalı, tutarlı yönlü üçgen ağından hacim, kütle merkezi ve eylemsizlik tensörü
//    diverjans teoremiyle kesin hesaplanır (Mirtich 1996; Eberly 2002, "Polyhedral Mass Properties (Revisited)").
//    Ağ kapalı değilse (her kenar tam iki üçgende değilse) hacim tanımsızdır: valid = false.

#include "PrimitiveFactory.h"

#include <array>

namespace Nebula::Geometry
{


    struct MassProperties
    {
        bool valid = false;         // ağ kapalı ve hacim sıfırdan büyük
        bool closed = false;        // her kenar tam iki üçgende
        int openEdges = 0;          // tek üçgende kalan (sınır) kenar sayısı
        int nonManifoldEdges = 0;   // ikiden çok üçgende geçen kenar sayısı
        // Tutarlı yönelim: her iç kenar komşu iki üçgende zıt yönde geçer (a→b ve b→a).
        bool consistentWinding = false;
        // İşaretli hacim pozitif: üçgenler dışarıdan bakınca saat yönünün tersine (normaller dışa dönük).
        bool outwardOriented = false;
        double volume = 0.0;        // yerel birim³ (ölçek 1)
        std::array<double, 3> centroid{ 0, 0, 0 };
        // Kütle merkezine göre eylemsizlik tensörü, birim yoğunluk için (ρ = 1): Ixx, Iyy, Izz, Ixy, Iyz, Ixz.
        // Gerçek tensör = ρ × bu değerler; çarpım terimleri işaretiyle (I = ∫ (r²δ − r rᵀ) dV).
        std::array<double, 6> inertia{ 0, 0, 0, 0, 0, 0 };
    };

    MassProperties ComputeMassProperties(const PrimitiveData& data);

    // Üçgen dizilişini ters çevirir (içe dönük kapalı ağı dışa döndürmek için; varsa dosya normalleri de çevrilir).
    void FlipWinding(PrimitiveData& data);

    // Çizimde arka yüz ayıklanabilir mi: kapalı, tutarlı yönelimli ağlar. Değilse iki yüzlü çizilmelidir.
    inline bool CanCullBackFaces(const MassProperties& m) { return m.closed && m.consistentWinding; }


    // Ölçeklenmiş kopya için hacim: V' = V × |sx · sy · sz| (doğrusal dönüşümün determinantı).
    inline double ScaledVolume(double volume, const Vec3& scale)
    {
        const double det = static_cast<double>(scale.x) * scale.y * scale.z;
        return volume * (det < 0.0 ? -det : det);
    }
}
