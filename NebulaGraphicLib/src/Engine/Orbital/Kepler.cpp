#include "Kepler.h"

#include <cmath>

namespace Nebula
{
    namespace Kepler
    {
        namespace
        {
            constexpr double Pi = 3.14159265358979323846;
            double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        }

        double StumpffC(double z)
        {
            if (z > 1e-6) return (1.0 - std::cos(std::sqrt(z))) / z;
            if (z < -1e-6) return (std::cosh(std::sqrt(-z)) - 1.0) / (-z);
            // Seri: 1/2 − z/24 + z²/720 − z³/40320 (|z| ≤ 1e-6: kesme hatası < 1e-26)
            return 0.5 - z / 24.0 + z * z / 720.0 - z * z * z / 40320.0;
        }

        double StumpffS(double z)
        {
            if (z > 1e-6) { const double s = std::sqrt(z); return (s - std::sin(s)) / (s * s * s); }
            if (z < -1e-6) { const double s = std::sqrt(-z); return (std::sinh(s) - s) / (s * s * s); }
            return 1.0 / 6.0 - z / 120.0 + z * z / 5040.0 - z * z * z / 362880.0;
        }

        bool Propagate(double mu, const State& s0, double dt, State& out)
        {
            const double r0 = std::sqrt(Dot(s0.r, s0.r));
            const double v02 = Dot(s0.v, s0.v);
            if (r0 <= 0.0 || mu <= 0.0) return false;
            const double vr0 = Dot(s0.r, s0.v) / r0;
            const double alpha = 2.0 / r0 - v02 / mu;   // 1/a
            const double sqrtMu = std::sqrt(mu);
            // Eliptik yörüngede süre bir periyoda indirgenir (çözüm periyodiktir; Newton'un başlangıcı iyi kalır).
            if (alpha > 0.0)
            {
                const double period = 2.0 * Pi / (sqrtMu * alpha * std::sqrt(alpha));
                dt = std::fmod(dt, period);
            }
            // Evrensel Kepler denklemi (Curtis denk. 3.46), Newton yinelemesi (Alg. 3.3).
            double chi = sqrtMu * std::fabs(alpha) * dt;
            bool converged = false, hyperbolic = false;
            if (alpha <= 0.0) chi = sqrtMu * dt / r0;   // parabolik: kaba başlangıç
            if (alpha < -1e-15)
            {
                // Hiperbolik başlangıç: hiperbolik Kepler denklemi M = e sinh F − F çözülür (Curtis §3.5, denk. 3.40, 3.44;
                // Newton), χ₀ = √(−a) (F − F₀) (Curtis denk. 3.57: χ = √(−a) ΔF). Kaba başlangıç uzun sürelerde (ör. Ay'dan
                // dönüş hiperbolü, günler) Stumpff işlevlerini taşırır.
                const double a = 1.0 / alpha;   // < 0
                const double h[3] = { s0.r[1] * s0.v[2] - s0.r[2] * s0.v[1], s0.r[2] * s0.v[0] - s0.r[0] * s0.v[2], s0.r[0] * s0.v[1] - s0.r[1] * s0.v[0] };
                const double e = std::sqrt(std::fmax(1.0, 1.0 - Dot(h, h) * alpha / mu));
                // r·v/√μ = e √(−a) sinh F (Curtis denk. 3.43'ün türevi): tabana yakın da duyarlı (acosh'tan farklı)
                const double am = -a, n = std::sqrt(mu / (am * am * am));
                const double F0 = std::asinh(r0 * vr0 / (e * std::sqrt(mu * am)));
                const double M = e * std::sinh(F0) - F0 + n * dt;
                double F = std::asinh(M / e);
                for (int it = 0; it < 60 && !hyperbolic; ++it)
                {
                    const double step = (e * std::sinh(F) - F - M) / (e * std::cosh(F) - 1.0);
                    F -= step;
                    hyperbolic = std::fabs(step) <= 1e-14 * std::fmax(1.0, std::fabs(F));
                }
                chi = std::sqrt(-a) * (F - F0);
            }
            // Evrensel denklem Newton'la inceltilir; uzun hiperbolik yaylarda yuvarlama sınırında salınırsa hiperbolik
            // denklemden bulunan χ (kesin çözüm) kullanılır.
            const double chiHyperbolic = chi;
            for (int it = 0; it < 100 && !converged; ++it)
            {
                const double z = alpha * chi * chi;
                const double C = StumpffC(z), S = StumpffS(z);
                const double F = r0 * vr0 / sqrtMu * chi * chi * C + (1.0 - alpha * r0) * chi * chi * chi * S + r0 * chi - sqrtMu * dt;
                const double dF = r0 * vr0 / sqrtMu * chi * (1.0 - alpha * chi * chi * S) + (1.0 - alpha * r0) * chi * chi * C + r0;
                const double step = F / dF;
                chi -= step;
                if (std::fabs(step) <= 1e-15 * std::fmax(1.0, std::fabs(chi))) { converged = true; break; }
            }
            if (!converged && hyperbolic) { chi = chiHyperbolic; converged = true; }
            if (!converged) return false;
            // Lagrange katsayıları (Curtis denk. 3.69, Alg. 3.4).
            const double z = alpha * chi * chi;
            const double C = StumpffC(z), S = StumpffS(z);
            const double f = 1.0 - chi * chi / r0 * C;
            const double g = dt - chi * chi * chi / sqrtMu * S;
            double r[3];
            for (int k = 0; k < 3; ++k) r[k] = f * s0.r[k] + g * s0.v[k];
            const double rn = std::sqrt(Dot(r, r));
            const double fdot = sqrtMu / (rn * r0) * (alpha * chi * chi * chi * S - chi);
            const double gdot = 1.0 - chi * chi / rn * C;
            for (int k = 0; k < 3; ++k)
            {
                out.r[k] = r[k];
                out.v[k] = fdot * s0.r[k] + gdot * s0.v[k];
            }
            return true;
        }

