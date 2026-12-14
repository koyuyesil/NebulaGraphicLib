#include "RelativeMotion.h"

#include <algorithm>
#include <cmath>

namespace Nebula::RelativeMotion
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        double Len(const double a[3]) { return std::sqrt(Dot(a, a)); }
        void Cross(const double a[3], const double b[3], double o[3])
        {
            o[0] = a[1] * b[2] - a[2] * b[1];
            o[1] = a[2] * b[0] - a[0] * b[2];
            o[2] = a[0] * b[1] - a[1] * b[0];
        }
        void Mul(const double m[9], const double v[3], double o[3])
        {
            for (int i = 0; i < 3; ++i) o[i] = m[i * 3] * v[0] + m[i * 3 + 1] * v[1] + m[i * 3 + 2] * v[2];
        }
        bool Invert(const double m[9], double o[9])
        {
            const double det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
            double scale = 0.0;
            for (int i = 0; i < 9; ++i) scale = std::max(scale, std::fabs(m[i]));
            if (!(std::fabs(det) > 1e-12 * scale * scale * scale)) return false;
            const double inv = 1.0 / det;
            o[0] = (m[4] * m[8] - m[5] * m[7]) * inv; o[1] = (m[2] * m[7] - m[1] * m[8]) * inv; o[2] = (m[1] * m[5] - m[2] * m[4]) * inv;
            o[3] = (m[5] * m[6] - m[3] * m[8]) * inv; o[4] = (m[0] * m[8] - m[2] * m[6]) * inv; o[5] = (m[2] * m[3] - m[0] * m[5]) * inv;
            o[6] = (m[3] * m[7] - m[4] * m[6]) * inv; o[7] = (m[1] * m[6] - m[0] * m[7]) * inv; o[8] = (m[0] * m[4] - m[1] * m[3]) * inv;
            return true;
        }
        // Yörünge öğeleri: a, e, yeriberi/yeröte (Curtis Alg. 4.2)
        void Shape(double mu, const double r[3], const double v[3], double& a, double& e, double& rp, double& ra)
        {
            double h[3];
            Cross(r, v, h);
            const double rl = Len(r), v2 = Dot(v, v), hl = Len(h);
            const double energy = v2 / 2.0 - mu / rl;
            a = std::fabs(energy) > 0.0 ? -mu / (2.0 * energy) : HUGE_VAL;
            e = std::sqrt(std::max(0.0, 1.0 + 2.0 * energy * hl * hl / (mu * mu)));
            rp = hl * hl / (mu * (1.0 + e));
            ra = e < 1.0 ? hl * hl / (mu * (1.0 - e)) : HUGE_VAL;
        }
    }

    bool LvlhFrame(const double rT[3], const double vT[3], Frame& out)
    {
        double h[3];
        Cross(rT, vT, h);
        const double rl = Len(rT), hl = Len(h);
        if (rl <= 0.0 || hl <= 0.0) return false;
        double x[3], y[3], z[3];
        for (int k = 0; k < 3; ++k) { x[k] = rT[k] / rl; z[k] = h[k] / hl; }
        Cross(z, x, y);
        for (int k = 0; k < 3; ++k) { out.Q[k] = x[k]; out.Q[3 + k] = y[k]; out.Q[6 + k] = z[k]; }
        out.omega = hl / (rl * rl);
        out.radius = rl;
        return true;
    }

    bool Relative(const double rT[3], const double vT[3], const double rC[3], const double vC[3], State& out)
    {
        Frame f;
        if (!LvlhFrame(rT, vT, f)) return false;
        double h[3];
        Cross(rT, vT, h);
        const double rl2 = Dot(rT, rT);
        const double Om[3] = { h[0] / rl2, h[1] / rl2, h[2] / rl2 };   // Ω = h / r² (denk. 7.13)
        double dr[3], dv[3], wxr[3];
        for (int k = 0; k < 3; ++k) dr[k] = rC[k] - rT[k];
        Cross(Om, dr, wxr);
        for (int k = 0; k < 3; ++k) dv[k] = vC[k] - vT[k] - wxr[k];
        Mul(f.Q, dr, out.r);
        Mul(f.Q, dv, out.v);
        return true;
    }

    void LvlhToInertial(const Frame& f, const double l[3], double o[3])
    {
        for (int k = 0; k < 3; ++k) o[k] = f.Q[k] * l[0] + f.Q[3 + k] * l[1] + f.Q[6 + k] * l[2];
    }

    Stm CwStm(double n, double t)
    {
        // Curtis denk. 7.53 (x radyal, y gidiş, z normal)
        const double nt = n * t, s = std::sin(nt), c = std::cos(nt);
        Stm m{};
        const double rr[9] = { 4.0 - 3.0 * c, 0, 0, 6.0 * (s - nt), 1, 0, 0, 0, c };
        const double rv[9] = { s / n, 2.0 * (1.0 - c) / n, 0, 2.0 * (c - 1.0) / n, (4.0 * s - 3.0 * nt) / n, 0, 0, 0, s / n };
        const double vr[9] = { 3.0 * n * s, 0, 0, 6.0 * n * (c - 1.0), 0, 0, 0, 0, -n * s };
        const double vv[9] = { c, 2.0 * s, 0, -2.0 * s, 4.0 * c - 3.0, 0, 0, 0, c };
        std::copy(rr, rr + 9, m.rr); std::copy(rv, rv + 9, m.rv); std::copy(vr, vr + 9, m.vr); std::copy(vv, vv + 9, m.vv);
        return m;
    }

    State CwPropagate(double n, const State& s0, double t)
    {
        const Stm m = CwStm(n, t);
        State s;
        double a[3], b[3];
        Mul(m.rr, s0.r, a); Mul(m.rv, s0.v, b);
        for (int k = 0; k < 3; ++k) s.r[k] = a[k] + b[k];
        Mul(m.vr, s0.r, a); Mul(m.vv, s0.v, b);
        for (int k = 0; k < 3; ++k) s.v[k] = a[k] + b[k];
        return s;
    }

    bool CwTwoImpulse(double n, const State& s0, const double rF[3], double t, double v0Plus[3], double vFMinus[3])
    {
        if (!(n > 0.0) || !(t > 0.0)) return false;
        const Stm m = CwStm(n, t);
        double inv[9];
        if (!Invert(m.rv, inv)) return false;
        double a[3], rhs[3];
        Mul(m.rr, s0.r, a);
        for (int k = 0; k < 3; ++k) rhs[k] = rF[k] - a[k];
        Mul(inv, rhs, v0Plus);                      // denk. 7.56
        double b[3];
        Mul(m.vr, s0.r, a); Mul(m.vv, v0Plus, b);
        for (int k = 0; k < 3; ++k) vFMinus[k] = a[k] + b[k];
        return true;
    }

    bool Compare(double mu, const double rT[3], const double vT[3], const double rC[3], const double vC[3], Comparison& out)
    {
        double hT[3], hC[3];
        Cross(rT, vT, hT);
        Cross(rC, vC, hC);
        const double hTl = Len(hT), hCl = Len(hC), rTl = Len(rT), rCl = Len(rC);
        if (hTl <= 0.0 || hCl <= 0.0 || rTl <= 0.0 || rCl <= 0.0 || mu <= 0.0) return false;
        const double cosI = std::clamp(Dot(hT, hC) / (hTl * hCl), -1.0, 1.0);
        out.relativeInclinationDeg = std::acos(cosI) * 180.0 / Pi;

        // Faz açısı: hedefin konumunu takipçinin düzlemine izdüşürüp takipçinin konumundan gidiş yönünde ölçülen açı.
        double zC[3] = { hC[0] / hCl, hC[1] / hCl, hC[2] / hCl }, xC[3] = { rC[0] / rCl, rC[1] / rCl, rC[2] / rCl }, yC[3];
        Cross(zC, xC, yC);
        const double px = Dot(rT, xC), py = Dot(rT, yC);
        out.phaseAngleDeg = std::atan2(py, px) * 180.0 / Pi;

        double aT, eT, rpT, raT, aC, eC, rpC, raC;
        Shape(mu, rT, vT, aT, eT, rpT, raT);
        Shape(mu, rC, vC, aC, eC, rpC, raC);
        out.deltaSemiMajorAxis = aC - aT;
        out.deltaEccentricity = eC - eT;
        out.deltaPeriapsis = rpC - rpT;
        out.deltaApoapsis = (raC == HUGE_VAL || raT == HUGE_VAL) ? 0.0 : raC - raT;
        out.radialOffset = rCl - rTl;
        // Ortalama hareketler ve sinodik süre (Curtis §6.10, denk. 6.41 benzeri faz değişimi)
        if (aT > 0.0 && aC > 0.0 && aT < HUGE_VAL && aC < HUGE_VAL)
        {
            const double nT = std::sqrt(mu / (aT * aT * aT)), nC = std::sqrt(mu / (aC * aC * aC));
            const double dn = nC - nT;                 // faz (hedef ileride) dθ/dt = nT − nC
            out.synodicPeriod = std::fabs(dn) > 0.0 ? 2.0 * Pi / std::fabs(dn) : HUGE_VAL;
            const double phase = out.phaseAngleDeg * Pi / 180.0;
            // faz azalıyorsa (takipçi daha hızlı, dn > 0, hedef ileride) sıfıra varış; değilse bir tur sonra
            if (std::fabs(dn) > 0.0)
            {
                double t = phase / dn;
                if (t < 0.0) t += 2.0 * Pi / std::fabs(dn);
                out.timeToPhaseZero = t;
            }
            else out.timeToPhaseZero = HUGE_VAL;
            // Göreli düğüm: iki düzlemin kesişim doğrusu l = hC × hT; takipçinin l'ye (ya da −l'ye) açısal uzaklığı
            double l[3];
            Cross(hC, hT, l);
            const double ll = Len(l);
            if (ll > 1e-12 * hTl * hCl)
            {
                const double ang = std::atan2(Dot(l, yC), Dot(l, xC));   // takipçiden l'ye, gidiş yönünde
                double toNode = std::fmod(ang + 2.0 * Pi, Pi);           // en yakın düğüm (yükselen ya da alçalan)
                out.timeToNode = toNode / nC;                            // dairesel yaklaşımla (gösterge)
            }
            else out.timeToNode = 0.0;
        }
        out.planeChangeDv = 2.0 * Len(vC) * std::sin(std::acos(cosI) / 2.0);
        return true;
    }
}
