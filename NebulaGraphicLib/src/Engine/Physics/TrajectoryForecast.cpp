#include "TrajectoryForecast.h"

#include "../Orbital/FlybyTargeter.h"
#include "../Orbital/NBodyPropagator.h"
#include "CelestialFrame.h"
#include "Ephemeris.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace
    {
        namespace CF = CelestialFrame;
        using Orbital::CartesianState;
        constexpr double Day = 86400.0;
        constexpr double DriftLimit = 1000.0;   // m: araç öngörülen yoldan bu kadar ayrılınca yeniden çözülür

        double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        double Len(const double a[3]) { return std::sqrt(Dot(a, a)); }

    }

    void TrajectoryForecast::Position(size_t i, double time, Path path, double out[3]) const
    {
        const Knot& p = knots[i - 1];
        const Knot& q = knots[i];
        const double h = q.time - p.time, u = h > 0.0 ? std::clamp((time - p.time) / h, 0.0, 1.0) : 1.0;
        const double u2 = u * u, u3 = u2 * u, u4 = u3 * u, u5 = u4 * u;
        for (int k = 0; k < 3; ++k)
        {
            double own = 0.0, other = 0.0;
            if (path != Path::Body)   // beşinci derece Hermite
                own = (1 - 10 * u3 + 15 * u4 - 6 * u5) * p.r[k] + (10 * u3 - 15 * u4 + 6 * u5) * q.r[k]
                    + h * ((u - 6 * u3 + 8 * u4 - 3 * u5) * p.v[k] + (-4 * u3 + 7 * u4 - 3 * u5) * q.v[k])
                    + 0.5 * h * h * ((u2 - 3 * u3 + 3 * u4 - u5) * p.a[k] + (u3 - 2 * u4 + u5) * q.a[k]);
            if (path != Path::Craft)  // kübik Hermite: cisim adım boyunca yörüngesinin küçük bir parçasını gider
                other = (2 * u3 - 3 * u2 + 1) * p.b[k] + (3 * u2 - 2 * u3) * q.b[k] + h * ((u3 - 2 * u2 + u) * p.bv[k] + (u3 - u2) * q.bv[k]);
            out[k] = path == Path::Body ? other : own - other;
        }
    }

    void TrajectoryForecast::Position(double time, Path path, double out[3]) const
    {
        const auto next = std::lower_bound(knots.begin() + 1, knots.end() - 1, time, [](const Knot& k, double t) { return k.time < t; });
        Position(size_t(next - knots.begin()), time, path, out);
    }

    bool InertialState(const Scene& scene, const Entity& craft, double jd, CartesianState& s)
    {
        double r[3], v[3];
        if (!CF::LocalState(scene, craft, jd, r, v)) return false;
        CF::LocalToInertial(CF::FrameAt(scene.environment, jd), r, v, s.r, s.v);
        return true;
    }

    Orbital::NBodyPropagator ScenePropagator(const Scene& scene, const std::vector<CF::Attractor>& list)
    {
        std::vector<Ephemeris::Body> others;
        for (size_t i = 1; i < list.size(); ++i) others.push_back(static_cast<Ephemeris::Body>(list[i].body));
        Orbital::NBodyPropagator p(static_cast<Ephemeris::Body>(list[0].body), others, 1e-9, 0.1);
        for (const CF::Attractor& a : list) p.SetGm(static_cast<Ephemeris::Body>(a.body), a.gm);
        p.SetOblateness(scene.environment.oblateness);
        return p;
    }

    TrajectoryForecast ForecastTrajectory(const Scene& scene, const Entity& craft, double time, const ForecastImpulse& impulse, double horizonDays)
    {
        TrajectoryForecast out;
        if (!scene.environment.celestialFrame || !craft.rigidBody || craft.rigidBody->kinematic) return out;
        const double jd0 = CF::JulianDate(scene.environment, time);
        const std::vector<CF::Attractor> list = CF::Attractors(scene, jd0);
        CartesianState s;
        if (list.size() < 2 || list[0].body < 0 || !InertialState(scene, craft, jd0, s)) return out;
        // Yanından geçilebilecek cisimler: etki küresi sonlu ve merkezi içermeyen (Ay sahnesinde Dünya, Dünya sahnesinde Güneş değil).
        std::vector<const CF::Attractor*> candidates;
        for (size_t i = 1; i < list.size(); ++i)
            if (std::isfinite(list[i].soi) && Len(list[i].r) > list[i].soi) candidates.push_back(&list[i]);
        if (candidates.empty()) return out;

        const bool planned = impulse.time >= time && Len(impulse.dv) > 0.0;
        const double wait = planned ? impulse.time - time : 0.0;
        const Orbital::NBodyPropagator p = ScenePropagator(scene, list);

        CartesianState after = s;
        if (planned)
        {
            if (wait > 0.0 && !p.PropagateSeconds(jd0, after, wait)) return out;
            for (int k = 0; k < 3; ++k) after.v[k] += impulse.dv[k];
        }
        // Ucuz ön eleme: itkiden sonraki konik en yakın adayın etki küresine uzanmıyorsa öngörü gerekmez (alçak yörüngede binlerce tur).
        {
            const double rn = Len(after.r), v2 = Dot(after.v, after.v), energy = 0.5 * v2 - list[0].gm / rn;
            if (energy < 0.0)
            {
                const double a = -list[0].gm / (2.0 * energy);
                const double h2 = rn * rn * v2 - Dot(after.r, after.v) * Dot(after.r, after.v);
                const double apoapsis = a * (1.0 + std::sqrt(std::max(0.0, 1.0 - h2 / (a * list[0].gm))));
                bool reach = false;
                for (const CF::Attractor* c : candidates)
                    reach = reach || apoapsis > 0.95 * Len(c->r) - c->soi;
                if (!reach) return out;
            }
        }

        std::vector<CartesianState> steps;
        std::vector<double> times;
        const auto record = [&](double t, const CartesianState& c) { steps.push_back(c); times.push_back(t); };
        record(time, s);
        if (planned && wait > 0.0)
        {
            CartesianState c = s;
            p.PropagateSeconds(jd0, c, wait, [&](double t, const CartesianState& x) { record(time + t, x); return true; });
        }
        const size_t burnStep = steps.size();
        if (planned) record(time + wait, after);
        const double jd1 = jd0 + wait / Day;
        const double centerRadius = std::max(list[0].radius, 1.0);
        bool entered = false, wasInside = false;
        double previousRate = Dot(after.r, after.v);
        out.end = TrajectoryForecast::End::Horizon;
        CartesianState c = after;
        p.PropagateSeconds(jd1, c, horizonDays * Day, [&](double t, const CartesianState& x) {
            record(time + wait + t, x);
            bool inside = false;
            for (const CF::Attractor* a : candidates)
            {
                double b[3];
                Ephemeris::Centric(static_cast<Ephemeris::Body>(list[0].body), static_cast<Ephemeris::Body>(a->body), jd1 + t / Day, b);
                const double d[3] = { x.r[0] - b[0], x.r[1] - b[1], x.r[2] - b[2] };
                const double dn = Len(d);
                inside = inside || dn < a->soi;
                if (dn < a->radius) { out.end = TrajectoryForecast::End::Impact; return false; }
            }
            entered = entered || inside;
            const double rate = Dot(x.r, x.v);
            if (Len(x.r) < centerRadius) { out.end = TrajectoryForecast::End::Impact; return false; }
            if (entered && !inside && !wasInside && previousRate < 0.0 && rate >= 0.0) { out.end = TrajectoryForecast::End::Periapsis; return false; }
            if (!entered && t > 8.0 * Day) return false;
            previousRate = rate;
            wasInside = inside;
            return true;
        });

        // Örnekler: her adım dönüş açısına göre alt parçalara bölünür. Çizgi bunlardan değil Position'dan çizilir.
        std::vector<TrajectoryForecast::Sample>& samples = out.samples;
        const auto push = [&](double t, const double r[3]) {
            TrajectoryForecast::Sample q;
            q.time = t;
            std::copy(r, r + 3, q.r);
            samples.push_back(q);
        };
        std::vector<TrajectoryForecast::Knot>& knots = out.knots;
        knots.resize(steps.size());
        for (size_t i = 0; i < steps.size(); ++i)
        {
            knots[i].time = times[i];
            std::copy(steps[i].r, steps[i].r + 3, knots[i].r);
            std::copy(steps[i].v, steps[i].v + 3, knots[i].v);
            p.Acceleration(jd0 + (times[i] - time) / Day, steps[i].r, knots[i].a);
        }
        push(times[0], steps[0].r);
        for (size_t i = 1; i < steps.size(); ++i)
        {
            const double h = times[i] - times[i - 1];
            if (h <= 0.0 || i == burnStep) { if (h > 0.0) push(times[i], steps[i].r); continue; }
            const double va = Len(steps[i - 1].v), vb = Len(steps[i].v);
            const double angle = std::acos(std::clamp(Dot(steps[i - 1].v, steps[i].v) / std::max(va * vb, 1e-12), -1.0, 1.0));
            const int n = std::clamp(int(std::ceil(std::max(angle / 0.03, h / 7200.0))), 1, 32);
            for (int k = 1; k <= n; ++k)
            {
                double r[3];
                out.Position(i, times[i - 1] + h * k / n, TrajectoryForecast::Path::Craft, r);
                push(times[i - 1] + h * k / n, r);
            }
        }

        // Hangi cismin yanından geçiliyor: uzaklık / etki küresi oranı en küçük olan.
        const CF::Attractor* body = nullptr;
        size_t closest = 0;
        double best = 1.0;
        for (const CF::Attractor* a : candidates)
            for (size_t i = 0; i < samples.size(); ++i)
            {
                double b[3];
                Ephemeris::Centric(static_cast<Ephemeris::Body>(list[0].body), static_cast<Ephemeris::Body>(a->body), jd0 + (samples[i].time - time) / Day, b);
                const double d[3] = { samples[i].r[0] - b[0], samples[i].r[1] - b[1], samples[i].r[2] - b[2] };
                if (Len(d) / a->soi < best) { best = Len(d) / a->soi; body = a; closest = i; }
            }
        if (!body) { samples.clear(); knots.clear(); return out; }
        const auto index = static_cast<Ephemeris::Body>(body->body);
        for (TrajectoryForecast::Knot& k : knots)
        {
            CartesianState b;
            p.BodyState(index, jd0 + (k.time - time) / Day, b);
            std::copy(b.r, b.r + 3, k.b);
            std::copy(b.v, b.v + 3, k.bv);
        }
        for (TrajectoryForecast::Sample& q : samples)
        {
            double b[3];
            Ephemeris::Centric(static_cast<Ephemeris::Body>(list[0].body), index, jd0 + (q.time - time) / Day, b);
            for (int k = 0; k < 3; ++k) q.rel[k] = q.r[k] - b[k];
            out.extent = std::max(out.extent, Len(q.r));
        }
        out.enter = out.exit = closest;
        while (out.enter > 0 && Len(samples[out.enter - 1].rel) < body->soi) --out.enter;
        while (out.exit + 1 < samples.size() && Len(samples[out.exit + 1].rel) < body->soi) ++out.exit;

        // En yakın an: örneklerin en yakını, ardından N-cisim çözümü.
        out.closestTime = samples[closest].time;
        out.closestDistance = Len(samples[closest].rel);
        out.closestPassed = closest == 0;
        if (closest > 0 && closest + 1 < samples.size())
        {
            size_t step = 0;   // en yakın anı içeren adımdan N-cisimle kesin çözüm
            while (step + 1 < steps.size() && times[step + 1] < samples[closest - 1].time) ++step;
            const Orbital::Approach a = p.ClosestApproach(jd0 + (times[step] - time) / Day, steps[step], jd0 + (samples[closest + 1].time - time) / Day + 0.05, index);
            if (a.found && std::fabs((a.jd - jd0) * Day + time - out.closestTime) < 7200.0) { out.closestTime = time + (a.jd - jd0) * Day; out.closestDistance = a.distance; }
        }
        Ephemeris::Centric(static_cast<Ephemeris::Body>(list[0].body), index, jd0 + (out.closestTime - time) / Day, out.bodyAtClosest);
        out.center = list[0].entity->id;
        out.centerRadius = centerRadius;
        out.body = body->entity->id;
        out.bodyIndex = body->body;
        out.bodyRadius = body->radius;
        out.endTime = samples.back().time;
        out.endRadius = Len(samples.back().r);
        if (out.end == TrajectoryForecast::End::Periapsis)   // dönüşteki yerberi: son örneklerin en yakını
            for (size_t i = out.exit; i < samples.size(); ++i)
                if (Len(samples[i].r) < out.endRadius) { out.endRadius = Len(samples[i].r); out.endTime = samples[i].time; }
        // Dönüşteki yerberi: yolun son durumundan (merkezin yakınında, bozucular önemsiz).
        out.returns = out.endTime > out.closestTime && (out.end == TrajectoryForecast::End::Periapsis
            || (out.end == TrajectoryForecast::End::Impact && Len(samples.back().r) < 2.0 * centerRadius));
        if (out.returns) out.returnPeriapsis = Orbital::PeriapsisRadius(steps.back(), list[0].gm);
        out.planned = planned;
        out.impulseTime = planned ? impulse.time : -1.0;
        out.burning = planned && impulse.burning;
        out.valid = true;
        return out;
    }

    const TrajectoryForecast& TrajectoryForecaster::Update(const Scene& scene, const Entity* craft, double time, const ForecastImpulse& impulse)
    {
        CartesianState s;
        const Entity* center = CF::FindCenter(scene);
        if (!craft || !center || !scene.environment.celestialFrame || !InertialState(scene, *craft, CF::JulianDate(scene.environment, time), s))
        {
            m_forecast = TrajectoryForecast{};
            m_craft = InvalidEntity;
            return m_forecast;
        }
        const ForecastImpulse pending = impulse.time >= time ? impulse : ForecastImpulse{};
        const double dv[3] = { pending.dv[0] - m_impulse.dv[0], pending.dv[1] - m_impulse.dv[1], pending.dv[2] - m_impulse.dv[2] };
        bool stale = craft->id != m_craft || time < m_time || (pending.time < 0.0) != (m_impulse.time < 0.0);
        bool drifting = pending.time >= 0.0 && (Len(dv) > 1e-3 || std::fabs(pending.time - m_impulse.time) > 1.0);   // süren yanmada plan her çevrim küçülür
        if (!stale && m_forecast.valid)
        {
            // Araç öngörülen yolda mı?
            if (time > m_forecast.knots.back().time) stale = true;
            else
            {
                double d[3];
                m_forecast.Position(time, TrajectoryForecast::Path::Craft, d);
                for (int k = 0; k < 3; ++k) d[k] -= s.r[k];
                drifting = drifting || Len(d) > DriftLimit;
            }
            if (!m_forecast.closestPassed && time > m_forecast.closestTime) stale = true;
        }
        else if (!stale)
        {
            // Yakın geçiş yok: enerji değişince (itki) ya da saatte bir yeniden bakılır.
            const double energy = 0.5 * Dot(s.v, s.v) - Scene::GravitationalConstant * center->rigidBody->mass / Len(s.r);
            drifting = drifting || std::fabs(energy - m_energy) > 1e-3 * std::fabs(m_energy) || time - m_time > 3600.0;
        }
        if (drifting && ++m_wait >= 15) stale = true;   // itki sürerken saniyede birkaç kez
        if (!stale) return m_forecast;
        m_wait = 0;
        m_forecast = ForecastTrajectory(scene, *craft, time, pending);
        m_craft = craft->id;
        m_impulse = pending;
        m_time = time;
        m_energy = 0.5 * Dot(s.v, s.v) - Scene::GravitationalConstant * center->rigidBody->mass / Len(s.r);
        ++m_solves;
        return m_forecast;
    }
}
