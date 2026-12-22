#pragma once

// Silah fiziğinin geometri ve güdüm parçaları (sahneden bağımsız, saf işlevler).
//  - Kesit–kutu kesişimi: dilim yöntemi (Kay & Kajiya 1986; Ericson, "Real-Time Collision Detection", 2005, §5.3.3). Kutu
//    kendi ekseninde (eksene hizalı); mermi bir adımda kutuya göre p0 → p1 doğrusu boyunca gider (adım içinde göreli ivmenin
//    etkisi ½ a h²; LEO'da gelgit ivmesi ~10⁻⁵ m/s², h = 1/60 s için ~10⁻⁹ m).
//  - Noktaya en yakın geçiş: kesit üzerinde parametre t = clamp(((c − p0)·d) / |d|², 0, 1) (Ericson §5.1.2).
//  - Gauss ışını (Siegman, "Lasers", 1986, §17.1): w(z) = w₀ √(1 + (z/z_R)²), z_R = π w₀² / (M² λ). Yarıçapı a olan dairesel
//    hedefe düşen güç payı 1 − exp(−2 a² / w²) (Saleh & Teich, "Fundamentals of Photonics", §3.1).
//  - Orantılı seyir (Zarchan, "Tactical and Strategic Missile Guidance", 6. bs., böl. 2; üç boyutta gerçek PN, Shneydor 1998):
//    r = hedef − önleyici, v = ṙ, görüş hattı dönme hızı Ω = r × v / |r|², yaklaşma hızı V_c = −r·v/|r|,
//    komut a = N V_c (Ω × r̂) (görüş hattına dik).

namespace Nebula
{
    namespace Ballistics
    {
        // Eksene hizalı kutu (merkez c, yarı boyutlar h) ile p0→p1 kesiti. İsabette t ∈ [0, 1] (giriş anı) ve giriş yüzünün
        // normal ekseni (0, 1, 2; işaretli: ±(eksen+1)) döner. p0 kutunun içindeyse t = 0.
        bool SegmentBox(const double p0[3], const double p1[3], const double c[3], const double h[3], double& t, int& face);
        // Işın (o + s d, d birim, 0 ≤ s ≤ maxS) ile kutu: s döner.
        bool RayBox(const double o[3], const double d[3], double maxS, const double c[3], const double h[3], double& s, int& face);
        // p0→p1 kesitinin c noktasına en yakın parametresi ve uzaklığı.
        double ClosestOnSegment(const double p0[3], const double p1[3], const double c[3], double& t);
        // Gauss ışın yarıçapı w(z) ve yarıçapı a olan hedefe düşen pay.
        double BeamRadius(double w0, double wavelength, double m2, double z);
        double ApertureFraction(double a, double w);
        // Orantılı seyir ivme komutu (r, v: hedefin önleyiciye göre konumu ve hızı). V_c ≤ 0 ise yalnız dik bileşen yine verilir.
        void ProportionalNavigation(const double r[3], const double v[3], double gain, double a[3], double& closing);
    }
}
