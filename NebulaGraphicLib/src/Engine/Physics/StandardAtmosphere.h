#pragma once

// Standart atmosfer ve aracın hava verisi (sürükleme, Mach, dinamik basınç, motorun dış basıncı).
//
//  - U.S. Standard Atmosphere 1976 (NOAA/NASA/USAF, NOAA-S/T 76-1562): 0–86 km geometrik yükseklikte yedi katman,
//    jeopotansiyel yükseklik H = r₀ h / (r₀ + h) (r₀ = 6 356 766 m), katmanda moleküler ölçek sıcaklığı
//    T_M = T_b + L_b (H − H_b); basınç hidrostatik denklemin kapalı çözümü (L ≠ 0: P = P_b (T_b / T_M)^(g₀ M₀ / R* L),
//    L = 0: P = P_b exp(−g₀ M₀ (H − H_b) / (R* T_b))); yoğunluk ρ = P M₀ / (R* T_M); ses hızı a = √(γ R* T_M / M₀).
//  - 86 km üstü: 1976 tablosunun yoğunlukları (Curtis, "Orbital Mechanics for Engineering Students" 3. bs., Ek D.41
//    atmosphere.m: 86–1000 km), komşu tablo noktaları arasında üstel ara değerleme. Basınç orada 86 km'deki değerin
//    yoğunlukla orantılı küçülmesi alınır (izotermal kabul; itkiye etkisi 1 N'nin altındadır).
//  - 1000 km üstü: hava yok.

#include "AirData.h"
#include "../Scene/Scene.h"

namespace Nebula
{
    namespace StandardAtmosphere
    {
        struct Properties
        {
            double temperature = 0.0;   // K (moleküler ölçek sıcaklığı; 86 km altında kinetik sıcaklıkla < 0,04 K fark)
            double pressure = 0.0;      // Pa
            double density = 0.0;       // kg/m³
            double speedOfSound = 0.0;  // m/s
        };
        constexpr double SeaLevelPressure = 101325.0;   // Pa (P₀)

        // h: geometrik yükseklik (m), elipsoide göre. h < 0 deniz seviyesi değerleri.
        Properties At(double geometricAltitude);
    }

    namespace Aerodynamics
    {
        // Sahnedeki bir cismin hava verisi (time: fizik saati). Merkez yoksa ya da atmosfersizse valid = false.
        AirData Air(const Scene& scene, const Entity& e, double time);
        // Sürükleme kuvveti D = −½ ρ V |V| C_D A (havaya göre hızın tersi yönde; nokta kütle, Curtis §11.3 Denk. 11.6).
        void Drag(const AirData& air, double cdA, double out[3]);
    }
}
