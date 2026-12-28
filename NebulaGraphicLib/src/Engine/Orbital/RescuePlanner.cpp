#include "RescuePlanner.h"

#include "FlybyTargeter.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace Orbital
    {
        namespace
        {
            constexpr double Day = 86400.0;
            double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
            double Len(const double a[3]) { return std::sqrt(Dot(a, a)); }

            // İtkisiz yolun merkeze ilk dönüşündeki yerberi (oskülatör): içe giderken 3 r_p içine girince ya da yerberiyi geçince.
            // closest: avoid cisminin yüzeyine en az uzaklık; Clearance'tan yakın geçen yol kabul edilmez.
            bool ReturnPeriapsis(const NBodyPropagator& p, Ephemeris::Body center, double jd, CartesianState s, double gm, double periapsis, Ephemeris::Body avoid,
                double& rp, double& jdReturn, double& closest)
            {
                constexpr double MaxDays = 20.0, Clearance = 100e3;   // gün; m
                const double radius = Ephemeris::Info(avoid).radius;
                closest = 1e30;
                bool found = false, inbound = Dot(s.r, s.v) < 0.0;
                CartesianState last = s;
                double at = jd;
                p.Propagate(jd, s, jd + MaxDays, [&](double t, const CartesianState& x) {
                    const double rate = Dot(x.r, x.v);
                    double b[3];
                    Ephemeris::Centric(center, avoid, t, b);
                    closest = std::min(closest, std::sqrt((x.r[0] - b[0]) * (x.r[0] - b[0]) + (x.r[1] - b[1]) * (x.r[1] - b[1]) + (x.r[2] - b[2]) * (x.r[2] - b[2])) - radius);
                    if (closest < Clearance) return false;
                    last = x;
                    at = t;
                    if (inbound && (Len(x.r) < 3.0 * periapsis || rate >= 0.0)) { found = true; return false; }
                    inbound = rate < 0.0;
                    return Len(x.r) < 2.0e9;
                });
                if (!found) return false;
                rp = PeriapsisRadius(last, gm);
                jdReturn = at;
                return true;
            }
        }

        RescueOption SolveDirectReturn(const NBodyPropagator& p, double jd, const CartesianState& state, double gm, double periapsis,
            Ephemeris::Body center, Ephemeris::Body avoid)
        {
            RescueOption out;
            out.kind = RescueOption::Kind::DirectReturn;
            out.jdImpulse = jd;
            const double r = Len(state.r);
            if (r <= 1.01 * periapsis || gm <= 0.0) return out;
            double radial[3], transverse[3];
            for (int k = 0; k < 3; ++k) radial[k] = state.r[k] / r;
            const double vr0 = Dot(state.v, radial);
            for (int k = 0; k < 3; ++k) transverse[k] = state.v[k] - vr0 * radial[k];
            const double vt0 = Len(transverse);
            if (vt0 < 1e-6) return out;
            for (double& c : transverse) c /= vt0;
            const double factor = r * r / (periapsis * periapsis) - 1.0, potential = 2.0 * gm * (1.0 / periapsis - 1.0 / r), escape = std::sqrt(2.0 * gm / r);
            const auto horizontal = [&](double vr) { return std::sqrt((vr * vr + potential) / factor); };
            const auto cost = [&](double vr) { return std::hypot(vr - vr0, horizontal(vr) - vt0); };
            // Dışa giderken de dönülebilir (bağlı yol) ama N-cisim yolu başka cisme kapılabilir: önce en ucuz, olmazsa içe doğru.
            for (const double limit : { 0.95 * escape, 0.0 })
            {
                double lo = -2.0 * escape - std::fabs(vr0), hi = limit;
                constexpr double Golden = 0.6180339887498949;   // |Δv| v_r'ye göre tek dipli: altın oran araması (Press §10.2)
                for (int i = 0; i < 80; ++i)
                {
                    const double a = hi - Golden * (hi - lo), b = lo + Golden * (hi - lo);
                    (cost(a) < cost(b) ? hi : lo) = cost(a) < cost(b) ? b : a;
                }
                const double vr = 0.5 * (lo + hi);
                double vt = horizontal(vr), previous = 0.0, previousError = 0.0;
                bool have = false;
                for (int i = 0; i < 25; ++i)
                {
                    CartesianState s = state;
                    for (int k = 0; k < 3; ++k) s.v[k] = vr * radial[k] + vt * transverse[k];
                    double rp = 0.0, jdReturn = 0.0, closest = 0.0;
                    if (!ReturnPeriapsis(p, center, jd, s, gm, periapsis, avoid, rp, jdReturn, closest)) break;
                    // Yerberi ≈ h²/2μ (dar elips): açısal momentumla doğrusal olan √r_p üzerinde çözülür.
                    const double error = std::sqrt(rp) - std::sqrt(periapsis);
                    if (std::fabs(rp - periapsis) < 2000.0)
                    {
                        for (int k = 0; k < 3; ++k) out.dv[k] = s.v[k] - state.v[k];
                        out.requiredDv = Len(out.dv);
                        out.returnPeriapsis = rp;
                        out.jdReturn = jdReturn;
                        out.closestAltitude = closest;
                        out.solved = true;
                        return out;
                    }
                    double next = vt - error * vt / std::sqrt(rp);
                    if (have && std::fabs(error - previousError) > 1e-12) next = vt - error * (vt - previous) / (error - previousError);
                    previous = vt;
                    previousError = error;
                    have = true;
                    vt = std::clamp(next, 0.3 * vt, 3.0 * vt);
                }
            }
            return out;
        }

        double PlanetTransferLowerBound(Ephemeris::Body center, Ephemeris::Body planet, double jd, const CartesianState& state, double gm)
        {
            double a[3], b[3];
            Ephemeris::Centric(Ephemeris::Body::Sun, center, jd, a);
            Ephemeris::Centric(Ephemeris::Body::Sun, planet, jd, b);
            const double sun = Ephemeris::Info(Ephemeris::Body::Sun).gm, r1 = Len(a), r2 = Len(b);
            const double excess = std::fabs(std::sqrt(2.0 * sun * (1.0 / r1 - 1.0 / (r1 + r2))) - std::sqrt(sun / r1));
            return std::max(0.0, std::sqrt(excess * excess + 2.0 * gm / Len(state.r)) - Len(state.v));
        }

        std::vector<RescueOption> PlanRescue(const NBodyPropagator& p, double jd, const CartesianState& now, const RescueRequest& q)
        {
            std::vector<RescueOption> out;
            const double at = jd + q.delay / Day;
            CartesianState s = now;
            const bool ready = p.PropagateSeconds(jd, s, q.delay);
            {
                RescueOption o;
                o.kind = RescueOption::Kind::FlybyReturn;
                o.body = q.flyby;
                o.jdImpulse = at;
                const double radius = Ephemeris::Info(q.flyby).radius;
                if (ready)
                {
                    const FlybyReturn f = SolveFlybyReturn(p, at, s, q.flyby, q.centerGm, radius + q.closestAltitude, q.returnPeriapsis);
                    if (f.ok)
                    {
                        o.solved = true;
                        std::copy(f.dv, f.dv + 3, o.dv);
                        o.requiredDv = Len(o.dv);
                        o.closestAltitude = f.approach.distance - radius;
                        o.returnPeriapsis = f.returnPeriapsis;
                        o.jdReturn = f.returnJd;
                    }
                }
                o.feasible = o.solved && o.requiredDv <= q.availableDv;
                out.push_back(o);
            }
            {
                RescueOption o;
                o.kind = RescueOption::Kind::DirectReturn;
                if (ready) o = SolveDirectReturn(p, at, s, q.centerGm, q.returnPeriapsis, q.center, q.flyby);
                o.body = q.center;
                o.jdImpulse = at;
                o.feasible = o.solved && o.requiredDv <= q.availableDv;
                out.push_back(o);
            }
            if (q.center == Ephemeris::Body::Earth && ready)
                for (const Ephemeris::Body planet : { Ephemeris::Body::Venus, Ephemeris::Body::Mars })
                {
                    RescueOption o;
                    o.kind = RescueOption::Kind::Planet;
                    o.body = planet;
                    o.jdImpulse = at;
                    o.requiredDv = PlanetTransferLowerBound(q.center, planet, at, s, q.centerGm);
                    out.push_back(o);
                }
            return out;
        }
    }
}
