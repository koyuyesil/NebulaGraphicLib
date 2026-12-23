#pragma once

// Güneş sistemi cisimlerinin konumu ve Ay'ın yönelimi (düşük duyarlıklı efemeris — yaklaşık yöntem).
//
//  - Gezegenler (ve Dünya-Ay barisentri): JPL, E. M. Standish, "Keplerian Elements for Approximate Positions of the
//    Major Planets", Tablo 1 (1800–2050, J2000 ekliptiği). Kepler denklemi Newton yöntemiyle çözülür.
//    Duyarlık: iç gezegenler ~10–20″, dış gezegenler ~1′ mertebesi.
//  - Ay (yer merkezli): Astronomical Almanac "low precision formulae for the Moon" (ekliptik boylam ~0,3°, enlem ~0,2°,
//    paralaks ~0,003°); tarih ekinoksundan J2000'e genel presesyonla (1,39697°/yüzyıl; Meeus, "Astronomical
//    Algorithms", böl. 21) çevrilir. Dünya = barisentr − μ·(Ay), μ = 1/(1 + 81,30056).
//  - Ekliptik → ekvatoral: ε = 23,43928° (J2000).
//  - Ay'ın dönme modeli: IAU WGCCRE 2009 (Archinal ve ark. 2011, Celest. Mech. Dyn. Astr. 109, 101): kutup (α0, δ0)
//    ve asal meridyen W, E1–E13 periyodik terimleriyle.
// Işık yolu süresi, sapınç (aberration) ve ΔT (TT − UT ≈ 70 s) ihmal edilir; hepsi bu duyarlığın altındadır.
// Gerçek zamanlı oyun görseli ve gelgit ivmesi (~10⁻⁵ m/s²) için yeterlidir.
//
// YÜKSEK DUYARLIK: Use() ile bir JPL DE440 kesiti (EphemerisKernel) seçilirse konumlar ondan gelir; kesitin kapsadığı
// tarihlerin dışında yukarıdaki formüllere dönülür. Seçim sahne ayarıdır (SceneEnvironment::ephemeris).

#include <string>

namespace Nebula
{
    namespace Ephemeris
    {
        enum class Body { Sun, Mercury, Venus, Earth, Moon, Mars, Jupiter, Saturn, Uranus, Neptune, Count };

        struct BodyInfo
        {
            const char* name;          // Türkçe ad
            double gm;                 // m³/s²: JPL DE440 (Park ve ark. 2021, AJ 161, 105); gezegenlerde sistem (uydular dahil)
            double radius;             // m: ortalama yarıçap
            double polarRatio;         // kutup / ekvator yarıçapı (basıklık)
            double poleRa, poleDec;    // derece: dönme kutbu (IAU WGCCRE 2009, J2000; sabit kısım)
            double w0, wRate;          // derece, derece/gün: asal meridyen W = w0 + wRate·d
            // İkinci bölgesel harmonik ve tanımlandığı ekvator yarıçapı (Physics/Oblateness.h). 0: nokta kütle sayılır.
            // Dünya: IERS Conventions (2010), Tablo 1.1 (J2 = 1,0826359·10⁻³, a_E = 6378136,6 m). Ay'da J2 tek başına
            // yetmez (C22 aynı mertebededir); Ay kütleçekimi ayrı bir modelle eklenecek (extras/docs/Plan.md P6).
            double j2 = 0.0, j2Radius = 0.0;
        };
        const BodyInfo& Info(Body body);

        // Kullanılacak efemeris dosyası (boş: düşük duyarlıklı formüller). Program genelinde geçerlidir; CelestialFrame::Update
        // etkin sahnenin seçimini uygular. Dosya bir kez okunur. Okunamazsa formüller kullanılır ve false döner.
        bool Use(const std::string& path, std::string* error = nullptr);
        // Etkin dosyanın kimliği (0: formüller). Konumlardan türetilmiş çizelgelerin geçerliliği için.
        const void* ActiveKernel();

        constexpr double JulianDateJ2000 = 2451545.0;
        constexpr double AstronomicalUnit = 1.495978707e11; // m (IAU 2012)

        // Ay merkezli konum (m), J2000 ekvatoral çerçeve. jd: Jülyen günü (TT ≈ UT).
        void MoonCentric(Body body, double jd, double out[3]);
        // center merkezli konum (m), J2000 ekvatoral: MoonCentric(body) − MoonCentric(center).
        void Centric(Body center, Body body, double jd, double out[3]);
        // Cismin IAU dönme modeli: kutup (α0, δ0) ve asal meridyen W (derece). Ay için MoonOrientation (E1–E13 terimleri);
        // diğerlerinde BodyInfo'daki sabit kutup ve W = w0 + wRate·d (Dünya: kutbun presesyonu ~0,0064°/yıl, ihmal).
        void Orientation(Body body, double jd, double& poleRaDeg, double& poleDecDeg, double& primeMeridianDeg);
        // Ay'ın IAU dönme modeli: kutup (α0, δ0) ve asal meridyen W (derece).
        void MoonOrientation(double jd, double& poleRaDeg, double& poleDecDeg, double& primeMeridianDeg);
    }
}
