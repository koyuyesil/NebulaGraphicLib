#pragma once

// Roket egzoz jeti (plume): ışıyan ve soğuran ortam olarak ışın yürütme ("ray marching", Real-Time Rendering 4. bs.
// §14.3, katılımcı ortam). Her jet, eksenine hizalı bir kutuyla sınırlanır; kutunun arka yüzlerinden kameraya giden ışın
// boyunca (kutuya giriş → arka yüz ya da sahne derinliği) yayılım/soğurma denklemi ön-arka sırayla toplanır:
//   L += T · S · (1 − e^{−κ Δs}) + T · j_d Δs,  T ← T · e^{−κ Δs}
// Kaynak fonksiyonu S sabit (izotermal gaz, Kirchhoff), soğurma katsayısı κ(x, ρ) jet yarıçapı r(x) ile ölçeklenir.
// Radyal dağılım Gauss (e^{−2ρ²/r²}); eksen boyunca enerji akısı korunur (κ ∝ (r_e/r)²) ve karışma ile söner (e^{−x/L_c}).
// Jet yarıçapı çıkıştan tam genişlemiş yarıçapa ilk şok hücresi boyunca geçer, sonra karışma katmanıyla açılır.
// Mach diskleri (şok elmasları) şok hücresi aralığında (Effects/RocketPlume) ek ışımadır.
// YAKLAŞIK YÖNTEM: karışma açısı (tan 0,06), elmas genişliği ve sönümü, sönüm boyu sabit katsayılardır; jet içi
// sıcaklık dağılımı ve saçılma yoktur. Sonuç önçarpımlı "over" ile karışır (BlendMode::Premultiplied).
// Çoklu izdüşüm kesitlerinde ışın, kesitin görüş derinliği aralığına kırpılır (parçacıklarla aynı kural).

#include "../Renderer/Renderer.h"

#include <memory>
#include <vector>

namespace Nebula::Pbr
{
    struct PlumeInstance
    {
        float exit[3] = { 0, 0, 0 };        // çizim uzayında lüle çıkış merkezi
        float axis[3] = { 0, -1, 0 };       // egzoz yönü (birim)
        float exitRadius = 1.0f;            // m
        float jetRadius = 1.0f;             // m, tam genişlemiş
        float coreLength = 30.0f;           // m, ışımanın e-katlanma boyu
        float cellSpacing = 0.0f;           // m, şok hücresi aralığı (0: elmas yok)
        float spread = 0.06f;               // karışma katmanı açılımı (tan)
        float diamonds = 0.0f;              // Mach diski ışıma çarpanı
        float source[3] = { 0, 0, 0 };      // S: kaynak ışınımı (sahne birimi, pozlama öncesi)
        float opticalDepth = 0.02f;         // çıkışta eksen kirişinin optik kalınlığı
        float diamondEmission[3] = { 0, 0, 0 };   // elmas ışıması (sahne birimi / m, çarpandan önce)
    };

    class PlumeRenderer
    {
    public:
        void Initialize(Renderer& renderer);
        void Shutdown();
        // Etkin kare sabitleriyle çiz (PbrRenderer her kesitte çağırır).
        void Submit(Renderer& renderer, const std::vector<PlumeInstance>& plumes);

    private:
        std::shared_ptr<Material> m_material;
        std::shared_ptr<Mesh> m_box;
    };
}
