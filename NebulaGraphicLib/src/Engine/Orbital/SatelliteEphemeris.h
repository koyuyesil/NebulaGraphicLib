#pragma once

// Yapay uydunun (ör. ISS) çizelgelenmiş yörüngesi: başlangıç öğelerinden sayısal yayılım + ara değerleme.
//
// Kinematik uydunun konumu her an için jd'nin işlevi olarak istenir (CelestialFrame). Yalnız iki cisim çekimi varken bu
// Kepler çözümüdür; J2 açıkken kapalı çözüm yoktur. Uydu, serbest uçan araçlarla AYNI kuvvet modeliyle (merkez + J2 + Ay +
// Güneş; NBodyPropagator, Dormand–Prince 5(4)) yayılır: iki cisim yan yana bırakılırsa göreli hareketleri gelgitle değil
// model farkıyla bozulmaz.
//  - Düğümler: Interval saniyede bir (r, v, a).
//  - Ara değer: beşinci derece Hermite (uçlarda r, v, a; Hairer, Nørsett & Wanner §II.6). Hata ≤ h⁶ max|r⁽⁶⁾|/46080:
//    400 km yörüngede h = 30 s için ~2·10⁻¹⁰ m.
// Çizelge istenen ana kadar kendiliğinden uzar; belirlenimcidir (düğüm değerleri sorgu sırasından bağımsızdır).

#include "Kepler.h"
#include "NBodyPropagator.h"

#include <vector>

namespace Nebula
{
    namespace Orbital
    {
        class SatelliteEphemeris
        {
        public:
            static constexpr double Interval = 30.0;   // s

            SatelliteEphemeris(Ephemeris::Body parent, const Kepler::Elements& elements, double epochJd);
            bool Matches(Ephemeris::Body parent, const Kepler::Elements& elements, double epochJd) const;
            // Ana cisme göre durum, J2000 ekvatoral eksenler.
            Kepler::State At(double jd);

            // Öğeler + J2 + üçüncü cisimler için ortak çizelge (iş parçacığı başına önbellek).
            static Kepler::State State(Ephemeris::Body parent, const Kepler::Elements& elements, double epochJd, double jd);

        private:
            struct Node { double r[3], v[3], a[3]; };
            Node MakeNode(double jd, const CartesianState& s) const;
            const Node& NodeAt(long long index);

            Ephemeris::Body m_parent;
            Kepler::Elements m_elements;
            double m_epochJd;
            const void* m_kernel;   // çizelgenin hesaplandığı efemeris (Ay ve Güneş konumları)
            NBodyPropagator m_propagator;
            std::vector<Node> m_forward, m_backward;   // [k]: epoch + k·Interval, epoch − k·Interval
        };
    }
}
