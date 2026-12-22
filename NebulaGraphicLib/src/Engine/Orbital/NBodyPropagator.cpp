#include "NBodyPropagator.h"

#include "../Physics/Oblateness.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace Orbital
    {
        namespace
        {
            constexpr double Day = 86400.0;

            // Dormand–Prince 5(4) katsayıları (Hairer, Nørsett & Wanner, Tablo II.5.2).
            constexpr double C2 = 1.0 / 5.0, C3 = 3.0 / 10.0, C4 = 4.0 / 5.0, C5 = 8.0 / 9.0;
            constexpr double A21 = 1.0 / 5.0;
            constexpr double A31 = 3.0 / 40.0, A32 = 9.0 / 40.0;
            constexpr double A41 = 44.0 / 45.0, A42 = -56.0 / 15.0, A43 = 32.0 / 9.0;
            constexpr double A51 = 19372.0 / 6561.0, A52 = -25360.0 / 2187.0, A53 = 64448.0 / 6561.0, A54 = -212.0 / 729.0;
            constexpr double A61 = 9017.0 / 3168.0, A62 = -355.0 / 33.0, A63 = 46732.0 / 5247.0, A64 = 49.0 / 176.0, A65 = -5103.0 / 18656.0;
            constexpr double B1 = 35.0 / 384.0, B3 = 500.0 / 1113.0, B4 = 125.0 / 192.0, B5 = -2187.0 / 6784.0, B6 = 11.0 / 84.0;
            // Hata katsayıları: 5. mertebe − 4. mertebe (E_i = b_i − b̂_i)
            constexpr double E1 = 71.0 / 57600.0, E3 = -71.0 / 16695.0, E4 = 71.0 / 1920.0, E5 = -17253.0 / 339200.0, E6 = 22.0 / 525.0,
                             E7 = -1.0 / 40.0;

            double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        }

        NBodyPropagator::NBodyPropagator(Ephemeris::Body center, std::vector<Ephemeris::Body> perturbers, double relativeTolerance,
            double absoluteTolerance)
            : m_center(center), m_perturbers(std::move(perturbers)), m_rtol(relativeTolerance), m_atol(absoluteTolerance)
        {
            for (int b = 0; b < static_cast<int>(Ephemeris::Body::Count); ++b) m_gm[b] = Ephemeris::Info(static_cast<Ephemeris::Body>(b)).gm;
        }

        void NBodyPropagator::Acceleration(double jd, const double r[3], double a[3]) const
        {
            const double muC = m_gm[static_cast<int>(m_center)];
            // J2 terimi: rel cisme göre konum (J2000 ekvatoral); kutup IAU dönme modelinden.
            const auto oblate = [&](Ephemeris::Body b, const double rel[3], double sign) {
                const Ephemeris::BodyInfo& info = Ephemeris::Info(b);
                if (!m_oblateness || info.j2 == 0.0) return;
                constexpr double Deg = 3.14159265358979323846 / 180.0;
                const double ra = info.poleRa * Deg, dec = info.poleDec * Deg;
                const double pole[3] = { std::cos(dec) * std::cos(ra), std::cos(dec) * std::sin(ra), std::sin(dec) };
                double j[3];
                OblatenessAcceleration(m_gm[static_cast<int>(b)], info.j2, info.j2Radius, pole, rel, j);
                for (int k = 0; k < 3; ++k) a[k] += sign * j[k];
            };
            const double r2 = Dot(r, r), rl = std::sqrt(r2);
            for (int k = 0; k < 3; ++k) a[k] = -muC * r[k] / (r2 * rl);
            oblate(m_center, r, 1.0);
            for (Ephemeris::Body b : m_perturbers)
            {
                double s[3];
                Ephemeris::Centric(m_center, b, jd, s);
                const double mu = m_gm[static_cast<int>(b)];
                const double d[3] = { s[0] - r[0], s[1] - r[1], s[2] - r[2] };
                const double dl = std::sqrt(Dot(d, d)), sl = std::sqrt(Dot(s, s));
                for (int k = 0; k < 3; ++k) a[k] += mu * (d[k] / (dl * dl * dl) - s[k] / (sl * sl * sl));
                const double fromBody[3] = { -d[0], -d[1], -d[2] }, centerFromBody[3] = { -s[0], -s[1], -s[2] };
                oblate(b, fromBody, 1.0);
                oblate(b, centerFromBody, -1.0);   // merkezin aynı cisme düşüşü (dolaylı terim)
            }
        }

        void NBodyPropagator::Derivative(double jd, const double y[6], double dy[6]) const
        {
            dy[0] = y[3]; dy[1] = y[4]; dy[2] = y[5];
            Acceleration(jd, y, dy + 3);
        }

        void NBodyPropagator::BodyState(Ephemeris::Body body, double jd, CartesianState& out) const
        {
            constexpr double Delta = 30.0;
            double a[3], b[3];
            Ephemeris::Centric(m_center, body, jd, out.r);
            Ephemeris::Centric(m_center, body, jd - Delta / Day, a);
            Ephemeris::Centric(m_center, body, jd + Delta / Day, b);
            for (int k = 0; k < 3; ++k) out.v[k] = (b[k] - a[k]) / (2.0 * Delta);
        }

        bool NBodyPropagator::Propagate(double jd0, CartesianState& s, double jd1,
            const std::function<bool(double, const CartesianState&)>& onStep) const
        {
            if (!onStep) return PropagateSeconds(jd0, s, (jd1 - jd0) * Day);
            return PropagateSeconds(jd0, s, (jd1 - jd0) * Day, [&](double t, const CartesianState& c) { return onStep(jd0 + t / Day, c); });
        }

        bool NBodyPropagator::PropagateSeconds(double jd0, CartesianState& s, double seconds,
            const std::function<bool(double, const CartesianState&)>& onStep) const
        {
            const double span = seconds;
            if (span == 0.0) return true;
            const double dir = span > 0.0 ? 1.0 : -1.0;
            double y[6] = { s.r[0], s.r[1], s.r[2], s.v[0], s.v[1], s.v[2] };
            double t = 0.0;
            double h = dir * std::min(std::fabs(span), 60.0);
            double k1[6], k2[6], k3[6], k4[6], k5[6], k6[6], k7[6], yt[6], yn[6];
            Derivative(jd0, y, k1);
            int guard = 0;
            while (dir * (span - t) > 1e-9)
            {
                if (++guard > 5000000) return false;
                if (dir * (t + h - span) > 0.0) h = span - t;
                auto at = [&](double c) { return jd0 + (t + c * h) / Day; };
                for (int i = 0; i < 6; ++i) yt[i] = y[i] + h * A21 * k1[i];
                Derivative(at(C2), yt, k2);
                for (int i = 0; i < 6; ++i) yt[i] = y[i] + h * (A31 * k1[i] + A32 * k2[i]);
                Derivative(at(C3), yt, k3);
                for (int i = 0; i < 6; ++i) yt[i] = y[i] + h * (A41 * k1[i] + A42 * k2[i] + A43 * k3[i]);
                Derivative(at(C4), yt, k4);
                for (int i = 0; i < 6; ++i) yt[i] = y[i] + h * (A51 * k1[i] + A52 * k2[i] + A53 * k3[i] + A54 * k4[i]);
                Derivative(at(C5), yt, k5);
                for (int i = 0; i < 6; ++i) yt[i] = y[i] + h * (A61 * k1[i] + A62 * k2[i] + A63 * k3[i] + A64 * k4[i] + A65 * k5[i]);
                Derivative(at(1.0), yt, k6);
                for (int i = 0; i < 6; ++i) yn[i] = y[i] + h * (B1 * k1[i] + B3 * k3[i] + B4 * k4[i] + B5 * k5[i] + B6 * k6[i]);
                Derivative(at(1.0), yn, k7);
                // Hata normu (Hairer Denk. 4.11): RMS of e_i / sc_i
                double err = 0.0;
                for (int i = 0; i < 6; ++i)
                {
                    const double e = h * (E1 * k1[i] + E3 * k3[i] + E4 * k4[i] + E5 * k5[i] + E6 * k6[i] + E7 * k7[i]);
                    // Konum (m) ve hız (m/s) ayrı mutlak ölçeklerle: hızda atol/1000 s.
                    const double atol = i < 3 ? m_atol : m_atol * 1e-3;
                    const double sc = atol + m_rtol * std::max(std::fabs(y[i]), std::fabs(yn[i]));
                    err += (e / sc) * (e / sc);
                }
                err = std::sqrt(err / 6.0);
                // Adım denetimi (Hairer Denk. 4.13): fac = 0,9·err^(−1/5), [0,2; 5] aralığında
                const double fac = std::clamp(0.9 * std::pow(std::max(err, 1e-12), -0.2), 0.2, 5.0);
                if (err <= 1.0)
                {
                    t += h;
                    std::copy(yn, yn + 6, y);
                    std::copy(k7, k7 + 6, k1);   // FSAL
                    ++m_steps;
                    if (onStep)
                    {
                        CartesianState c;
                        std::copy(y, y + 3, c.r);
                        std::copy(y + 3, y + 6, c.v);
                        if (!onStep(t, c)) { s = c; return true; }
                    }
                    h *= fac;
                }
                else h *= std::max(0.2, fac);
            }
            std::copy(y, y + 3, s.r);
            std::copy(y + 3, y + 6, s.v);
            return true;
        }

        Approach NBodyPropagator::ClosestApproach(double jd0, const CartesianState& s0, double jd1, Ephemeris::Body body) const
        {
            Approach result;
            auto radialRate = [&](double jd, const CartesianState& c, CartesianState* rel) {
                CartesianState b;
                BodyState(body, jd, b);
                CartesianState d;
                for (int k = 0; k < 3; ++k) { d.r[k] = c.r[k] - b.r[k]; d.v[k] = c.v[k] - b.v[k]; }
                if (rel) *rel = d;
                return Dot(d.r, d.v);
            };
            double prevJd = jd0;
            CartesianState prev = s0, s = s0;
            double prevRate = radialRate(jd0, s0, nullptr);
            double hitJd = 0.0;
            CartesianState hitStart;
            bool hit = false;
            Propagate(jd0, s, jd1, [&](double jd, const CartesianState& c) {
                const double rate = radialRate(jd, c, nullptr);
                if (prevRate < 0.0 && rate >= 0.0)
                {
                    hit = true;
                    hitJd = prevJd;
                    hitStart = prev;
                    return false;
                }
                prevRate = rate;
                prevJd = jd;
                prev = c;
                return true;
            });
            if (!hit) return result;
            // İkiye bölme: [hitJd, hitJd + adım] içinde r·v = 0
            double lo = 0.0, hi = 0.0;
            {
                CartesianState probe = hitStart;
                // Adım uzunluğunu bilmiyoruz: 1 s'den başlayıp ikiye katlayarak işaret değişimini kuşat.
                double dt = 1.0;
                for (;;)
                {
                    CartesianState p = hitStart;
                    Propagate(hitJd, p, hitJd + dt / Day);
                    if (radialRate(hitJd + dt / Day, p, nullptr) >= 0.0) { hi = dt; break; }
                    lo = dt;
                    dt *= 2.0;
                    if (dt > 30.0 * Day) return result;
                }
                (void)probe;
            }
            for (int i = 0; i < 60 && hi - lo > 1e-3; ++i)
            {
                const double mid = 0.5 * (lo + hi);
                CartesianState p = hitStart;
                Propagate(hitJd, p, hitJd + mid / Day);
                if (radialRate(hitJd + mid / Day, p, nullptr) >= 0.0) hi = mid;
                else lo = mid;
            }
            CartesianState p = hitStart;
            const double jd = hitJd + 0.5 * (lo + hi) / Day;
            Propagate(hitJd, p, jd);
            result.found = true;
            result.jd = jd;
            result.state = p;
            radialRate(jd, p, &result.relative);
            result.distance = std::sqrt(Dot(result.relative.r, result.relative.r));
            return result;
        }
    }
}
