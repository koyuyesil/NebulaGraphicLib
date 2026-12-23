#include "CombatAutonomy.h"

#include "Ballistics.h"

#include <algorithm>
#include <cmath>

namespace Nebula::CombatAI
{
    namespace
    {
        double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        double Len(const double a[3]) { return std::sqrt(Dot(a, a)); }
        double Uniform(uint64_t& s)
        {
            s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
            return double((s * 0x2545F4914F6CDD1Dull) >> 11) * (1.0 / 9007199254740992.0);
        }
        // Sahne eksenindeki ivme isteğini öteleme komutuna çevirir: gövde = Rᵀ dünya, birim RCS ivmesine böl.
        void Translate(const VehicleObservation& o, const double a[3], VehicleCommand& c)
        {
            const double* R = o.bodyToWorld;
            const double acc = std::max(o.rcsAccel, 1e-6);
            for (int j = 0; j < 3; ++j)
                c.translate[j] = float(std::clamp((R[j] * a[0] + R[3 + j] * a[1] + R[6 + j] * a[2]) / acc, -1.0, 1.0));
        }
        void Point(const double d[3], VehicleCommand& c)
        {
            const double l = Len(d);
            if (l <= 0.0) return;
            c.hasDirection = true;
            for (int k = 0; k < 3; ++k) c.direction[k] = float(d[k] / l);
        }
        // Gövde +Y'nin sahnedeki yönü ile d arasındaki açı (°).
        double NoseAngle(const VehicleObservation& o, const double d[3])
        {
            const double y[3] = { o.bodyToWorld[1], o.bodyToWorld[4], o.bodyToWorld[7] };
            const double l = Len(d);
            if (l <= 0.0) return 180.0;
            return std::acos(std::clamp(Dot(y, d) / l, -1.0, 1.0)) * 57.29577951308232;
        }
    }

    VehicleCommand Decide(const VehicleObservation& o, const CombatAiSettings& s, CombatAiState& st)
    {
        VehicleCommand c;
        if (s.mode == CombatAutonomy::None) return c;
        if (s.mode == CombatAutonomy::Escort)
        {
            if (s.hasAnchor)
            {
                const double el = Len(s.anchorRelative), amax = std::max(o.rcsAccel, 1e-3);
                const double vdes = std::min(s.maxSpeed, std::sqrt(2.0 * 0.4 * amax * el));
                double a[3];
                for (int k = 0; k < 3; ++k)   // istenen: düzen noktasının hızı + noktaya doğru v_d
                    a[k] = (s.anchorVelocity[k] + (el > 1e-6 ? s.anchorRelative[k] / el * vdes : 0.0)) / 0.8;
                Translate(o, a, c);
            }
            if (!o.hasTarget) { if (s.hasAnchor && Len(s.anchorRelative) > 1.0) Point(s.anchorRelative, c); return c; }
            const double* aim = o.hasLead ? o.leadDirection : o.targetRelative;
            Point(aim, c);
            if (o.hasCombat && Len(o.targetRelative) < s.fireRange && NoseAngle(o, aim) < s.aimTolerance)
            {
                if (o.time >= st.pauseUntil) { st.burstUntil = o.time + s.burst; st.pauseUntil = st.burstUntil + s.pause; }
                c.fire = o.time < st.burstUntil;
            }
            return c;
        }
        if (!o.hasTarget) return c;
        const double* r = o.targetRelative;                  // hedef − araç
        const double* vr = o.targetRelativeVelocity;         // hedefin hızı − aracın hızı
        const double dist = Len(r);
        if (!st.initialized)
        {
            st.initialized = true;
            for (int k = 0; k < 3; ++k) st.standoffDirection[k] = dist > 0.0 ? -r[k] / dist : 0.0;
            st.nextJink = o.time + 4.0 + 4.0 * Uniform(st.rng);
        }

        if (s.mode == CombatAutonomy::Drone)
        {
            double a[3], closing = 0.0;
            Ballistics::ProportionalNavigation(r, vr, s.navigationGain, a, closing);
            if (dist > 0.0)
                for (int k = 0; k < 3; ++k) a[k] += (s.closingSpeed - closing) * 0.5 * r[k] / dist;
            const double al = Len(a);
            if (al <= 1e-6) { Point(r, c); return c; }
            Point(a, c);
            const double angle = NoseAngle(o, a);
            if (o.mainAccel > 0.0 && angle < 12.0)
                c.throttle = float(std::clamp(al * std::cos(angle / 57.29577951308232) / o.mainAccel, 0.0, 1.0));
            // Ana motorun veremediği dik artık RCS ile.
            double main[3] = { o.bodyToWorld[1], o.bodyToWorld[4], o.bodyToWorld[7] };
            double rest[3];
            for (int k = 0; k < 3; ++k) rest[k] = a[k] - main[k] * c.throttle * o.mainAccel;
            Translate(o, rest, c);
            c.translate[1] = 0.0f;
            return c;
        }

        // Avcı: duruş noktasına kayan kip yaklaşma.
        double e[3];
        for (int k = 0; k < 3; ++k) e[k] = r[k] + st.standoffDirection[k] * s.standoff;   // araçtan duruş noktasına
        const double el = Len(e);
        const double amax = std::max(o.rcsAccel, 1e-3);
        const double vdes = std::min(s.maxSpeed, std::sqrt(2.0 * 0.5 * amax * el));
        double a[3];
        for (int k = 0; k < 3; ++k)
        {
            const double vSelf = -vr[k];                                    // aracın hedefe göre hızı
            const double want = el > 1e-6 ? e[k] / el * vdes : 0.0;
            a[k] = (want - vSelf) / 1.5;
        }
        if (s.jink && el < 0.3 * s.standoff + 50.0)
        {
            if (o.time >= st.nextJink)
            {
                // Görüş hattına dik rastgele yön.
                double q[3] = { Uniform(st.rng) - 0.5, Uniform(st.rng) - 0.5, Uniform(st.rng) - 0.5 };
                const double rd = dist > 0.0 ? Dot(q, r) / (dist * dist) : 0.0;
                for (int k = 0; k < 3; ++k) q[k] -= rd * r[k];
                const double ql = Len(q);
                for (int k = 0; k < 3; ++k) st.jink[k] = ql > 0.0 ? q[k] / ql * amax : 0.0;
                st.jinkUntil = o.time + 1.5;
                st.nextJink = o.time + 5.0 + 6.0 * Uniform(st.rng);
            }
            if (o.time < st.jinkUntil) for (int k = 0; k < 3; ++k) a[k] += st.jink[k];
        }
        Translate(o, a, c);
        // Nişan: seçili silahın vuruş yönü (yoksa doğrudan hedef).
        const double* aim = o.hasLead ? o.leadDirection : r;
        Point(aim, c);
        if (o.hasCombat && dist < s.fireRange && NoseAngle(o, aim) < s.aimTolerance)
        {
            // Seri: burst saniye ateş, pause saniye ara.
            if (o.time >= st.pauseUntil)
            {
                st.burstUntil = o.time + s.burst;
                st.pauseUntil = st.burstUntil + s.pause;
            }
            c.fire = o.time < st.burstUntil;
        }
        return c;
    }
}
