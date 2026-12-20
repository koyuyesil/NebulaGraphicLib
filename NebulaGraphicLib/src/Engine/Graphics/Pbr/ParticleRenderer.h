#pragma once

// Parçacık çizimi (Engine/Effects/ParticleSystem): kameraya dönük dörtgenler ("billboard"), konum ve boy köşe
// shader'ında kapalı biçimden (durumsuz parçacık, Latta 2004). İki geçiş:
//  - Duman: Gauss yoğunluklu bulut (σ = r/√12), pikselde sütun optik kalınlığı τ = min(τ_merkez, 8) e^{−6d²}, örtme
//    α = 1 − e^{−τ} (Beer–Lambert); gölgelemede küre normali (Umenhoffer, Szirmay-Kalos, Szijártó 2006, "Spherical
//    Billboards and their Application to Rendering Explosions"). Saçılan ışık: Lambert yansıtıcı küre yüzeyi (normal kiriş girişinden), Güneş
//    atmosferden süzülerek gelir (AtmoSunTransmittance), yarıküre ortam ışığı ve havadan perspektif (PBR yüzeyle aynı).
//    YAKLAŞIK YÖNTEM: çoklu saçılma ve parçacıklar arası gölge yoktur; gölgeli yüz için %45 sarma ışığı, gök ışığı
//    Güneş ışınımının %15'i.
//    Arkadan öne sıralanır, alfa karışımı ("over", Porter & Duff 1984); derinlik testi var, yazma yok.
//  - Parlama: yayılan ışık, toplamalı karışım (sıralama gerekmez).
// Her kesitte (çoklu izdüşüm hacmi) o kesitin izdüşümüyle çizilir; donanım kırpması parçacığı kesit sınırında böler.

#include "../Renderer/Renderer.h"
#include "../../Effects/ParticleSystem.h"

#include <memory>
#include <vector>

namespace Nebula::Pbr
{
    class ParticleRenderer
    {
    public:
        void Initialize(Renderer& renderer);
        void Shutdown();
        // Kare başında: parçacıkları kameraya göre sırala ve köşe tamponunu kur. origin: çizim uzayının dünya konumu,
        // camera: çizim uzayında kamera.
        void Prepare(Renderer& renderer, const ParticleSystem* particles, const double origin[3], const float camera[3]);
        // Etkin kare sabitleriyle çiz (PbrRenderer her kesitte çağırır).
        void Submit(Renderer& renderer);
        size_t Count() const { return m_smokeCount + m_glowCount; }

    private:
        std::shared_ptr<Material> m_smoke, m_glow;
        std::shared_ptr<Mesh> m_smokeMesh, m_glowMesh;
        size_t m_smokeCount = 0, m_glowCount = 0;
    };
}
