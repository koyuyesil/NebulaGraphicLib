#include "Ballistics.h"

#include <algorithm>
#include <cmath>

namespace Nebula::Ballistics
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        void Cross(const double a[3], const double b[3], double o[3])
        {
            o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
        }

        // Dilim yöntemi: o + s d, s ∈ [0, maxS].
        bool Slabs(const double o[3], const double d[3], double maxS, const double c[3], const double h[3], double& s, int& face)
        {
            double tmin = 0.0, tmax = maxS;
            int enter = 0;
            for (int k = 0; k < 3; ++k)
            {
                const double lo = c[k] - h[k], hi = c[k] + h[k];
                if (std::fabs(d[k]) < 1e-300)
                {
                    if (o[k] < lo || o[k] > hi) return false;   // dilime paralel ve dışında
                    continue;
                }
                const double inv = 1.0 / d[k];
                double t1 = (lo - o[k]) * inv, t2 = (hi - o[k]) * inv;
                int f = -(k + 1);                                  // alt yüz (−k)
                if (t1 > t2) { std::swap(t1, t2); f = k + 1; }     // üst yüzden giriş
                if (t1 > tmin) { tmin = t1; enter = f; }
                tmax = std::min(tmax, t2);
                if (tmin > tmax) return false;
            }
            s = tmin;
            face = enter;
            return true;
        }
    }

    bool SegmentBox(const double p0[3], const double p1[3], const double c[3], const double h[3], double& t, int& face)
    {
        const double d[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
        return Slabs(p0, d, 1.0, c, h, t, face);
    }

    bool RayBox(const double o[3], const double d[3], double maxS, const double c[3], const double h[3], double& s, int& face)
    {
        return Slabs(o, d, maxS, c, h, s, face);
    }

    double ClosestOnSegment(const double p0[3], const double p1[3], const double c[3], double& t)
    {
        const double d[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
        const double w[3] = { c[0] - p0[0], c[1] - p0[1], c[2] - p0[2] };
        const double dd = Dot(d, d);
        t = dd > 0.0 ? std::clamp(Dot(w, d) / dd, 0.0, 1.0) : 0.0;
        const double q[3] = { p0[0] + t * d[0] - c[0], p0[1] + t * d[1] - c[1], p0[2] + t * d[2] - c[2] };
        return std::sqrt(Dot(q, q));
    }

    double BeamRadius(double w0, double wavelength, double m2, double z)
    {
        const double zr = Pi * w0 * w0 / (std::max(m2, 1.0) * wavelength);
        return w0 * std::sqrt(1.0 + (z / zr) * (z / zr));
    }

    double ApertureFraction(double a, double w)
    {
        if (!(w > 0.0)) return 1.0;
        return 1.0 - std::exp(-2.0 * a * a / (w * w));
    }

    void ProportionalNavigation(const double r[3], const double v[3], double gain, double a[3], double& closing)
    {
        const double r2 = Dot(r, r);
        a[0] = a[1] = a[2] = 0.0;
        closing = 0.0;
        if (!(r2 > 0.0)) return;
        const double rl = std::sqrt(r2);
        closing = -Dot(r, v) / rl;
        double omega[3];
        Cross(r, v, omega);
        for (double& x : omega) x /= r2;
        const double u[3] = { r[0] / rl, r[1] / rl, r[2] / rl };
        double ou[3];
        Cross(omega, u, ou);
        for (int k = 0; k < 3; ++k) a[k] = gain * closing * ou[k];
    }
}
