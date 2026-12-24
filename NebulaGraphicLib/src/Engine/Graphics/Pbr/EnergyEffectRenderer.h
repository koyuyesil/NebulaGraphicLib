#pragma once

// Kurgu enerji efektlerinin çizimi (Engine/Effects/EnergyEffects): ışın şeridi, kalkan, enerji dalgası, patlama topu.
// Küresel efektler bakış derinliğine dik dilimlerle çizilir (view-aligned slicing; Ikits ve ark., GPU Gems böl. 39): her dilim
// kendi derinliğinde sınanır, önündeki araç bulutu örter, arkasındaki örtülür. Piksel gölgelendiricisi ışın–küre kesişimini
// analitik çözer (Real-Time Rendering 4. bs. §22.6). Yöntemler:
//  Kalkan   Fresnel kenarı: F = (1 − |n·v|)⁵ biçiminde Schlick yaklaşımı (Schlick 1994); yüzeyde altıgen döşeme ve vuruş
//           noktasından açısal uzaklıkla ilerleyen halka. Ön ve arka yüz ayrı toplanır, eklemeli karışır.
//  Dalga    aynı kesişim, genişleyen yarıçap; kenar parlaklığı ince kabuğun bakış yönündeki kalınlığından (1/|n·v|).
//  Patlama  küre içinde ışın yürütme: L += T S (1 − e^{−κΔs}), T ← T e^{−κΔs} (RTR §14.3); yoğunluk üç oktav değer
//           gürültüsüyle (fBm; Perlin 1985, Ebert ve ark. "Texturing & Modeling" böl. 2) oyulur, ısı yaşla azalır.
//           YAKLAŞIK YÖNTEM: ısı–renk eğrisi ve sönüm sabittir, akışkan benzetimi yoktur.
//  Işın     kameraya dönük şerit, Gauss kesit; ekranda en az ~1,5 piksel genişlik.

#include "../../Effects/EnergyEffects.h"
#include "../Renderer/Renderer.h"

#include <memory>

namespace Nebula::Pbr
{
    class EnergyEffectRenderer
    {
    public:
        void Initialize(Renderer& renderer);
        void Shutdown();
        // origin: çizim uzayının dünya konumu; viewProjection sütun ana (yakın düzlem yönü için); luminanceScale: cd/m² → sahne.
        void Submit(Renderer& renderer, const EnergyEffects* effects, const double origin[3], const float camera[3],
            const float viewProjection[16], float viewportHeight, float luminanceScale, float depthNear, float depthFar);
        // depthNear/depthFar: bu geçişin yazdığı bakış derinliği aralığı (çoklu izdüşüm hacmi); dışındaki dilimler gönderilmez.

    private:
        static constexpr int Slices = 8;
        std::shared_ptr<Material> m_material;
        std::shared_ptr<Mesh> m_quad;
    };
}
