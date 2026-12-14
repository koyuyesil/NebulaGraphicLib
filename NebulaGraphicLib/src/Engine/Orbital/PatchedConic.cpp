#include "PatchedConic.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace PatchedConic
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

            // Hız yönünde itkiyle (Δv = v_h v̂ − v) çıkan hiperbolün çıkış asimptotu ile istenen yön arasındaki açı.
            // İtki noktası hiperbolün tabanı kabul edilir (dairesel park yörüngesinde teğetsel itki): e = 1 + r v∞²/μ,
            // asimptotun gerçek anomalisi θ∞ = arccos(−1/e) (Curtis denk. 2.97), yönü cos θ∞ r̂ + sin θ∞ t̂.
            double AsymptoteAngle(double mu, const Kepler::State& s, double vinf, const double want[3])
            {
                const double r = Len(s.r);
                double rh[3], t[3];
                for (int k = 0; k < 3; ++k) rh[k] = s.r[k] / r;
                const double vr = Dot(s.v, rh);
                for (int k = 0; k < 3; ++k) t[k] = s.v[k] - vr * rh[k];
                const double tl = Len(t);
                if (tl <= 0.0) return Pi;
                for (double& x : t) x /= tl;
                const double e = 1.0 + r * vinf * vinf / mu;
                const double th = std::acos(-1.0 / e);
                double a[3];
                for (int k = 0; k < 3; ++k) a[k] = std::cos(th) * rh[k] + std::sin(th) * t[k];
                return std::acos(std::clamp(Dot(a, want), -1.0, 1.0));
            }
        }

        double HyperbolicDv(double mu, double vinf, double r)
        {
            return std::sqrt(vinf * vinf + 2.0 * mu / r) - std::sqrt(mu / r);
        }

        double AimRadius(double mu, double vinf, double rp)
        {
            return vinf > 0.0 ? rp * std::sqrt(1.0 + 2.0 * mu / (rp * vinf * vinf)) : rp;
        }

        void AimOffset(const double vinf[3], const double normal[3], double aim, double out[3])
        {
            double d[3];
            Cross(vinf, normal, d);
            const double l = Len(d);
            for (int k = 0; k < 3; ++k) out[k] = l > 0.0 ? d[k] / l * aim : 0.0;
        }

        Escape PlanEscape(double mu, const Kepler::State& park, const double vinf[3], double earliest, double window)
        {
            Escape out;
            const double vi = Len(vinf);
            if (vi <= 0.0 || window <= 0.0) return out;
            double want[3];
            for (int k = 0; k < 3; ++k) want[k] = vinf[k] / vi;
            auto angleAt = [&](double t, Kepler::State& s) {
                if (!Kepler::Propagate(mu, park, t, s)) return Pi;
                return AsymptoteAngle(mu, s, vi, want);
            };
            constexpr int Steps = 720;
            const double step = window / Steps;
            double bestT = earliest, best = Pi;
            Kepler::State s;
            for (int i = 0; i <= Steps; ++i)
            {
                const double t = earliest + step * i;
                const double a = angleAt(t, s);
                if (a < best) { best = a; bestT = t; }
            }
            // Altın oran araması [bestT − step, bestT + step] aralığında (açı orada tek tepelidir).
            double lo = std::max(earliest, bestT - step), hi = std::min(earliest + window, bestT + step);
            const double g = 0.5 * (std::sqrt(5.0) - 1.0);
            double x1 = hi - g * (hi - lo), x2 = lo + g * (hi - lo);
            double f1 = angleAt(x1, s), f2 = angleAt(x2, s);
            for (int i = 0; i < 40; ++i)
            {
                if (f1 < f2) { hi = x2; x2 = x1; f2 = f1; x1 = hi - g * (hi - lo); f1 = angleAt(x1, s); }
                else { lo = x1; x1 = x2; f1 = f2; x2 = lo + g * (hi - lo); f2 = angleAt(x2, s); }
            }
            const double t = 0.5 * (lo + hi);
            out.angle = angleAt(t, s);
            if (out.angle > best) { out.angle = angleAt(bestT, s); out.time = bestT; }
            else out.time = t;
            Kepler::State at;
            if (!Kepler::Propagate(mu, park, out.time, at)) return out;
            const double r = Len(at.r), v = Len(at.v);
            const double vh = std::sqrt(vi * vi + 2.0 * mu / r);
            for (int k = 0; k < 3; ++k) out.dv[k] = (vh / v - 1.0) * at.v[k];
            out.before = at;
            out.valid = true;
            return out;
        }

        bool NextPeriapsis(double mu, const Kepler::State& s, double& seconds, Kepler::State& at)
        {
            const double r = Len(s.r);
            double h[3], vxh[3], ev[3];
            Cross(s.r, s.v, h);
            Cross(s.v, h, vxh);
            for (int k = 0; k < 3; ++k) ev[k] = vxh[k] / mu - s.r[k] / r;
            const double e = Len(ev);
            const double energy = 0.5 * Dot(s.v, s.v) - mu / r;
            if (Len(h) <= 0.0) return false;
            // Gerçek anomali ν: cos ν = e·r/(e r), işareti r·v'den (dışa giderken 0 < ν < π).
            double nu = 0.0;
            if (e > 1e-10) nu = std::acos(std::clamp(Dot(ev, s.r) / (e * r), -1.0, 1.0));
            if (Dot(s.r, s.v) < 0.0) nu = 2.0 * Pi - nu;
            if (e < 1.0 && energy < 0.0)
            {
                const double a = -mu / (2.0 * energy);
                const double n = std::sqrt(mu / (a * a * a));
                const double E = 2.0 * std::atan(std::sqrt((1.0 - e) / (1.0 + e)) * std::tan(0.5 * nu));
                double M = E - e * std::sin(E);
                if (M < 0.0) M += 2.0 * Pi;
                seconds = (2.0 * Pi - M) / n;
                if (e <= 1e-10) seconds = 0.0;   // dairesel: her nokta taban
            }
            else
            {
                if (nu < Pi) return false;   // taban geçildi (çıkış kolu)
                // Hiperbolik dışmerkez anomali r'den: r = |a| (e cosh F − 1) (Curtis denk. 3.43); yaklaşma kolunda F < 0.
                // (tan(ν/2) yerine: asimptota yakın uzak noktalarda atanh bağımsız değişkeni yuvarlamayla 1'i aşabilir.)
                const double am = mu / (2.0 * energy);   // = −a > 0
                const double n = std::sqrt(mu / (am * am * am));
                const double F = -std::acosh(std::max(1.0, (1.0 + r / am) / e));
                const double M = e * std::sinh(F) - F;   // < 0 (yaklaşma kolu)
                seconds = -M / n;
            }
            // Taban durumu öğelerden, yayılımsız (kesin; uzun ve basık yörüngede yayılımın yakınsama sorunu olmaz):
            // r_p = h²/(μ(1 + e)) ê yönünde, v_p = |h|/r_p ĥ × ê yönünde (Curtis §2.8, denk. 2.50). Dairesel: şimdiki durum.
            const double hl = Len(h);
            if (e <= 1e-10) { at = s; return true; }
            const double rp = hl * hl / (mu * (1.0 + e)), vp = hl / rp;
            double eh[3], hh[3], t[3];
            for (int k = 0; k < 3; ++k) { eh[k] = ev[k] / e; hh[k] = h[k] / hl; }
            Cross(hh, eh, t);
            for (int k = 0; k < 3; ++k) { at.r[k] = rp * eh[k]; at.v[k] = vp * t[k]; }
            return std::isfinite(seconds);
        }
    }
}
