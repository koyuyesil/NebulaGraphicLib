#pragma once

// Merkez cisim + üçüncü cisim bozucuları altında yapay uydu yörüngesi (planlama ve görev kurulumu için; oyun fiziği değil).
//
//  - Hareket denklemi (merkez cisme göre, eylemsiz eksenler; Montenbruck & Gill, "Satellite Orbits", §3.2.1, Denk. 3.37):
//      r̈ = −μ_c r/|r|³ + Σ_k μ_k [ (s_k − r)/|s_k − r|³ − s_k/|s_k|³ ]
//    s_k bozucu cismin merkeze göre konumu (Ephemeris::Centric). İkinci terim merkez cismin bozucuya düşüşüdür (dolaylı
//    terim): sahnenin serbest düşen merkezli çerçevesindeki gelgit ivmesiyle aynı modeldir (PhysicsWorld).
//  - Tümlev: Dormand–Prince 5(4) gömülü Runge–Kutta, FSAL, uyarlamalı adım (Hairer, Nørsett & Wanner, "Solving Ordinary
//    Differential Equations I", 2. bs., §II.4–II.5; adım denetimi Denk. 4.11–4.13). Yerel hata ölçeği sc = atol + rtol·|y|.
//  - Yaklaşma: bir cisme göre göreli konum ve hızın iç çarpımı (r·v) işaret değiştirdiğinde en yakın an, o adımın başından
//    yeniden tümlevle ikiye bölmeyle bulunur.
// Birimler SI (m, m/s), zaman Jülyen günü (TT ≈ UT). Belirlenimci: sabit tolerans ve toplama sırası.

#include "../Physics/Ephemeris.h"

#include <functional>
#include <vector>

namespace Nebula
{
    namespace Orbital
    {
        struct CartesianState { double r[3] = { 0, 0, 0 }, v[3] = { 0, 0, 0 }; };

        struct Approach
        {
            bool found = false;
            double jd = 0.0;           // en yakın an
            double distance = 0.0;     // m, cismin merkezine
            CartesianState state;      // aracın merkez cisme göre durumu o anda
            CartesianState relative;   // cisme göre
        };

        class NBodyPropagator
        {
        public:
            NBodyPropagator(Ephemeris::Body center, std::vector<Ephemeris::Body> perturbers, double relativeTolerance = 1e-11,
                double absoluteTolerance = 1e-3);

            void Acceleration(double jd, const double r[3], double a[3]) const;
            // jd0'dan jd1'e (ileri ya da geri). onStep: kabul edilen her adımın sonunda (jd, durum); false dönerse durur.
            bool Propagate(double jd0, CartesianState& s, double jd1,
                const std::function<bool(double, const CartesianState&)>& onStep = nullptr) const;
            // [jd0, jd1] içinde body'ye ilk en yakın yaklaşma (yerel en küçük uzaklık).
            Approach ClosestApproach(double jd0, const CartesianState& s0, double jd1, Ephemeris::Body body) const;
            // Cismin merkeze göre konum ve hızı (hız merkezi farkla, ±30 s).
            void BodyState(Ephemeris::Body body, double jd, CartesianState& out) const;

            int Steps() const { return m_steps; }

        private:
            void Derivative(double jd, const double y[6], double dy[6]) const;
            Ephemeris::Body m_center;
            std::vector<Ephemeris::Body> m_perturbers;
            double m_rtol, m_atol;
            mutable int m_steps = 0;
        };
    }
}
