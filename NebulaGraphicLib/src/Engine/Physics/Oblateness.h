#pragma once

// Basık cismin kütleçekimi: ikinci bölgesel harmonik J2.
//
//  - Potansiyel (Montenbruck & Gill, "Satellite Orbits", §3.2; Curtis §10.6):
//      U(r) = (μ/r) [1 − J2 (R/r)² (3 sin²φ − 1)/2],  sin φ = r̂·p̂ (p̂: dönme kutbu)
//    Nokta kütleye eklenen ivme, ek terimin gradyanıdır:
//      a = −(3/2) J2 μ R²/r⁵ [ (1 − 5 (r̂·p̂)²) r + 2 (r·p̂) p̂ ]
//  - Yörüngeye uzun süreli etkisi, düğümün gerilemesi (Curtis denk. 10.92, birinci derece):
//      Ω̇ = −(3/2) n J2 (R/p)² cos i
// Yüksek harmonikler (J3, J4, C22, …) yoktur: Dünya'da J2'nin ~1/400'ü kadardır.

#include <cmath>

namespace Nebula
{
    // r: noktanın cismin merkezine göre konumu (m); pole: dönme kutbunun birim yönü (r ile aynı eksenlerde).
    // Nokta kütlenin ivmesine EKLENECEK J2 ivmesi (m/s²).
    inline void OblatenessAcceleration(double gm, double j2, double referenceRadius, const double pole[3], const double r[3], double a[3])
    {
        const double r2 = r[0] * r[0] + r[1] * r[1] + r[2] * r[2];
        if (r2 <= 0.0 || j2 == 0.0)
        {
            a[0] = a[1] = a[2] = 0.0;
            return;
        }
        const double axial = r[0] * pole[0] + r[1] * pole[1] + r[2] * pole[2];
        const double k = -1.5 * j2 * gm * referenceRadius * referenceRadius / (r2 * r2 * std::sqrt(r2));
        const double radial = 1.0 - 5.0 * axial * axial / r2;
        for (int c = 0; c < 3; ++c) a[c] = k * (radial * r[c] + 2.0 * axial * pole[c]);
    }

    // Düğümün birinci derece uzun süreli kayması (rad/s). a: yarı büyük eksen (m), e: dışmerkezlik, inclination: rad.
    inline double NodalPrecessionRate(double gm, double j2, double referenceRadius, double a, double e, double inclination)
    {
        const double p = a * (1.0 - e * e), q = referenceRadius / p;
        return -1.5 * std::sqrt(gm / (a * a * a)) * j2 * q * q * std::cos(inclination);
    }
}
