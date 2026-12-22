#include "OblatePrediction.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace OblatePrediction
    {
        namespace
        {
            using Orbital::CartesianState;

            double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

            // ~1 m konum duyarlığı güdüme yeter; adım sayısı kare başına küçük kalır.
            Orbital::NBodyPropagator Propagator(const VehicleObservation& o)
            {
                const auto body = static_cast<Ephemeris::Body>(o.centerBody);
                Orbital::NBodyPropagator p(body, {}, 1e-9, 0.1);
                p.SetGm(body, o.centerGm);
                p.SetOblateness(true);
                return p;
            }

            CartesianState Start(const VehicleObservation& o)
            {
                CartesianState s;
                std::copy(o.inertialPosition, o.inertialPosition + 3, s.r);
                std::copy(o.inertialVelocity, o.inertialVelocity + 3, s.v);
                return s;
            }
        }

        bool Available(const VehicleObservation& o)
        {
            return o.centerOblate && o.centerBody >= 0 && o.centerBody < static_cast<int>(Ephemeris::Body::Count) && o.hasInertial;
        }

        bool AtRadius(const VehicleObservation& o, double radius, double seconds, double& time, CartesianState& state)
        {
            const Orbital::NBodyPropagator p = Propagator(o);
            CartesianState s = Start(o), previous = s;
            double before = 0.0;
            bool hit = false;
            p.PropagateSeconds(0.0, s, 1.2 * seconds + 120.0, [&](double t, const CartesianState& c) {
                if (Dot(c.r, c.r) <= radius * radius && Dot(c.r, c.v) < 0.0) { hit = true; return false; }
                previous = c;
                before = t;
                return true;
            });
            if (!hit) return false;
            // Son dış durumdan Newton: |r(t)| = radius
            const double r0 = std::sqrt(Dot(previous.r, previous.r));
            double dt = (radius - r0) * r0 / Dot(previous.r, previous.v);
            for (int i = 0; i < 8; ++i)
            {
                state = previous;
                p.PropagateSeconds(0.0, state, dt);
                const double r = std::sqrt(Dot(state.r, state.r)), step = (radius - r) * r / Dot(state.r, state.v);
                if (!std::isfinite(step)) return false;
                if (std::fabs(step) < 1e-4) break;
                dt += step;
            }
            time = before + dt;
            return time >= 0.0;
        }

        bool ApsisRadius(const VehicleObservation& o, bool apoapsis, double seconds, double& radius)
        {
            const Orbital::NBodyPropagator p = Propagator(o);
            const double sign = apoapsis ? 1.0 : -1.0;
            CartesianState s = Start(o), previous = s;
            double before = 0.0, step = 0.0;
            bool hit = false;
            p.PropagateSeconds(0.0, s, seconds, [&](double t, const CartesianState& c) {
                if (sign * Dot(previous.r, previous.v) > 0.0 && sign * Dot(c.r, c.v) <= 0.0) { hit = true; step = t - before; return false; }
                previous = c;
                before = t;
                return true;
            });
            if (!hit) return false;
            // Adımın içinde r·v = 0: ikiye bölme (uzaklık apsiste durağandır; 1 s'lik an hatası < 1 m).
            double lo = 0.0, hi = step;
            CartesianState x = previous;
            while (hi - lo > 1.0)
            {
                const double mid = 0.5 * (lo + hi);
                x = previous;
                p.PropagateSeconds(0.0, x, mid);
                (sign * Dot(x.r, x.v) > 0.0 ? lo : hi) = mid;
            }
            radius = std::sqrt(Dot(x.r, x.r));
            return true;
        }
    }
}
