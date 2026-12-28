#pragma once

// Kurtarma planı: aracın şimdiki durumundan, kalan yakıtla (kalan Δv) yapılabilecek tek yanmalı yollar. Tüketim malzemesi (oksijen,
// yemek) hesaba katılmaz.
//
//  - Yakın geçişle dönüş: cismin (Ay) yanından verilen uzaklıktan geçip merkeze giriş koridoruyla dönüş (SolveFlybyReturn; N-cisim).
//  - Doğrudan dönüş: yerberisi giriş koridorunda olan yola geçiş. Yörünge düzleminde istenen yerberi r_p için enerji ve açısal momentum
//    korunumundan v_t² (r²/r_p² − 1) = v_r² + 2 μ (1/r_p − 1/r) (Curtis §2.5–2.6); v_r üzerinde |Δv| en küçüklenir, sonra yatay bileşen
//    N-cisim yayılımıyla düzeltilir (kesen yöntemi, Press ve ark. §9.2). Yakın cisme çarpan yol kabul edilmez. Hedef geçiş irtifası aranmaz.
//  - Başka gezegen: Hohmann geçişinin kaçış hızı fazlası v∞ için gereken en az Δv, √(v∞² + 2 μ/r) − v (yamalı konik; Curtis §8.3,
//    Bate–Mueller–White §8.3). Alt sınırdır (yön ve gezegenin yeri uygun sayılır): kalan Δv bundan azsa gidilemez.

#include "NBodyPropagator.h"

#include <vector>

namespace Nebula
{
    namespace Orbital
    {
        struct RescueOption
        {
            enum class Kind { FlybyReturn, DirectReturn, Planet };
            Kind kind = Kind::FlybyReturn;
            Ephemeris::Body body = Ephemeris::Body::Moon;   // yanından geçilen ya da gidilecek cisim
            bool solved = false;          // N-cisim çözümü var (gezegende her zaman false: yalnız alt sınır)
            bool feasible = false;        // çözüldü ve kalan Δv yetiyor
            double requiredDv = 0.0;      // m/s
            double dv[3] = { 0, 0, 0 };   // eylemsiz, m/s
            double jdImpulse = 0.0;
            double closestAltitude = 0.0; // m: yakın geçişte cismin yüzeyinden
            double returnPeriapsis = 0.0; // m, merkeze
            double jdReturn = 0.0;        // merkeze varış (yaklaşık)
        };

        struct RescueRequest
        {
            Ephemeris::Body center = Ephemeris::Body::Earth;
            Ephemeris::Body flyby = Ephemeris::Body::Moon;
            double centerGm = 0.0;
            double availableDv = 0.0;          // m/s
            double delay = 1800.0;             // s: yanmaya hazırlık (yönelim, hesap)
            double closestAltitude = 6544e3;   // m
            double returnPeriapsis = 6424e3;   // m, merkeze: giriş koridoru (Dünya'da yüzeyden ~46 km)
        };

        // Üç tür seçenek, istenen sırada: yakın geçişle dönüş, doğrudan dönüş, Venüs, Mars (merkez Dünya ise).
        std::vector<RescueOption> PlanRescue(const NBodyPropagator& propagator, double jd, const CartesianState& now, const RescueRequest& request);
        RescueOption SolveDirectReturn(const NBodyPropagator& propagator, double jd, const CartesianState& state, double gm, double periapsis,
            Ephemeris::Body center, Ephemeris::Body avoid);
        // Merkezin yanındaki (r, hız v) araçtan gezegene Hohmann geçişinin gerektirdiği en az Δv (m/s).
        double PlanetTransferLowerBound(Ephemeris::Body center, Ephemeris::Body planet, double jd, const CartesianState& state, double gm);
    }
}
