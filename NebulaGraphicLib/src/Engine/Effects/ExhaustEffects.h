#pragma once

// Araç efektleri için parçacık yayıcıları (ParticleSystem): her fizik adımında (VehicleController::StepPhysics) çağrılır.
//  - Egzoz dumanı (ThrusterComponent::smoke > 0, alev açık, havada): ağızdan iz bırakan duman. Parçacık aralığı ağzın
//    havaya göre yolu boyunca sabit (hızlanınca iz kopmaz). İlk yarıçap az genişlemiş jetin yarıçapı: dış basınç düştükçe
//    jet ağızdan çıkınca genişler, r ≈ r_ağız √(p_ağız / p_dış) (izantropik genişleme, ideal gazda kesit alanı ~ basınç⁻¹ ile
//    büyür; Sutton & Biblarz, "Rocket Propulsion Elements" §3.3). Havaya göre ilk hız egzoz hızı, gevşeme süresi seyrek
//    havada uzar (√(ρ₀/ρ)): yüksekte jet daha uzun görünür.
//  - Yer bulutu (duman yayan itici yerden az yüksekteyken): alev çukurunda yön değiştiren egzoz ve sudan doğan buhar,
//    itki eksenine dik yayılır.
//  - Ayırma motorları (FreeStageState::burnLeft > 0): her kümeden parlama ve duman; egzoz itkinin tersine.
// YAKLAŞIK YÖNTEM: katsayılar (egzoz hızı, gevşeme süresi, yayınım, ağız basıncı) sabittir; görsel efekttir, fiziği etkilemez.

namespace Nebula
{
    class Scene;
    namespace ExhaustEffects
    {
        // time: adımın sonundaki fizik saati, h: adım boyu.
        void Step(Scene& scene, double time, double h);
    }
}
