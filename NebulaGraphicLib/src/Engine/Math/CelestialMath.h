#pragma once

// Gök küresi dönüşümleri (yıldız alanı ve gök cisimleri aynı dönüşümü kullanır).

#include <cmath>

namespace Nebula
{
    namespace CelestialMath
    {
        constexpr double Deg = 3.14159265358979323846 / 180.0;

        // J2000 ekvatoral birim vektör → sahnenin yerel ufuk çerçevesi (+X doğu, +Y başucu, +Z güney; kuzey −Z).
        // Cisim sabit çerçeve (IAU): z = kutup p, x = düğüm Q = ẑ_ekv × p, y = p × Q. Yerel meridyen düğümden θ kadar
        // döndürülmüştür (θ = W + λ, saat açısı H = θ − α). Ufuk sistemi: Meeus, "Astronomical Algorithms", §13.
        // out: satır düzeninde 3×3 matris, yerel = out · ekvatoral.
        inline void EquatorialToHorizon(double poleRaDeg, double poleDecDeg, double latitudeDeg, double localAngleDeg, double out[9])
        {
            const double a = poleRaDeg * Deg, d = poleDecDeg * Deg;
            const double p[3] = { std::cos(d) * std::cos(a), std::cos(d) * std::sin(a), std::sin(d) };
            // Q düğümü (IAU WGCCRE): cismin ekvatorunun ICRF ekvatorunu kestiği çıkış düğümü, RA = α₀ + 90°. Asal meridyen
            // açısı W bu düğümden ölçülür. Kutup tam ICRF kutbundaysa (Dünya: α₀ = 0, δ₀ = 90°) kesişim tanımsızdır; düğüm
            // yine α₀ + 90° alınır (+X değil: o 90° = 6 sa yerel saat kaydırır; Greenwich RA = 90° + W ≈ GMST).
            const double q[3] = { -std::sin(a), std::cos(a), 0.0 };   // = (−p_y, p_x, 0) / cos δ₀
            const double y[3] = { p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0] };
            const double t = localAngleDeg * Deg, ct = std::cos(t), st = std::sin(t);
            double m[3][3];
            for (int k = 0; k < 3; ++k)
            {
                m[0][k] = ct * q[k] + st * y[k];    // meridyen yönü:  cos δ · cos H
                m[1][k] = -st * q[k] + ct * y[k];   //                −cos δ · sin H (doğu bileşeni)
                m[2][k] = p[k];                     //                 sin δ
            }
            // Doğu = −cos δ sin H, başucu = sin φ sin δ + cos φ cos δ cos H, kuzey = cos φ sin δ − sin φ cos δ cos H.
            // Sahne sağ ellidir: (doğu, başucu, güney) = (+X, +Y, +Z).
            const double f = latitudeDeg * Deg, cf = std::cos(f), sf = std::sin(f);
            for (int k = 0; k < 3; ++k)
            {
                out[0 * 3 + k] = m[1][k];
                out[1 * 3 + k] = sf * m[2][k] + cf * m[0][k];
                out[2 * 3 + k] = sf * m[0][k] - cf * m[2][k];
            }
        }

        inline void Apply(const double m[9], const double v[3], double out[3])
        {
            for (int r = 0; r < 3; ++r) out[r] = m[r * 3] * v[0] + m[r * 3 + 1] * v[1] + m[r * 3 + 2] * v[2];
        }
    }
}
