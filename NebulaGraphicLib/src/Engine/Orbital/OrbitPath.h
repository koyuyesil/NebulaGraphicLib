#pragma once
#include <algorithm>
#include <cmath>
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

    // Uyarlamalı bölme (yörünge çizgisi ve rota öngörüsü ortak): [a, b] aralığı ortasından ikiye bölünür, ta ki kirişin sehimi
    // ≤ tolerance × (kirişin kameraya uzaklığı) olana dek (ekranda sabit açısal hata; Foley ve ark. §11.2.7 düzlük sınaması).
    // at(t, Point&) → bool; emit(t0, p0, t1, p1) sırayla. minDepth: büküm noktasında sehim sıfır çıkabildiği için en az bölme.
    template <class At, class Emit>
    void Subdivide(const At& at, double a, const Point& pa, double b, const Point& pb, const double camera[3], double tolerance,
        int minDepth, const Emit& emit)
    {
        constexpr int MaxDepth = 24;
        struct Piece { double a, b; Point pa, pb; int depth; };
        Piece stack[MaxDepth + 2];
        int top = 0;
        stack[top++] = { a, b, pa, pb, 0 };
        while (top > 0)
        {
            const Piece s = stack[--top];
            const double m = 0.5 * (s.a + s.b);
            Point pm{};
            if (s.depth < MaxDepth && at(m, pm))
            {
                const double e[3] = { pm.x - 0.5 * (s.pa.x + s.pb.x), pm.y - 0.5 * (s.pa.y + s.pb.y), pm.z - 0.5 * (s.pa.z + s.pb.z) };
                // Kirişin kameraya en yakın noktası
                const double d[3] = { s.pb.x - s.pa.x, s.pb.y - s.pa.y, s.pb.z - s.pa.z }, c[3] = { camera[0] - s.pa.x, camera[1] - s.pa.y, camera[2] - s.pa.z };
                const double dd = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
                const double u = dd > 0.0 ? std::clamp((c[0] * d[0] + c[1] * d[1] + c[2] * d[2]) / dd, 0.0, 1.0) : 0.0;
                const double n[3] = { c[0] - u * d[0], c[1] - u * d[1], c[2] - u * d[2] };
                if (s.depth < minDepth || std::sqrt(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]) > tolerance * std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]))
                {
                    stack[top++] = { m, s.b, pm, s.pb, s.depth + 1 };   // sonra işlenir (sağ yarı)
                    stack[top++] = { s.a, m, s.pa, pm, s.depth + 1 };   // önce (sol yarı)
                    continue;
                }
            }
            emit(s.a, s.pa, s.b, s.pb);
        }
    }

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
