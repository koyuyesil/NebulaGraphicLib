#pragma once

// Yüksek duyarlıklı efemeris: JPL DE440'tan kesilmiş Chebyshev katsayıları (oyunun Tools/build_ephemeris.py).
//
//  - Kaynak: Park ve ark. 2021, AJ 161, 105 (DE440); kayıt biçimi NAIF "SPK Required Reading", tip 2.
//  - Konum: x(t) = Σ c_k T_k(τ), τ = (t − orta) / yarı aralık; toplam Clenshaw yinelemesiyle (Clenshaw 1955; Press ve ark.,
//    "Numerical Recipes", §5.8).
//  - Zaman: çizelge TDB'dir, motorun Jülyen günü UTC. TDB ≈ TT = UTC + 32,184 s + (TAI − UTC); TDB − TT ≤ 2 ms ihmal
//    edilir (Ay ~2 m). TAI − UTC artık saniyeleri IERS Bulletin C çizelgesinden; 1972 öncesinde ΔT ≈ 40 s sabit alınır.
//  - Mars ve dış gezegenlerin konumu uydularıyla ortak kütle merkezidir (BodyInfo::gm de sistemindir).

#include "Ephemeris.h"

#include <memory>
#include <string>
#include <vector>

namespace Nebula
{
    class EphemerisKernel
    {
    public:
        // Dosyayı okur; olmazsa nullptr ve error.
        static std::shared_ptr<const EphemerisKernel> Load(const std::string& path, std::string* error = nullptr);

        // Bütün cisimler için ortak geçerlilik aralığı (UTC Jülyen günü).
        bool Covers(double jd) const { return jd >= m_firstJd && jd <= m_lastJd; }
        // Güneş sistemi kütle merkezine göre konum (m), ICRF ≈ J2000 ekvatoral. Aralık dışında false.
        bool Barycentric(Ephemeris::Body body, double jd, double out[3]) const;
        // Ay'ın Dünya'ya göre konumu (m): büyük barisentrik sayıların farkı alınmadan.
        bool MoonFromEarth(double jd, double out[3]) const;

        // UTC → TDB farkı (s).
        static double TdbMinusUtc(double jdUtc);

    private:
        struct Segment
        {
            int target = 0, center = 0;
            double start = 0.0, interval = 0.0;   // s, TDB J2000'den
            unsigned count = 0, coefficients = 0;
            std::vector<double> data;             // kayıt × 3 × katsayı (km)
        };
        const Segment* Find(int target) const;
        static bool Evaluate(const Segment& s, double seconds, double out[3]);

        std::vector<Segment> m_segments;
        double m_firstJd = 0.0, m_lastJd = 0.0;
    };
}
