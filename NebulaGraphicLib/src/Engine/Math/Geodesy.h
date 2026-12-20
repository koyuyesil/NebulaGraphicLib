#pragma once

// Dönel elipsoit üzerinde jeodezi (WGS 84 ve diğer basık cisimler). Yükseklik her yerde jeodeziktir: noktadan elipsoide
// inen normal boyunca uzaklık (NIMA TR8350.2, "WGS 84", 3. bs.; Bowring 1976 yinelemesi). Kutup yönü cismin dönme ekseni.
//  - Jeosentrik enlem ψ ile jeodezik enlem φ: tan ψ = (b/a)² tan φ.
//  - Elipsoit yarıçapı (jeosentrik enlemde): R(ψ) = ab / √(b² cos²ψ + a² sin²ψ).
//  - Kartezyen → jeodezik: p = |r × k̂|, z = r·k̂; φ ← atan2(z + e'² b sin³θ, p − e² a cos³θ) (Bowring), h = p/cos φ − N.
//  - Ufuk (geometrik): elipsoit kutup ekseni boyunca a/b ile ölçeklenince a yarıçaplı küre olur; teğetlik doğrusal
//    dönüşümde korunur, küredeki değme çemberi geri ölçeklenince elipsoidin ufuk eğrisidir.

#include <algorithm>
#include <cmath>

namespace Nebula::Geodesy
{
    constexpr double Wgs84A = 6378137.0;                     // m, ekvator yarıçapı
    constexpr double Wgs84InverseFlattening = 298.257223563;
    constexpr double Wgs84B = Wgs84A * (1.0 - 1.0 / Wgs84InverseFlattening);   // 6 356 752,314245 m
    constexpr double Wgs84Gm = 3.986004418e14;               // m³/s², atmosfer dahil

    struct Geodetic
    {
        double latitude = 0.0;    // rad, jeodezik
        double height = 0.0;      // m, elipsoit üstü
        double up[3] = { 0, 1, 0 };   // elipsoit normali (yerel düşey), r ile aynı eksenlerde
    };

    inline double GeocentricFromGeodetic(double geodeticRad, double a, double b) { return std::atan((b * b) / (a * a) * std::tan(geodeticRad)); }
    inline double GeodeticFromGeocentric(double geocentricRad, double a, double b) { return std::atan((a * a) / (b * b) * std::tan(geocentricRad)); }
    inline double RadiusAtGeocentric(double geocentricRad, double a, double b)
    {
        const double s = std::sin(geocentricRad), c = std::cos(geocentricRad);
        return a * b / std::sqrt(b * b * c * c + a * a * s * s);
    }

    // r: cismin merkezine göre konum, pole: birim dönme ekseni (aynı eksenlerde).
    inline Geodetic FromCartesian(const double r[3], const double pole[3], double a, double b)
    {
        Geodetic g;
        const double z = r[0] * pole[0] + r[1] * pole[1] + r[2] * pole[2];
        double eq[3] = { r[0] - z * pole[0], r[1] - z * pole[1], r[2] - z * pole[2] };
        const double p = std::sqrt(eq[0] * eq[0] + eq[1] * eq[1] + eq[2] * eq[2]);
        const double e2 = 1.0 - (b * b) / (a * a), ep2 = (a * a) / (b * b) - 1.0;
        if (p < 1e-9)
        {
            g.latitude = z >= 0.0 ? 1.5707963267948966 : -1.5707963267948966;
            g.height = std::fabs(z) - b;
            for (int k = 0; k < 3; ++k) g.up[k] = (z >= 0.0 ? 1.0 : -1.0) * pole[k];
            return g;
        }
        for (double& v : eq) v /= p;
        // Bowring: parametrik enlem θ ile başla, iki yineleme mm altı duyarlık verir (yörünge yüksekliklerinde de).
        double theta = std::atan2(z * a, p * b), phi = 0.0;
        for (int i = 0; i < 3; ++i)
        {
            const double st = std::sin(theta), ct = std::cos(theta);
            phi = std::atan2(z + ep2 * b * st * st * st, p - e2 * a * ct * ct * ct);
            theta = std::atan2(b * std::sin(phi), a * std::cos(phi));
        }
        const double sp = std::sin(phi), cp = std::cos(phi);
        const double N = a / std::sqrt(1.0 - e2 * sp * sp);
        g.latitude = phi;
        g.height = std::fabs(cp) > 1e-9 ? p / cp - N : std::fabs(z) - b;
        for (int k = 0; k < 3; ++k) g.up[k] = cp * eq[k] + sp * pole[k];
        return g;
    }
}
