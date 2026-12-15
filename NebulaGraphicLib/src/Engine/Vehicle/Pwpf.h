#pragma once
// PWPF (darbe genişliği – darbe frekansı) modülatörü: sürekli tork komutunu açık/kapalı RCS darbelerine çevirir.
// Gerçek iticiler kısmi itki veremez; komutun zaman ortalaması darbelerin doluluk oranıyla verilir.
//
//   Yapı (Wie, "Space Vehicle Dynamics and Control", 2. bs., §7.3; Song & Agrawal 2001, J. Guidance 24(1)):
//     e = u − y                         (geri besleme: çıkış girdiden çıkarılır)
//     τ ḟ = K e − f                     (birinci dereceden süzgeç; adımda tam ayrıklaştırma f ← f a + K e (1 − a), a = e^{−Δt/τ})
//     Schmitt tetiği: kapalıyken |f| > U_on → y = ±1; açıkken |f| < U_off → y = 0
//   Ölü bölge: |u| < U_on / K ateşlemez (sınır döngüsü, yakıt tasarrufu). Sabit u > U_on/K için darbe süreleri
//   T_on = τ ln((U_on − K(u−1)) / (U_off − K(u−1))), T_off = τ ln((Ku − U_off) / (Ku − U_on)); doluluk oranı
//   T_on / (T_on + T_off) komutla yaklaşık doğrusal artar (u = 0,5 → 0,43). En kısa darbe (u = U_on/K):
//   Δ_min = −τ ln(1 − h/K), h = U_on − U_off; varsayılanlarla ≈ 6,9 ms (bir karede tek darbe).
// Motor modülü: betikler NebulaHost::pwpfModulate ile kullanır (eksen başına bir durum).

namespace Nebula::Pwpf
{
    struct Settings
    {
        double gain = 4.5;            // K_m
        double timeConstant = 0.1;    // τ_m (s)
        double onThreshold = 0.45;    // U_on
        double offThreshold = 0.15;   // U_off
    };

    struct State
    {
        double filter = 0.0;   // f
        int output = 0;        // y ∈ {−1, 0, +1}
    };

    // Bir eksen, bir adım: u ∈ [−1, 1] komut, dt (s). Dönüş: itici çıkışı −1, 0 ya da +1.
    int Step(const Settings& settings, State& state, double u, double dt);
}
