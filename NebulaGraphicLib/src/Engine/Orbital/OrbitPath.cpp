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

    bool AdaptiveConic(double mu, const double r[3], const double v[3], int baseSegments, double maxRadius, const double camera[3],
        double tolerance, std::vector<Point>& out)
    {
        out.clear();
        if (mu <= 0.0 || baseSegments < 8 || !(tolerance > 0.0)) return false;
        const double rl = std::sqrt(Dot(r, r));
        double h[3];
        Cross(r, v, h);
        const double hl = std::sqrt(Dot(h, h));
        if (rl <= 0.0 || hl <= 1e-9 * rl * std::sqrt(Dot(v, v)) || hl <= 0.0) return false;
        const double hu[3] = { h[0] / hl, h[1] / hl, h[2] / hl };
        double vxh[3], ev[3];
        Cross(v, h, vxh);
        for (int k = 0; k < 3; ++k) ev[k] = vxh[k] / mu - r[k] / rl;
        const double e = std::sqrt(Dot(ev, ev));
        const double p = hl * hl / mu;
        // Referans yön: düzleme en az eğik sahne ekseninin düzleme izdüşümü.
        int axis = 0;
        for (int k = 1; k < 3; ++k) if (std::fabs(hu[k]) < std::fabs(hu[axis])) axis = k;
        double ref[3] = { 0, 0, 0 };
        ref[axis] = 1.0;
        const double along = hu[axis];
        for (int k = 0; k < 3; ++k) ref[k] -= along * hu[k];
        const double refl = std::sqrt(Dot(ref, ref));
        for (double& x : ref) x /= refl;
        double q[3];
        Cross(hu, ref, q);
        const double limit = maxRadius > 0.0 ? maxRadius : HUGE_VAL;
        auto at = [&](double t, Point& o) -> bool {
            const double u[3] = { std::cos(t) * ref[0] + std::sin(t) * q[0], std::cos(t) * ref[1] + std::sin(t) * q[1],
                std::cos(t) * ref[2] + std::sin(t) * q[2] };
            const double den = 1.0 + Dot(ev, u);
            if (!(den > 0.0)) return false;
            const double rad = p / den;
            o = { rad * u[0], rad * u[1], rad * u[2] };
            return rad <= limit * (1.0 + 1e-12);
        };
        // Aralık: kapalı elips tam tur; aksi hâlde yerberi açısı θp çevresinde ±νmax.
        double t0 = 0.0, t1 = 2.0 * Pi;
        const bool closed = e < 1.0 && p / (1.0 - e) <= limit;
        if (!closed)
        {
            double nuMax = e >= 1.0 ? std::acos(-1.0 / e) - 1e-6 : Pi;
            if (limit < HUGE_VAL && e > 1e-12)
            {
                const double c = (p / limit - 1.0) / e;
                if (c >= -1.0 && c <= 1.0) nuMax = std::min(nuMax, std::acos(c));
                else if (c > 1.0) return false;   // bütün yol sınırın dışında
            }
            const double tp = e > 1e-12 ? std::atan2(Dot(ev, q), Dot(ev, ref)) : 0.0;
            t0 = tp - nuMax;
            t1 = tp + nuMax;
        }
        const double base = 2.0 * Pi / baseSegments;
        auto sagTooLarge = [&](const Point& a, const Point& b, const Point& m) {
            const double mid[3] = { 0.5 * (a.x + b.x), 0.5 * (a.y + b.y), 0.5 * (a.z + b.z) };
            const double sag = std::sqrt((m.x - mid[0]) * (m.x - mid[0]) + (m.y - mid[1]) * (m.y - mid[1]) + (m.z - mid[2]) * (m.z - mid[2]));
            // Kirişin kameraya en yakın noktası
            const double s[3] = { b.x - a.x, b.y - a.y, b.z - a.z }, c[3] = { camera[0] - a.x, camera[1] - a.y, camera[2] - a.z };
            const double sl = Dot(s, s);
            const double u = sl > 0.0 ? std::clamp(Dot(c, s) / sl, 0.0, 1.0) : 0.0;
            const double d[3] = { c[0] - u * s[0], c[1] - u * s[1], c[2] - u * s[2] };
            return sag > tolerance * std::sqrt(Dot(d, d));
        };
        // Yinelemeli bölme (yığınla; derinlik sınırı: taban parçasının 2⁻²⁴'ü).
        struct Piece { double a, b; Point pa, pb; int depth; };
        std::vector<Piece> stack;
        Point first{};
        if (!at(t0, first)) return false;
        out.push_back(first);
        for (double k = std::floor(t0 / base); k * base < t1 - 1e-15; k += 1.0)
        {
            const double a = std::max(t0, k * base), b = std::min(t1, (k + 1.0) * base);
            if (b <= a) continue;
            Point pa = out.back(), pb{};
            if (!at(b, pb)) break;
            stack.push_back({ a, b, pa, pb, 0 });
            while (!stack.empty())
            {
                Piece s = stack.back();
                stack.pop_back();
                const double m = 0.5 * (s.a + s.b);
                Point pm{};
                if (s.depth < 24 && at(m, pm) && sagTooLarge(s.pa, s.pb, pm))
                {
                    stack.push_back({ m, s.b, pm, s.pb, s.depth + 1 });   // sonra işlenir (sağ yarı)
                    stack.push_back({ s.a, m, s.pa, pm, s.depth + 1 });   // önce (sol yarı)
                    continue;
                }
                out.push_back(s.pb);
            }
        }
        return out.size() >= 2;
    }
}
