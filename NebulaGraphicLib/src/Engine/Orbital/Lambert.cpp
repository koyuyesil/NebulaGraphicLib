#include "Lambert.h"

#include "Kepler.h"

#include <cmath>

namespace Nebula
{
    namespace Lambert
    {
        namespace
        {
            constexpr double Pi = 3.14159265358979323846;
            double Dot(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        }

        bool Solve(double mu, const double r1[3], const double r2[3], double tof, const double normal[3], double v1[3], double v2[3])
        {
            if (mu <= 0.0 || tof <= 0.0) return false;
            const double n1 = std::sqrt(Dot(r1, r1)), n2 = std::sqrt(Dot(r2, r2));
            if (n1 <= 0.0 || n2 <= 0.0) return false;
            const double c12[3] = { r1[1] * r2[2] - r1[2] * r2[1], r1[2] * r2[0] - r1[0] * r2[2], r1[0] * r2[1] - r1[1] * r2[0] };
            double theta = std::acos(std::fmax(-1.0, std::fmin(1.0, Dot(r1, r2) / (n1 * n2))));
            if (Dot(c12, normal) < 0.0) theta = 2.0 * Pi - theta;
            if (std::fabs(std::sin(theta)) < 1e-4) return false;   // ~180° (ya da 0°/360°): düzlem belirsiz
            // Curtis denk. 5.35
            const double A = std::sin(theta) * std::sqrt(n1 * n2 / (1.0 - std::cos(theta)));
            const double sqrtMu = std::sqrt(mu);
            auto Y = [&](double z) {
                const double C = Kepler::StumpffC(z), S = Kepler::StumpffS(z);
                return n1 + n2 + A * (z * S - 1.0) / std::sqrt(C);
            };
            // F(z) (denk. 5.40); y ≤ 0 bölgesinde tanımsız: kökün altında kabul edilir (A > 0'da y z ile artar).
            auto F = [&](double z, bool& defined) {
                const double y = Y(z);
                defined = y > 0.0;
                if (!defined) return -1.0;
                const double C = Kepler::StumpffC(z), S = Kepler::StumpffS(z);
                return std::pow(y / C, 1.5) * S + A * std::sqrt(y) - sqrtMu * tof;
            };
            // Tek tur: z < 4π². Üst sınır 4π² − 0,05: daha yakında C(z) = (1 − cos √z)/z çift duyarlıkta sıfıra yuvarlanır;
            // F orada zaten çok büyüktür (uçuş süresi tek turun sonuna yaklaşır). Alt sınır: F < 0 olana dek genişlet.
            double hi = 4.0 * Pi * Pi - 0.05, lo = -4.0 * Pi * Pi;
            bool dh = false, dl = false;
            double fhi = F(hi, dh);
            if (!dh || fhi < 0.0) return false;   // bu süre tek turda erişilemez (çok uzun)
            double flo = F(lo, dl);
            for (int i = 0; i < 60 && dl && flo > 0.0; ++i) { lo *= 2.0; flo = F(lo, dl); }
            if (dl && flo > 0.0) return false;
            // İkiye bölme (sabit 200 adım; belirlenimci)
            for (int i = 0; i < 200; ++i)
            {
                const double mid = 0.5 * (lo + hi);
                bool d = false;
                const double fm = F(mid, d);
                if (fm < 0.0) lo = mid; else hi = mid;
                if (hi - lo <= 1e-15 * std::fmax(1.0, std::fabs(mid))) break;
            }
            const double z = 0.5 * (lo + hi);
            const double y = Y(z);
            if (y <= 0.0) return false;
            // Lagrange katsayıları (denk. 5.46)
            const double f = 1.0 - y / n1, g = A * std::sqrt(y / mu), gdot = 1.0 - y / n2;
            if (std::fabs(g) < 1e-12) return false;
            for (int k = 0; k < 3; ++k)
            {
                v1[k] = (r2[k] - f * r1[k]) / g;
                v2[k] = (gdot * r2[k] - r1[k]) / g;
            }
            return true;
        }
    }
}
