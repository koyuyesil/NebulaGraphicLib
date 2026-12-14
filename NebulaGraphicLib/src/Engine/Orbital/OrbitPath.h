#pragma once
#include <vector>

// Yörünge yolu örnekleme (motor; HUD, yörünge çizgisi ve rota tüneli ortak kullanır).
namespace Nebula::OrbitPath
{
    struct Point { double x, y, z; };

    // Anlık (oskülatör) Kepler koniği: çekiciye göre konum r ve eylemsiz hız v'den (aynı eksenlerde) koninin noktaları,
    // aynı eksenlerde ve çekiciye göre. Yöntem (Curtis, "Orbital Mechanics for Engineering Students", 3. bs.):
    //   h = r × v, e = (v × h)/μ − r/|r|, p = h²/μ; perifokal taban P = ê (dairede r̂), Q = ĥ × P;
    //   r(ν) = p / (1 + e cos ν) (cos ν P + sin ν Q)  (§2.6, denklem 2.45 ve §4.4).
    //   Elips (e < 1): eksantrik anomali E ∈ [0, 2π) eşit aralıkla; cos ν = (cos E − e)/(1 − e cos E) (denk. 3.13a).
    //   Hiperbol / parabol (e ≥ 1): ν ∈ (−ν∞, ν∞), maxRadius'a kadar; ν∞ = acos(−1/e) (denk. 2.100).
    // Elipste yol kapalıdır (ilk nokta sonda tekrarlanır). maxRadius'u aşan elips noktaları da kesilir (etki alanı dışı).
    // Dönüş: en az iki nokta üretildiyse true (açısal momentum ~0 olan düz düşüşte false).
    bool SampleConic(double mu, const double r[3], const double v[3], int segments, double maxRadius, std::vector<Point>& out);

    // Yörünge çizgisi (elips, parabol, hiperbol için tek model): aynı konik, yörünge düzlemine sabitlenmiş bir açı
    // ızgarasında örneklenir. θ, düzlemdeki sabit bir referans yönden (sahne eksenlerinden düzleme en az eğik olanın
    // izdüşümü) ölçülür; nokta r(θ) = p / (1 + e·û(θ)) û(θ) (ê·û = cos ν; yerberi açısı gerekmez, e ≈ 0'da da kararlı).
    // Taban ızgarası θ = 2πk/baseSegments; her parça orta noktasından ikiye bölünür, ta ki kirişin sehimi
    // ≤ tolerance × (kirişin kameraya uzaklığı) olana dek (ekranda sabit açısal hata). Bölme noktaları ikili kesirlerdir:
    // kamera ya da cisim hareket ettikçe köşeler yörünge üzerinde yerinde kalır, yalnız sıklık değişir (çizgi titremez).
    // Açık kol (e ≥ 1 ya da maxRadius'u aşan elips): yerberi çevresinde r ≤ maxRadius aralığı; uçlar tam sınırda.
    // camera: çekiciye göre, r ile aynı eksenlerde. out: ardışık noktalar (kapalı elipste ilk nokta sonda tekrarlanır).
    bool AdaptiveConic(double mu, const double r[3], const double v[3], int baseSegments, double maxRadius, const double camera[3],
        double tolerance, std::vector<Point>& out);
}
