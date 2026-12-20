#include "CapsuleContact.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace CapsuleContact
    {
        namespace
        {
            double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
            void Cross(const double a[3], const double b[3], double o[3])
            {
                o[0] = a[1] * b[2] - a[2] * b[1];
                o[1] = a[2] * b[0] - a[0] * b[2];
                o[2] = a[0] * b[1] - a[1] * b[0];
            }
            void Mul(const double m[9], const double v[3], double o[3])
            {
                for (int r = 0; r < 3; ++r) o[r] = m[r * 3] * v[0] + m[r * 3 + 1] * v[1] + m[r * 3 + 2] * v[2];
            }
            // n · ((I⁻¹ (r × n)) × r): dönmenin etkin ters kütleye katkısı.
            double AngularTerm(const Body& b, const double r[3], const double n[3])
            {
                double rn[3], irn[3], c[3];
                Cross(r, n, rn);
                Mul(b.invInertia, rn, irn);
                Cross(irn, r, c);
                return Dot(n, c);
            }
            void PointVelocity(const Body& b, const double r[3], double out[3])
            {
                double wr[3];
                Cross(b.w, r, wr);
                for (int k = 0; k < 3; ++k) out[k] = b.v[k] + wr[k];
            }
            void Apply(Body& b, const double r[3], const double J[3], double sign)
            {
                double rj[3], dw[3];
                for (int k = 0; k < 3; ++k) b.v[k] += sign * J[k] * b.invMass;
                Cross(r, J, rj);
                Mul(b.invInertia, rj, dw);
                for (int k = 0; k < 3; ++k) b.w[k] += sign * dw[k];
            }
        }

        double ClosestSegments(const double p1[3], const double q1[3], const double p2[3], const double q2[3], double& s, double& t,
            double c1[3], double c2[3])
        {
            // Ericson §5.1.9 (ClosestPtSegmentSegment).
            constexpr double Eps = 1e-12;
            double d1[3], d2[3], r[3];
            for (int k = 0; k < 3; ++k) { d1[k] = q1[k] - p1[k]; d2[k] = q2[k] - p2[k]; r[k] = p1[k] - p2[k]; }
            const double a = Dot(d1, d1), e = Dot(d2, d2), f = Dot(d2, r);
            if (a <= Eps && e <= Eps) { s = t = 0.0; }
            else if (a <= Eps) { s = 0.0; t = std::clamp(f / e, 0.0, 1.0); }
            else
            {
                const double c = Dot(d1, r);
                if (e <= Eps) { t = 0.0; s = std::clamp(-c / a, 0.0, 1.0); }
                else
                {
                    const double b = Dot(d1, d2), denom = a * e - b * b;
                    s = denom != 0.0 ? std::clamp((b * f - c * e) / denom, 0.0, 1.0) : 0.0;
                    t = (b * s + f) / e;
                    if (t < 0.0) { t = 0.0; s = std::clamp(-c / a, 0.0, 1.0); }
                    else if (t > 1.0) { t = 1.0; s = std::clamp((b - c) / a, 0.0, 1.0); }
                }
            }
            double d2s = 0.0;
            for (int k = 0; k < 3; ++k)
            {
                c1[k] = p1[k] + d1[k] * s;
                c2[k] = p2[k] + d2[k] * t;
                d2s += (c2[k] - c1[k]) * (c2[k] - c1[k]);
            }
            return d2s;
        }

        Contact Test(const Capsule& a, const Capsule& b)
        {
            Contact c;
            double s, t, c1[3], c2[3];
            const double d2 = ClosestSegments(a.a, a.b, b.a, b.b, s, t, c1, c2);
            const double rs = a.radius + b.radius;
            if (d2 >= rs * rs) return c;
            const double d = std::sqrt(d2);
            c.hit = true;
            c.depth = rs - d;
            if (d > 1e-9)
                for (int k = 0; k < 3; ++k) c.normal[k] = (c2[k] - c1[k]) / d;
            else
            {
                // Eksenler kesişiyor: normal iki eksene dik (yoksa a ekseninin bir dikmesi).
                double da[3], db[3], n[3];
                for (int k = 0; k < 3; ++k) { da[k] = a.b[k] - a.a[k]; db[k] = b.b[k] - b.a[k]; }
                Cross(da, db, n);
                double nl = std::sqrt(Dot(n, n));
                if (nl < 1e-12) { const double ax[3] = { 1, 0, 0 }; Cross(da, ax, n); nl = std::sqrt(Dot(n, n)); }
                if (nl < 1e-12) { n[0] = 0; n[1] = 1; n[2] = 0; nl = 1.0; }
                for (int k = 0; k < 3; ++k) c.normal[k] = n[k] / nl;
            }
            for (int k = 0; k < 3; ++k)
                c.point[k] = 0.5 * ((c1[k] + c.normal[k] * a.radius) + (c2[k] - c.normal[k] * b.radius));
            return c;
        }

        void WorldInverseInertia(const double R[9], const double inertia[3], double out[9])
        {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                {
                    double s = 0.0;
                    for (int k = 0; k < 3; ++k) s += R[i * 3 + k] * (inertia[k] > 0.0 ? 1.0 / inertia[k] : 0.0) * R[j * 3 + k];
                    out[i * 3 + j] = s;
                }
        }

        void WorldInverseInertiaTensor(const double R[9], const double inverseBody[9], double out[9])
        {
            double t[9];
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    t[i * 3 + j] = R[i * 3] * inverseBody[j] + R[i * 3 + 1] * inverseBody[3 + j] + R[i * 3 + 2] * inverseBody[6 + j];
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    out[i * 3 + j] = t[i * 3] * R[j * 3] + t[i * 3 + 1] * R[j * 3 + 1] + t[i * 3 + 2] * R[j * 3 + 2];
        }

        double ResolveImpulse(Body& a, Body& b, const Contact& c, double restitution, double friction)
        {
            double ra[3], rb[3], va[3], vb[3], vr[3];
            for (int k = 0; k < 3; ++k) { ra[k] = c.point[k] - a.x[k]; rb[k] = c.point[k] - b.x[k]; }
            PointVelocity(a, ra, va);
            PointVelocity(b, rb, vb);
            for (int k = 0; k < 3; ++k) vr[k] = vb[k] - va[k];
            const double vn = Dot(vr, c.normal);
            if (vn >= 0.0) return 0.0;   // ayrılıyor
            const double kn = a.invMass + b.invMass + AngularTerm(a, ra, c.normal) + AngularTerm(b, rb, c.normal);
            if (kn <= 0.0) return 0.0;
            const double j = -(1.0 + restitution) * vn / kn;
            double J[3];
            for (int k = 0; k < 3; ++k) J[k] = j * c.normal[k];
            // Sürtünme: teğet bağıl hız yönünde, Coulomb sınırıyla.
            double vt[3];
            for (int k = 0; k < 3; ++k) vt[k] = vr[k] - vn * c.normal[k];
            const double vtl = std::sqrt(Dot(vt, vt));
            if (vtl > 1e-9 && friction > 0.0)
            {
                double tdir[3];
                for (int k = 0; k < 3; ++k) tdir[k] = vt[k] / vtl;
                const double kt = a.invMass + b.invMass + AngularTerm(a, ra, tdir) + AngularTerm(b, rb, tdir);
                const double jt = kt > 0.0 ? std::min(vtl / kt, friction * j) : 0.0;
                for (int k = 0; k < 3; ++k) J[k] -= jt * tdir[k];
            }
            Apply(a, ra, J, -1.0);
            Apply(b, rb, J, 1.0);
            return j;
        }

        void SeparationShift(const Body& a, const Body& b, const Contact& c, double slop, double da[3], double db[3])
        {
            for (int k = 0; k < 3; ++k) da[k] = db[k] = 0.0;
            const double w = a.invMass + b.invMass;
            const double depth = c.depth - slop;
            if (depth <= 0.0 || w <= 0.0) return;
            for (int k = 0; k < 3; ++k)
            {
                da[k] = -c.normal[k] * depth * a.invMass / w;
                db[k] = c.normal[k] * depth * b.invMass / w;
            }
        }
    }
}
