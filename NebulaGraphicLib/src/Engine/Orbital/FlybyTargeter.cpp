#include "FlybyTargeter.h"

#include "Kepler.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace Orbital
    {
        namespace
        {
            constexpr double Day = 86400.0;
            constexpr double Pi = 3.14159265358979323846;

            double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
            void Cross(const double a[3], const double b[3], double o[3])
            {
                o[0] = a[1] * b[2] - a[2] * b[1];
                o[1] = a[2] * b[0] - a[0] * b[2];
                o[2] = a[0] * b[1] - a[1] * b[0];
            }
            void Normalize(double a[3])
            {
                const double l = std::sqrt(Dot(a, a));
                for (int k = 0; k < 3; ++k) a[k] /= l;
            }

            struct Basis { double e1[3], e2[3], h[3]; };

            Basis PlaneBasis(const NBodyPropagator& p, double jd)
            {
                CartesianState m;
                p.BodyState(Ephemeris::Body::Moon, jd, m);
                Basis b;
                Cross(m.r, m.v, b.h);
                Normalize(b.h);
                std::copy(m.r, m.r + 3, b.e1);
                Normalize(b.e1);
                Cross(b.h, b.e1, b.e2);
                return b;
            }

            struct Evaluation
            {
                bool ok = false;
                double residual[2] = { 0, 0 };   // zaman (s), işaretli uzaklık (m) farkı
                Approach approach;
                double signedDistance = 0.0;
            };

            Evaluation Evaluate(const NBodyPropagator& p, const FreeReturnTarget& t, const Basis& b, double alpha, double speed, int sign)
            {
                Evaluation e;
                const CartesianState s0 = FreeReturnState(p, t, alpha, speed);
                // Ay'a yaklaşma, hedef andan en çok 2 gün sonrasına dek aranır.
                e.approach = p.ClosestApproach(t.jdPerigee, s0, t.jdClosest + 2.0, Ephemeris::Body::Moon);
                if (!e.approach.found) return e;
                double l[3];
                Cross(e.approach.relative.r, e.approach.relative.v, l);
                const double s = Dot(l, b.h) >= 0.0 ? 1.0 : -1.0;
                e.signedDistance = s * e.approach.distance;
                e.residual[0] = (e.approach.jd - t.jdClosest) * Day;
                e.residual[1] = e.signedDistance - sign * t.closestRadius;
                e.ok = true;
                return e;
            }
        }

        CartesianState FreeReturnState(const NBodyPropagator& propagator, const FreeReturnTarget& target, double alphaRad, double speed)
        {
            const Basis b = PlaneBasis(propagator, target.jdClosest);
            CartesianState s;
            const double c = std::cos(alphaRad), sn = std::sin(alphaRad);
            double rh[3], vh[3];
            for (int k = 0; k < 3; ++k) rh[k] = c * b.e1[k] + sn * b.e2[k];
            Cross(b.h, rh, vh);
            for (int k = 0; k < 3; ++k) { s.r[k] = target.perigeeRadius * rh[k]; s.v[k] = speed * vh[k]; }
            return s;
        }

        FreeReturnSolution SolveFreeReturn(const NBodyPropagator& p, const FreeReturnTarget& t)
        {
            const Basis b = PlaneBasis(p, t.jdClosest);
            const double mu = Ephemeris::Info(Ephemeris::Body::Earth).gm;
            const double tof = (t.jdClosest - t.jdPerigee) * Day;
            CartesianState moon;
            p.BodyState(Ephemeris::Body::Moon, t.jdClosest, moon);
            const double moonDistance = std::sqrt(Dot(moon.r, moon.r));

            // İlk tahmin (iki cisim): tof sonunda yarıçap Ay uzaklığına eşit olan yerberi hızı (ikiye bölme), α ise varış
            // açısı Ay yönüne gelecek biçimde.
            auto keplerArrival = [&](double speed, double& radius, double& angle) {
                Kepler::State s0;
                s0.r[0] = t.perigeeRadius; s0.r[1] = 0.0; s0.r[2] = 0.0;
                s0.v[0] = 0.0; s0.v[1] = speed; s0.v[2] = 0.0;
                Kepler::State s1;
                if (!Kepler::Propagate(mu, s0, tof, s1)) return false;
                radius = std::sqrt(s1.r[0] * s1.r[0] + s1.r[1] * s1.r[1]);
                angle = std::atan2(s1.r[1], s1.r[0]);
                return true;
            };
            double lo = std::sqrt(mu / t.perigeeRadius) * 1.30, hi = std::sqrt(2.0 * mu / t.perigeeRadius) * 1.05;
            for (int i = 0; i < 80; ++i)
            {
                const double mid = 0.5 * (lo + hi);
                double radius = 0.0, angle = 0.0;
                if (!keplerArrival(mid, radius, angle) || radius > moonDistance) hi = mid;
                else lo = mid;
            }
            double guessRadius = 0.0, guessAngle = 0.0;
            const double guessSpeed = 0.5 * (lo + hi);
            keplerArrival(guessSpeed, guessRadius, guessAngle);

            FreeReturnSolution best;
            for (int sign : { +1, -1 })
            {
                // α: varış açısı, Ay yönü (e1, açı 0) + hedef uzaklık kadar yana kaydırılmış nişan.
                double alpha = -guessAngle - sign * t.closestRadius / moonDistance;
                double speed = guessSpeed;
                Evaluation e = Evaluate(p, t, b, alpha, speed, sign);
                int it = 0;
                for (; it < 40 && e.ok; ++it)
                {
                    if (std::fabs(e.residual[0]) < 0.5 && std::fabs(e.residual[1]) < 50.0) break;
                    // Sonlu farklarla Jacobi
                    constexpr double Da = 1e-6, Dv = 1e-3;
                    const Evaluation ea = Evaluate(p, t, b, alpha + Da, speed, sign);
                    const Evaluation ev = Evaluate(p, t, b, alpha, speed + Dv, sign);
                    if (!ea.ok || !ev.ok) { e.ok = false; break; }
                    const double J[2][2] = { { (ea.residual[0] - e.residual[0]) / Da, (ev.residual[0] - e.residual[0]) / Dv },
                                             { (ea.residual[1] - e.residual[1]) / Da, (ev.residual[1] - e.residual[1]) / Dv } };
                    const double det = J[0][0] * J[1][1] - J[0][1] * J[1][0];
                    if (std::fabs(det) < 1e-30) { e.ok = false; break; }
                    double da = -(J[1][1] * e.residual[0] - J[0][1] * e.residual[1]) / det;
                    double dv = -(-J[1][0] * e.residual[0] + J[0][0] * e.residual[1]) / det;
                    // Sönümleme: adım sınırı (doğrusallık bölgesinde kal)
                    const double scale = std::min({ 1.0, 0.01 / std::max(std::fabs(da), 1e-300), 5.0 / std::max(std::fabs(dv), 1e-300) });
                    alpha += da * scale;
                    speed += dv * scale;
                    e = Evaluate(p, t, b, alpha, speed, sign);
                }
                if (!e.ok || std::fabs(e.residual[0]) > 5.0 || std::fabs(e.residual[1]) > 500.0) continue;

                FreeReturnSolution s;
                s.ok = true;
                s.alphaDeg = alpha * 180.0 / Pi;
                s.speed = speed;
                s.sign = sign;
                s.postBurn = FreeReturnState(p, t, alpha, speed);
                s.approach = e.approach;
                s.iterations = it;
                s.timeError = e.residual[0];
                s.distanceError = e.residual[1];
                // Dönüş: en yakından sonraki 6 gün içinde Dünya'ya en yakın geçiş.
                s.returnPerigeeRadius = HUGE_VAL;
                CartesianState c = e.approach.state;
                bool falling = false;
                double prevRadius = std::sqrt(Dot(c.r, c.r));
                p.Propagate(e.approach.jd, c, e.approach.jd + 6.0, [&](double jd, const CartesianState& x) {
                    const double r = std::sqrt(Dot(x.r, x.r));
                    if (r < prevRadius) falling = true;
                    if (r < s.returnPerigeeRadius) { s.returnPerigeeRadius = r; s.returnPerigeeJd = jd; }
                    const bool rising = falling && r > prevRadius;
                    prevRadius = r;
                    return !rising && r > 6.0e6;   // yerberiyi geçince ya da yüzeye inince dur
                });
                if (!best.ok || s.returnPerigeeRadius < best.returnPerigeeRadius) best = s;
            }
            return best;
        }

        bool FlybyDistance(const NBodyPropagator& p, double jd, const CartesianState& state, Ephemeris::Body body, double days,
            Approach& approach, double& signedDistance)
        {
            CartesianState s = state, b;
            double t = jd;
            for (int i = 0; i < 4 && t < jd + days; ++i)
            {
                approach = p.ClosestApproach(t, s, jd + days, body);
                if (!approach.found) return false;
                p.BodyState(body, approach.jd, b);
                if (approach.distance < 0.5 * std::sqrt(Dot(b.r, b.r)))
                {
                    double l[3], h[3];
                    Cross(approach.relative.r, approach.relative.v, l);
                    Cross(b.r, b.v, h);
                    signedDistance = Dot(l, h) >= 0.0 ? approach.distance : -approach.distance;
                    return true;
                }
                // Merkezin yakınındaki yerel en küçük: biraz ilerisinden yeniden aranır.
                s = approach.state;
                t = approach.jd + 600.0 / Day;
                if (!p.Propagate(approach.jd, s, t)) return false;
            }
            return false;
        }

        double PeriapsisRadius(const CartesianState& s, double gm)
        {
            double h[3];
            Cross(s.r, s.v, h);
            const double h2 = Dot(h, h), energy = 0.5 * Dot(s.v, s.v) - gm / std::sqrt(Dot(s.r, s.r));
            return h2 / gm / (1.0 + std::sqrt(std::max(0.0, 1.0 + 2.0 * energy * h2 / (gm * gm))));
        }

        FlybyReturn SolveFlybyReturn(const NBodyPropagator& p, double jd, const CartesianState& state, Ephemeris::Body body, double centerGm,
            double closestDistance, double returnPeriapsis, const double* guess)
        {
            constexpr double FlybyDays = 8.0, ReturnDays = 14.0, DistanceTolerance = 1000.0, PeriapsisTolerance = 1000.0;   // gün; m
            FlybyReturn out;
            CartesianState b;
            p.BodyState(body, jd, b);
            const double far = std::sqrt(Dot(b.r, b.r));
            double normal[3], rel[3], w[3], h[3], along[3], across[3];
            Cross(b.r, b.v, normal);
            for (int k = 0; k < 3; ++k) { rel[k] = state.r[k] - b.r[k]; w[k] = state.v[k] - b.v[k]; }
            Cross(rel, w, h);
            if (Dot(h, h) <= 0.0) return out;
            std::copy(w, w + 3, along);
            Normalize(along);
            Cross(along, h, across);
            Normalize(across);
            const auto evaluate = [&](const double u[2], double f[2]) {
                CartesianState s = state;
                for (int k = 0; k < 3; ++k) { out.dv[k] = u[0] * across[k] + u[1] * along[k]; s.v[k] += out.dv[k]; }
                double signedDistance = 0.0;
                if (!FlybyDistance(p, jd, s, body, FlybyDays, out.approach, signedDistance)) return false;
                CartesianState c = out.approach.state, last = c;
                out.returnJd = 0.0;
                p.Propagate(out.approach.jd, c, out.approach.jd + ReturnDays, [&](double t, const CartesianState& x) {
                    last = x;
                    const double r = std::sqrt(Dot(x.r, x.r));
                    if (Dot(x.r, x.v) < 0.0 && r < 0.15 * far) { out.returnJd = t; return false; }
                    return r < 3.0 * far;
                });
                if (out.returnJd <= 0.0) return false;
                out.returnPeriapsis = PeriapsisRadius(last, centerGm);
                double l[3];
                Cross(last.r, last.v, l);
                f[0] = out.approach.distance - closestDistance;
                f[1] = (Dot(l, normal) >= 0.0 ? 1.0 : -1.0) * std::sqrt(out.returnPeriapsis) - std::sqrt(returnPeriapsis);
                return true;
            };
            double u[2] = { 0, 0 }, f[2];
            if (guess) { u[0] = Dot(guess, across); u[1] = Dot(guess, along); }
            const double periapsisTolerance = PeriapsisTolerance / (2.0 * std::sqrt(returnPeriapsis));   // √r ölçeğinde
            for (int i = 0; i < 20; ++i)
            {
                if (!evaluate(u, f)) return out;
                if (std::fabs(f[0]) < DistanceTolerance && std::fabs(f[1]) < periapsisTolerance) { out.ok = true; return out; }
                constexpr double Step = 0.02;   // m/s
                const double ua[2] = { u[0] + Step, u[1] }, ub[2] = { u[0], u[1] + Step };
                double fa[2], fb[2];
                if (!evaluate(ua, fa) || !evaluate(ub, fb)) return out;
                const double a = (fa[0] - f[0]) / Step, c = (fa[1] - f[1]) / Step, d = (fb[0] - f[0]) / Step, e = (fb[1] - f[1]) / Step;
                const double det = a * e - d * c;
                if (std::fabs(det) < 1e-12) return out;
                const double x = -(e * f[0] - d * f[1]) / det, y = -(-c * f[0] + a * f[1]) / det;
                const double scale = std::min(1.0, 20.0 / std::max(std::hypot(x, y), 1e-9));   // adım sınırı: 20 m/s
                u[0] += x * scale;
                u[1] += y * scale;
            }
            return out;
        }

        FlybyImpulse SolveFlybyImpulse(const NBodyPropagator& p, double jd, const CartesianState& state, const double dir[3],
            Ephemeris::Body body, double centerGm, double target, double guess)
        {
            constexpr double Days = 8.0, Tolerance = 100.0;   // gün; m
            FlybyImpulse out;
            Approach approach;
            auto miss = [&](double dv, double& f) {
                CartesianState s = state;
                for (int k = 0; k < 3; ++k) s.v[k] += dv * dir[k];
                double d = 0.0;
                if (!FlybyDistance(p, jd, s, body, Days, approach, d)) return false;
                f = d - target;
                return true;
            };
            auto accept = [&](double dv) { out.ok = true; out.dv = dv; out.approach = approach; };
            // Önceki çözümün çevresinden kesen yöntemi (yanma içindeki yenileme).
            if (guess >= 0.0)
            {
                double x0 = guess, x1 = guess + 0.01, f0 = 0.0, f1 = 0.0;
                if (miss(x0, f0))
                {
                    if (std::fabs(f0) < Tolerance) { accept(x0); return out; }
                    if (miss(x1, f1))
                        for (int i = 0; i < 12; ++i)
                        {
                            if (std::fabs(f1) < Tolerance) { accept(x1); return out; }
                            if (f1 == f0) break;
                            const double x2 = x1 - std::clamp(f1 * (x1 - x0) / (f1 - f0), -5.0, 5.0);   // adım sınırı: 5 m/s
                            x0 = x1; f0 = f1; x1 = x2;
                            if (!std::isfinite(x1) || std::fabs(x1 - guess) > 60.0 || !miss(x1, f1)) break;
                        }
                }
            }
            // Tarama: yeröte cismin uzaklığının 0,8 katı … kaçış hızının %3 üstü. İşaretli uzaklık hedefi hangi aralıkta geçiyor?
            CartesianState b;
            p.BodyState(body, jd, b);
            const double rn = std::sqrt(Dot(state.r, state.r)), vd = Dot(state.v, dir), v2 = Dot(state.v, state.v), far = std::sqrt(Dot(b.r, b.r));
            const auto needed = [&](double speed) { return -vd + std::sqrt(std::max(0.0, vd * vd + speed * speed - v2)); };   // |v + Δv·dir| = speed
            const double lo = std::max(0.0, needed(std::sqrt(2.0 * centerGm * (1.0 / rn - 1.0 / (rn + 0.8 * far)))));
            const double hi = needed(1.03 * std::sqrt(2.0 * centerGm / rn));
            constexpr int Samples = 48;
            double xa = 0.0, fa = 0.0;
            bool have = false;
            for (int i = 0; i <= Samples; ++i)
            {
                double xb = lo + (hi - lo) * i / Samples, fb = 0.0;
                if (!miss(xb, fb)) { have = false; continue; }
                if (have && (fa < 0.0) != (fb < 0.0))
                {
                    double x0 = xa, x1 = xb, f0 = fa;
                    for (int k = 0; k < 60; ++k)
                    {
                        const double xm = 0.5 * (x0 + x1);
                        double fm = 0.0;
                        if (!miss(xm, fm)) break;
                        if (std::fabs(fm) < Tolerance) { accept(xm); return out; }
                        if ((fm < 0.0) == (f0 < 0.0)) { x0 = xm; f0 = fm; } else x1 = xm;
                    }
                }
                xa = xb; fa = fb; have = true;
            }
            return out;
        }
    }
}
