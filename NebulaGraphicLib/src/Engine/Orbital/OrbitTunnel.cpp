#include "OrbitTunnel.h"

#include <algorithm>
#include <cmath>

namespace Nebula::OrbitTunnel
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        void Cross(const double a[3], const double b[3], double o[3])
        {
            o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
        }
        double Len(const double a[3]) { return std::sqrt(Dot(a, a)); }
        void Point(const Tunnel& t, double E, double p[3], double d1[3], double d2[3])
        {
            const double c = std::cos(E), s = std::sin(E);
            for (int k = 0; k < 3; ++k)
            {
                p[k] = t.a * (c - t.e) * t.P[k] + t.b * s * t.Q[k];
                d1[k] = -t.a * s * t.P[k] + t.b * c * t.Q[k];
                d2[k] = -t.a * c * t.P[k] - t.b * s * t.Q[k];
            }
        }
        // Yay adımı: Δs = √(8 ε d ρ), ρ eğrilik yarıçapı |r′|³/|r′ × r″|.
        double StepE(const Tunnel& t, double E, const double camera[3], double tolerance, double minStep)
        {
            double p[3], d1[3], d2[3], x[3];
            Point(t, E, p, d1, d2);
            Cross(d1, d2, x);
            const double speed = Len(d1);
            double rho = speed * speed * speed / std::max(Len(x), 1e-300);
            // Sehim s²/(8ρ) ≤ ε·d olmalı; d parçanın kameraya en yakın uzaklığıdır (parça kameraya doğru gidiyorsa başlangıç
            // uzaklığından küçüktür). Sabit nokta yinelemesi: adım → kirişin kameraya en yakın uzaklığı → adım (azalan dizi).
            const double rel[3] = { p[0] - camera[0], p[1] - camera[1], p[2] - camera[2] };
            double d = Len(rel), dE = 2.0 * Pi / 64.0;
            for (int it = 0; it < 6; ++it)
            {
                const double ds = std::max(minStep, std::sqrt(8.0 * tolerance * d * rho));
                dE = std::min(ds / speed, 2.0 * Pi / 64.0);
                double q[3], e1[3], e2[3], y[3];
                Point(t, E + dE, q, e1, e2);
                Cross(e1, e2, y);
                const double rhoEnd = Len(e1) * Len(e1) * Len(e1) / std::max(Len(y), 1e-300);
                double seg[3], toCam[3];
                for (int k = 0; k < 3; ++k) { seg[k] = q[k] - p[k]; toCam[k] = camera[k] - p[k]; }
                const double sl = Dot(seg, seg);
                const double u = sl > 0.0 ? std::clamp(Dot(toCam, seg) / sl, 0.0, 1.0) : 0.0;
                double c[3];
                for (int k = 0; k < 3; ++k) c[k] = p[k] + u * seg[k] - camera[k];
                const double dNew = Len(c);
                if (dNew >= 0.999 * d && rhoEnd >= 0.999 * rho) break;
                d = std::min(d, dNew);
                rho = std::min(rho, rhoEnd);
            }
            return dE;
        }
    }

    bool Build(double mu, const double r[3], const double v[3], double epoch, double halfWidth, Tunnel& out)
    {
        out = Tunnel{};
        double h[3];
        Cross(r, v, h);
        const double hl = Len(h), rl = Len(r);
        if (mu <= 0.0 || hl <= 0.0 || rl <= 0.0) return false;
        double vxh[3];
        Cross(v, h, vxh);
        double e[3];
        for (int k = 0; k < 3; ++k) e[k] = vxh[k] / mu - r[k] / rl;
        const double el = Len(e);
        const double energy = 0.5 * Dot(v, v) - mu / rl;
        if (el >= 1.0 || energy >= 0.0) return false;
        out.a = -mu / (2.0 * energy);
        out.e = el;
        out.b = out.a * std::sqrt(1.0 - el * el);
        for (int k = 0; k < 3; ++k) out.W[k] = h[k] / hl;
        if (el > 1e-12) for (int k = 0; k < 3; ++k) out.P[k] = e[k] / el;
        else for (int k = 0; k < 3; ++k) out.P[k] = r[k] / rl;   // daire: yerberi tanımsız, başlangıç noktası
        Cross(out.W, out.P, out.Q);
        out.mu = mu;
        out.epoch = epoch;
        out.period = 2.0 * Pi * std::sqrt(out.a * out.a * out.a / mu);
        out.halfWidth = halfWidth;
        out.valid = true;
        return true;
    }

    void Frame(const Tunnel& t, double E, double position[3], double tangent[3], double outward[3])
    {
        double d1[3], d2[3];
        Point(t, E, position, d1, d2);
        const double l = Len(d1);
        for (int k = 0; k < 3; ++k) tangent[k] = d1[k] / l;
        Cross(tangent, t.W, outward);
    }

    Offset Project(const Tunnel& t, const double q[3])
    {
        Offset o;
        if (!t.valid) return o;
        // Başlangıç: düzlemdeki kutup açısı θ → E (tan(E/2) = √((1−e)/(1+e)) tan(θ/2)).
        const double x = Dot(q, t.P), y = Dot(q, t.Q);
        const double theta = std::atan2(y, x);
        double E = 2.0 * std::atan(std::sqrt((1.0 - t.e) / (1.0 + t.e)) * std::tan(0.5 * theta));
        for (int i = 0; i < 30; ++i)
        {
            double p[3], d1[3], d2[3];
            Point(t, E, p, d1, d2);
            const double r[3] = { p[0] - q[0], p[1] - q[1], p[2] - q[2] };
            const double f = Dot(r, d1);
            const double fp = Dot(d1, d1) + Dot(r, d2);
            if (fp <= 0.0) break;
            const double step = f / fp;
            E -= step;
            if (std::fabs(step) < 1e-15) break;
        }
        double p[3], tan[3], n[3];
        Frame(t, E, p, tan, n);
        const double d[3] = { q[0] - p[0], q[1] - p[1], q[2] - p[2] };
        o.E = E;
        o.u = Dot(d, n);
        o.v = Dot(d, t.W);
        o.distance = std::sqrt(o.u * o.u + o.v * o.v);
        o.valid = true;
        return o;
    }

    void AdaptivePolyline(const Tunnel& t, double startE, const double camera[3], double tolerance, std::vector<double>& points)
    {
        points.clear();
        if (!t.valid) return;
        double E = startE;
        const double end = startE + 2.0 * Pi;
        for (int guard = 0; guard < 200000; ++guard)
        {
            double p[3], d1[3], d2[3];
            Point(t, E, p, d1, d2);
            points.insert(points.end(), p, p + 3);
            if (E >= end) break;
            E = std::min(end, E + StepE(t, E, camera, tolerance, 0.05));
        }
    }

    void Geometry(const Tunnel& t, const Settings& s, const double camera[3], std::vector<double>& beams, std::vector<double>& marks)
    {
        beams.clear();
        marks.clear();
        if (!t.valid) return;
        const double w = t.halfWidth;
        const double corners[4][2] = { { w, w }, { -w, w }, { -w, -w }, { w, -w } };
        // Işınlar: dört köşe çizgisi, kameraya uyarlanmış adımla (köşe, eksenden w uzakta: aynı adım yeterince sıktır).
        {
            const double startE = 0.0;
            double prev[4][3] = {};
            bool havePrev = false;
            double E = startE;
            const double end = startE + 2.0 * Pi;
            for (int guard = 0; guard < 200000; ++guard)
            {
                double p[3], tan[3], n[3];
                Frame(t, E, p, tan, n);
                for (int c = 0; c < 4; ++c)
                {
                    double q[3];
                    for (int k = 0; k < 3; ++k) q[k] = p[k] + corners[c][0] * n[k] + corners[c][1] * t.W[k];
                    if (havePrev) { beams.insert(beams.end(), prev[c], prev[c] + 3); beams.insert(beams.end(), q, q + 3); }
                    for (int k = 0; k < 3; ++k) prev[c][k] = q[k];
                }
                havePrev = true;
                if (E >= end) break;
                E = std::min(end, E + StepE(t, E, camera, s.screenTolerance, 0.05));
            }
        }
        // Kesitler: aralık Δ = max(minSection, sectionAngle·d), 2'nin kuvveti basamağına yuvarlanır; E katlarına oturur.
        {
            const double meanSpeed = 0.5 * (t.a + t.b);          // |r′(E)| ortalaması mertebesinde (m/rad)
            const double base = s.minSection / meanSpeed;        // rad: en sık kesitin E aralığı
            const double arm = s.arm * 2.0 * w;
            double E = 0.0;
            for (int guard = 0; guard < 200000 && E < 2.0 * Pi; ++guard)
            {
                double p[3], tan[3], n[3];
                Frame(t, E, p, tan, n);
                const double rel[3] = { p[0] - camera[0], p[1] - camera[1], p[2] - camera[2] };
                const double want = std::max(s.minSection, s.sectionAngle * Len(rel)) / meanSpeed;
                double step = base;
                while (step * 2.0 <= want && step < Pi / 8.0) step *= 2.0;
                // Kesit: dört köşede iki kollu L (kollar kesit kenarları boyunca, köşeden içe).
                for (int c = 0; c < 4; ++c)
                {
                    double q[3], a1[3], a2[3];
                    for (int k = 0; k < 3; ++k)
                    {
                        q[k] = p[k] + corners[c][0] * n[k] + corners[c][1] * t.W[k];
                        a1[k] = q[k] - (corners[c][0] > 0 ? 1.0 : -1.0) * arm * n[k];
                        a2[k] = q[k] - (corners[c][1] > 0 ? 1.0 : -1.0) * arm * t.W[k];
                    }
                    marks.insert(marks.end(), q, q + 3); marks.insert(marks.end(), a1, a1 + 3);
                    marks.insert(marks.end(), q, q + 3); marks.insert(marks.end(), a2, a2 + 3);
                }
                E = (std::floor(E / step + 1e-9) + 1.0) * step;
            }
        }
    }
}
