#include "OrbitPath.h"

#include <algorithm>
#include <cmath>

namespace Nebula::OrbitPath
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        void Cross(const double a[3], const double b[3], double o[3])
        {
            o[0] = a[1] * b[2] - a[2] * b[1];
            o[1] = a[2] * b[0] - a[0] * b[2];
            o[2] = a[0] * b[1] - a[1] * b[0];
        }
    }

    bool SampleConic(double mu, const double r[3], const double v[3], int segments, double maxRadius, std::vector<Point>& out)
    {
        out.clear();
        if (mu <= 0.0 || segments < 8) return false;
        const double rl = std::sqrt(Dot(r, r));
        double h[3];
        Cross(r, v, h);
        const double hl = std::sqrt(Dot(h, h));
        if (rl <= 0.0 || hl <= 1e-9 * rl * std::sqrt(Dot(v, v)) || hl <= 0.0) return false;   // düz (radyal) yörünge: koni yok
        double vxh[3];
        Cross(v, h, vxh);
        double ev[3];
        for (int k = 0; k < 3; ++k) ev[k] = vxh[k] / mu - r[k] / rl;
        const double e = std::sqrt(Dot(ev, ev));
        const double p = hl * hl / mu;
        double P[3], Q[3], hu[3] = { h[0] / hl, h[1] / hl, h[2] / hl };
        if (e > 1e-10) for (int k = 0; k < 3; ++k) P[k] = ev[k] / e;
        else for (int k = 0; k < 3; ++k) P[k] = r[k] / rl;
        Cross(hu, P, Q);
        const double limit = maxRadius > 0.0 ? maxRadius : HUGE_VAL;
        auto emit = [&](double nu) -> bool {
            const double rad = p / (1.0 + e * std::cos(nu));
            if (!(rad > 0.0) || rad > limit) return false;
            const double c = std::cos(nu) * rad, s = std::sin(nu) * rad;
            out.push_back({ c * P[0] + s * Q[0], c * P[1] + s * Q[1], c * P[2] + s * Q[2] });
            return true;
        };
        if (e < 1.0)
        {
            const double apo = p / (1.0 - e);
            if (apo <= limit)
            {
                for (int i = 0; i <= segments; ++i)
                {
                    const double E = 2.0 * Pi * i / segments;
                    const double cosNu = (std::cos(E) - e) / (1.0 - e * std::cos(E));
                    const double sinNu = std::sqrt(1.0 - e * e) * std::sin(E) / (1.0 - e * std::cos(E));
                    emit(std::atan2(sinNu, cosNu));
                }
                return out.size() >= 2;
            }
        }
        // Açık yol: ν ∈ (−νmax, νmax). Elipste etki alanını aşan kol da böyle kesilir (r(ν) = limit).
        double nuMax = e >= 1.0 ? std::acos(-1.0 / e) - 1e-6 : Pi;
        if (limit < HUGE_VAL && e > 1e-12)
        {
            const double c = (p / limit - 1.0) / e;   // r(ν) = limit → cos ν = (p/limit − 1)/e
            if (c >= -1.0 && c <= 1.0) nuMax = std::min(nuMax, std::acos(c));
        }
        for (int i = 0; i <= segments; ++i)
        {
            const double nu = -nuMax + 2.0 * nuMax * i / segments;
            emit(nu);
        }
        return out.size() >= 2;
    }
}