        void Apsides(double mu, const double r[3], const double v[3], double& periapsis, double& apoapsis, double& eccentricity)
        {
            const double h[3] = { r[1] * v[2] - r[2] * v[1], r[2] * v[0] - r[0] * v[2], r[0] * v[1] - r[1] * v[0] };
            const double h2 = Dot(h, h), rn = std::sqrt(Dot(r, r));
            const double energy = 0.5 * Dot(v, v) - mu / rn;
            eccentricity = std::sqrt(std::fmax(0.0, 1.0 + 2.0 * energy * h2 / (mu * mu)));
            periapsis = h2 / (mu * (1.0 + eccentricity));
            apoapsis = eccentricity < 1.0 ? h2 / (mu * (1.0 - eccentricity)) : HUGE_VAL;
        }

        double EccentricAnomaly(double M, double e)
        {
            double E = e < 0.8 ? M : Pi;
            for (int it = 0; it < 50; ++it)
            {
                const double d = (E - e * std::sin(E) - M) / (1.0 - e * std::cos(E));
                E -= d;
                if (std::fabs(d) < 1e-15) break;
            }
            return E;
        }

        State FromElements(double mu, const Elements& el)
        {
            constexpr double Deg = Pi / 180.0;
            const double e = el.e;
            const double E = EccentricAnomaly(std::fmod(el.meanAnomalyDeg, 360.0) * Deg, e);
            // Yörünge düzleminde (perifokal çerçeve, Curtis §4.6): r = a (cos E − e, √(1−e²) sin E).
            const double b = std::sqrt(1.0 - e * e);
            const double rp[2] = { el.a * (std::cos(E) - e), el.a * b * std::sin(E) };
            const double n = std::sqrt(mu / (el.a * el.a * el.a));
            const double rn = el.a * (1.0 - e * std::cos(E));
            const double vp[2] = { -el.a * n * std::sin(E) * el.a / rn, el.a * n * b * std::cos(E) * el.a / rn };
            // Perifokal → referans: R3(−Ω) R1(−i) R3(−ω) (Curtis denk. 4.49).
            const double cO = std::cos(el.raanDeg * Deg), sO = std::sin(el.raanDeg * Deg);
            const double ci = std::cos(el.inclinationDeg * Deg), si = std::sin(el.inclinationDeg * Deg);
            const double cw = std::cos(el.argPeriapsisDeg * Deg), sw = std::sin(el.argPeriapsisDeg * Deg);
            const double Q[3][2] = {
                { cO * cw - sO * sw * ci, -cO * sw - sO * cw * ci },
                { sO * cw + cO * sw * ci, -sO * sw + cO * cw * ci },
                { sw * si, cw * si } };
            State s;
            for (int k = 0; k < 3; ++k)
            {
                s.r[k] = Q[k][0] * rp[0] + Q[k][1] * rp[1];
                s.v[k] = Q[k][0] * vp[0] + Q[k][1] * vp[1];
            }
            return s;
        }
    }
}
