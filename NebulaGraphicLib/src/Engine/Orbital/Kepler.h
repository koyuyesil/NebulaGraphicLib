#pragma once

// İki cisim (Kepler) yörüngesi: yörünge öğeleri ↔ durum vektörü ve evrensel değişkenlerle analitik yayılım.
// Kaynak: H. D. Curtis, "Orbital Mechanics for Engineering Students" (3. bs.), §3.7 (evrensel Kepler denklemi,
// Stumpff fonksiyonları, Lagrange f ve g katsayıları; Algoritma 3.3–3.4) ve Algoritma 4.5 (öğeler → durum).
// Eliptik, parabolik ve hiperbolik yörüngelerde aynı formül geçerlidir. Kesin çözümdür (yaklaşık yöntem değildir):
// evrensel anomali χ Newton yöntemiyle makine duyarlığına kadar çözülür.

namespace Nebula
{
    namespace Kepler
    {
        struct State
        {
            double r[3] = { 0.0, 0.0, 0.0 };   // m
            double v[3] = { 0.0, 0.0, 0.0 };   // m/s
        };

        // Klasik öğeler (eliptik, e < 1): a (m), e, i, Ω, ω (derece), ortalama anomali M (derece).
        struct Elements
        {
            double a = 0.0, e = 0.0;
            double inclinationDeg = 0.0, raanDeg = 0.0, argPeriapsisDeg = 0.0, meanAnomalyDeg = 0.0;
        };

        // Stumpff fonksiyonları C(z), S(z) (Curtis denk. 3.52–3.53); z ≈ 0'da seri açılımı.
        double StumpffC(double z);
        double StumpffS(double z);

        // Durumu dt saniye ilerletir (dt < 0 geriye). mu = GM (m³/s²). Yakınsamazsa false (durum değişmez).
        bool Propagate(double mu, const State& s0, double dt, State& out);

        // Öğelerden durum (referans düzlemi, öğelerin tanımlandığı çerçeve).
        State FromElements(double mu, const Elements& el);
        // Yeriberi ve yeröte yarıçapı (m) ve dışmerkezlik: r_p = h²/(μ(1+e)), r_a = h²/(μ(1−e)) (Curtis §2.6);
        // e ≥ 1 ise yeröte sonsuz (HUGE_VAL).
        void Apsides(double mu, const double r[3], const double v[3], double& periapsis, double& apoapsis, double& eccentricity);
        // Ortalama anomaliden dışmerkez anomali: Kepler denklemi M = E − e sin E (Newton, Curtis Alg. 3.1).
        double EccentricAnomaly(double meanAnomalyRad, double e);
    }
}
