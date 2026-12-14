#pragma once

// Göreli hareket: hedef aracın yerel dikey/yerel yatay (LVLH) çerçevesi, Clohessy–Wiltshire (Hill) denklemleri ve
// yörünge parametre karşılaştırması. Buluşma ve kenetlenme göstergeleri, otonom yaklaşma ve betikler ortak kullanır.
// Kaynak: H. D. Curtis, "Orbital Mechanics for Engineering Students" (3. bs.), §7.2–7.5:
//   - LVLH (Curtis §7.2): x = r̂ (radyal, R-bar dışa), y = ĥ × r̂ (V-bar; dairesel yörüngede gidiş yönü), z = ĥ (H-bar).
//     Göreli konum δr = Q (r_B − r_A), göreli hız δv = Q (v_B − v_A − Ω × (r_B − r_A)), Ω = h / r² (denk. 7.13–7.14).
//   - CW denklemleri (dairesel hedef yörüngesi, |δr| ≪ r; Curtis §7.4–7.5, denk. 7.36 ve 7.53): ortalama hareket n.
//     Durum geçiş matrisi Φ(t) ile δr(t) = Φrr δr0 + Φrv δv0, δv(t) = Φvr δr0 + Φvv δv0.
//     Doğrusallaştırılmış modeldir: hedef yörüngesinin dışmerkezliği ve |δr|/r ile büyüyen hata ölçülür (test).
//   - İki itkili CW hedeflemesi: δv0⁺ = Φrv⁻¹ (δr_f − Φrr δr0) (denk. 7.56).
namespace Nebula
{
    namespace RelativeMotion
    {
        // LVLH taban vektörleri (satırlar: x̂, ŷ, ẑ; r, v ile aynı eksenlerde) ve açısal hız Ω = |h|/r².
        struct Frame
        {
            double Q[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
            double omega = 0.0;         // rad/s
            double radius = 0.0;        // m: hedefin çekiciye uzaklığı
        };
        bool LvlhFrame(const double rTarget[3], const double vTarget[3], Frame& out);

        struct State
        {
            double r[3] = { 0, 0, 0 };  // m: x radyal (+ dışa, hedefin "üstü"), y V-bar (+ ileri), z H-bar (+ yörünge normali)
            double v[3] = { 0, 0, 0 };  // m/s: LVLH'de (dönen çerçevede) hız
        };
        // Takipçinin hedefe göre LVLH durumu (r, v: aynı çekiciye göre eylemsiz durumlar).
        bool Relative(const double rTarget[3], const double vTarget[3], const double rChaser[3], const double vChaser[3], State& out);
        // LVLH vektörünü eylemsiz eksenlere çevirir (yalnız dönüş; Δv yönü gibi).
        void LvlhToInertial(const Frame& f, const double lvlh[3], double out[3]);

        // CW durum geçiş matrisi (3×3 bloklar, satır düzeni) ve yayılım. n: ortalama hareket (rad/s).
        struct Stm
        {
            double rr[9], rv[9], vr[9], vv[9];
        };
        Stm CwStm(double n, double t);
        State CwPropagate(double n, const State& s0, double t);
        // İki itkili aktarım: s0'dan t sonra rTarget'a varmak için ilk itki sonrası hız (LVLH) ve varış hızı.
        // Φrv tekil (t ≈ k·2π/n) ise false.
        bool CwTwoImpulse(double n, const State& s0, const double rFinal[3], double t, double v0Plus[3], double vFinalMinus[3]);

        // Yörünge parametrelerini karşılaştırma (aynı çekici, eylemsiz durumlar).
        struct Comparison
        {
            double relativeInclinationDeg = 0.0;   // iki açısal momentum arasındaki açı
            double phaseAngleDeg = 0.0;            // hedefin takipçiye göre ileride olduğu açı, takipçinin yörünge düzleminde (−180..180)
            double deltaSemiMajorAxis = 0.0;       // m: a_takipçi − a_hedef (+: takipçi yüksekte, daha yavaş)
            double deltaEccentricity = 0.0;
            double deltaPeriapsis = 0.0, deltaApoapsis = 0.0;   // m
            double synodicPeriod = 0.0;            // s: fazın 360° dönmesi (2π / |n_t − n_c|); eşit a'da sonsuz
            double timeToPhaseZero = 0.0;          // s: mevcut a farkıyla faz sıfırlanana dek (∞: yaklaşmıyor)
            double timeToNode = 0.0;               // s: takipçinin göreli düğüme (iki düzlemin kesişimine) varması
            double planeChangeDv = 0.0;            // m/s: düğümde düzlem eşleştirme 2 v sin(Δi/2) (Curtis denk. 6.21)
            double radialOffset = 0.0;             // m: hedefe göre radyal fark (+: takipçi yukarıda)
        };
        bool Compare(double mu, const double rTarget[3], const double vTarget[3], const double rChaser[3], const double vChaser[3], Comparison& out);
    }
}
