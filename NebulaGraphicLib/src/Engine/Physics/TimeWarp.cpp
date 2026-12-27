#include "TimeWarp.h"

#include "../Orbital/Kepler.h"
#include "../Orbital/NBodyPropagator.h"
#include "CelestialFrame.h"
#include "Ephemeris.h"
#include "PhysicsWorld.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Nebula
{
    namespace
    {
        constexpr double RestingSpeed = 0.05;   // m/s: yüzeyde duran araç sayılma sınırı (kalıcı temasla birlikte)

        double Dot(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        void Cross(const double* a, const double* b, double* o)
        {
            o[0] = a[1] * b[2] - a[2] * b[1];
            o[1] = a[2] * b[0] - a[0] * b[2];
            o[2] = a[0] * b[1] - a[1] * b[0];
        }

        const Entity* FindCenter(const Scene& scene)
        {
            const Entity* c = CelestialFrame::FindCenter(scene);
            return c && c->rigidBody->mutualGravity ? c : nullptr;
        }

        // Koni üzerinde merkeze yaklaşırken radius uzaklığına inişe kalan süre (s); Kepler denklemi (Curtis §3.4 elips, §3.6 hiperbol).
        // rn > radius ve yerberi < radius olmalı. Parabole çok yakın yolda 0 (güvenli yan: ray reddedilir).
        double TimeToRadius(double gm, double rn, double radial, double energy, double ecc, double radius)
        {
            constexpr double Pi = 3.14159265358979323846;
            if (std::fabs(ecc - 1.0) < 1e-9 || energy == 0.0 || rn <= radius) return 0.0;
            const double a = -gm / (2.0 * energy), n = std::sqrt(gm / std::fabs(a * a * a));
            if (energy < 0.0)
            {
                const auto mean = [&](double r, bool inbound) {
                    const double E = std::acos(std::clamp((1.0 - r / a) / ecc, -1.0, 1.0));
                    const double M = E - ecc * std::sin(E);
                    return inbound ? 2.0 * Pi - M : M;
                };
                return std::fmod(mean(radius, true) - mean(rn, radial < 0.0) + 2.0 * Pi, 2.0 * Pi) / n;
            }
            const auto mean = [&](double r) { const double F = std::acosh(std::max(1.0, (1.0 - r / a) / ecc)); return ecc * std::sinh(F) - F; };
            return radial < 0.0 ? (mean(rn) - mean(radius)) / n : HUGE_VAL;
        }

        bool Landed(const PhysicsWorld& physics, const Entity& e)
        {
            const double* v = e.rigidBody->velocity;
            return physics.IsResting(e.id) && std::sqrt(Dot(v, v)) < RestingSpeed;
        }
    }

    void TimeWarp::Reset()
    {
        m_level = 0;
        m_effectiveRate = 1.0;
        m_notice.clear();
    }

    void TimeWarp::Decrease(const char* why)
    {
        if (m_level > 0) --m_level;
        m_notice = why ? why : "";
    }

    void TimeWarp::Increase(const Scene& scene, const PhysicsWorld& physics)
    {
        if (m_level + 1 >= LevelCount) return;
        if (m_level + 1 >= FirstRailsLevel)
        {
            std::string why;
            if (!RailsAllowed(scene, physics, &why))
            {
                m_notice = "Ray kademesi kullanılamaz: " + why;
                return;
            }
        }
        ++m_level;
        m_notice.clear();
    }

    bool TimeWarp::RailsAllowed(const Scene& scene, const PhysicsWorld& physics, std::string* reason) const
    {
        auto fail = [&](const std::string& why) { if (reason) *reason = why; return false; };
        const SceneEnvironment& env = scene.environment;
        const Entity* center = FindCenter(scene);
        if (!center) return fail("kütleli referans cismi (gravityFrame) yok");
        const bool rotating = env.frameOmega[0] != 0.0 || env.frameOmega[1] != 0.0 || env.frameOmega[2] != 0.0;
        if (rotating && !env.celestialFrame) return fail("dönme modeli olmayan dönen çerçeve");
        const double jd = CelestialFrame::JulianDate(env, physics.GetDiagnostics().time);
        const std::vector<CelestialFrame::Attractor> attractors = CelestialFrame::Attractors(scene, jd);
        const double g2 = env.gravity[0] * env.gravity[0] + env.gravity[1] * env.gravity[1] + env.gravity[2] * env.gravity[2];
        const Geometry::DVec3 c = center->transform.position;
        for (const Entity& e : scene.Entities())
        {
            if (!e.active || !e.rigidBody || &e == center) continue;
            const RigidBodyComponent& rb = *e.rigidBody;
            if (rb.kinematic)
            {
                if (!e.celestial && Dot(rb.velocity, rb.velocity) > 0.0) return fail(e.name + ": hareketli kinematik cisim");
                continue;
            }
            if (Dot(rb.externalForce, rb.externalForce) > 0.0) return fail(e.name + ": itki var");
            if (rb.useGravity && g2 > 0.0) return fail(e.name + ": düzgün yerçekimi alanında");
            if (rb.drag > 0.0 && env.mode == SimulationMode::Game) return fail(e.name + ": hava direnci");
            if (Landed(physics, e)) continue;
            if (!rb.mutualGravity) return fail(e.name + ": kütleçekimine kapalı cisim");
            // Etkin cisme (etki alanı) göre iki cisim yörüngesi; yeriberi yüzeye yakınsa fizik adımları gerekir.
            const double r[3] = { e.transform.position.x - c.x, e.transform.position.y - c.y, e.transform.position.z - c.z };
            const CelestialFrame::Attractor& a = attractors[static_cast<size_t>(CelestialFrame::DominantAttractor(attractors, r))];
            const double rr[3] = { r[0] - a.r[0], r[1] - a.r[1], r[2] - a.r[2] };
            double wr[3], v[3];
            Cross(env.frameOmega, rr, wr);
            for (int k = 0; k < 3; ++k) v[k] = rb.velocity[k] - a.v[k] + wr[k];   // eylemsiz göreli hız (yerel eksenlerde)
            double hv[3];
            Cross(rr, v, hv);
            const double rn = std::sqrt(Dot(rr, rr)), v2 = Dot(v, v), h2 = Dot(hv, hv);
            const double energy = 0.5 * v2 - a.gm / rn;
            const double ecc = std::sqrt(std::max(0.0, 1.0 + 2.0 * energy * h2 / (a.gm * a.gm)));
            const double periapsis = h2 / (a.gm * (1.0 + ecc));
            // Yeriberi geçmişte kalmış kaçış/çıkış yolu (uzaklaşan hiperbol) yüzeye inmez.
            const bool receding = ecc >= 1.0 && Dot(rr, v) > 0.0;
            // Yüzeye inen yolda da oraya varışa daha uzun süre varsa ray güvenlidir (ör. Ay yolunda Ay'ın çekimi yerberiyi
            // atmosferin içine indirir ama araç günlerce uzaktadır). Pay: en az 600 s ve kademenin iki en uzun karesi.
            const double lowest = a.surfaceBound + minAltitude;
            const double margin = std::max(minTimeToSurface, 2.0 * MaxFrameSeconds * std::max(Rate(), Levels[FirstRailsLevel]));
            if (!receding && periapsis < lowest && TimeToRadius(a.gm, rn, Dot(rr, v), energy, ecc, lowest) < margin)
            {
                char text[160];
                std::snprintf(text, sizeof(text), ": yörünge %s yüzeyine yakın geçiyor (yeriberi %.1f km, sınır %.1f km)", a.entity->name.c_str(),
                    (periapsis - a.radius) / 1000.0, (a.surfaceBound + minAltitude - a.radius) / 1000.0);
                return fail(e.name + text);
            }
        }
        return true;
    }

    bool TimeWarp::AdvanceRails(Scene& scene, PhysicsWorld& physics, double seconds)
    {
        // Tek çekici (yalnız merkez, J2 kapalı): iki cisim problemi, Kepler çözümü kesindir. Birden çok çekici ya da J2:
        // hareket denklemi uyarlamalı adımlı Dormand–Prince 5(4) ile tümlenir (Orbital/NBodyPropagator); kuvvet modeli
        // PhysicsWorld ile aynıdır (sahnedeki kütleler, gelgit, J2), yalnız araçların birbirini çekmesi yoktur.
        const SceneEnvironment& env = scene.environment;
        const Entity* center = FindCenter(scene);
        if (!center) return false;
        const double jd0 = CelestialFrame::JulianDate(env, physics.GetDiagnostics().time);
        const Geometry::DVec3 c = center->transform.position;
        const std::vector<CelestialFrame::Attractor> list = CelestialFrame::Attractors(scene, jd0);
        if (list.empty()) return false;
        const bool nBody = env.celestialFrame && (list.size() > 1 || env.oblateness);
        const auto bodyOf = [](int index) { return static_cast<Ephemeris::Body>(index); };
        std::vector<Ephemeris::Body> others;
        for (size_t i = 1; i < list.size(); ++i) others.push_back(bodyOf(list[i].body));
        Orbital::NBodyPropagator propagator(nBody ? bodyOf(list[0].body) : Ephemeris::Body::Sun, others, 1e-11, 1e-4);
        if (nBody)
            for (const CelestialFrame::Attractor& a : list) propagator.SetGm(bodyOf(a.body), a.gm);
        propagator.SetOblateness(env.oblateness);
        const CelestialFrame::FrameState f0 = CelestialFrame::FrameAt(env, jd0), f1 = CelestialFrame::FrameAt(env, jd0 + seconds / 86400.0);
        for (Entity& e : scene.Entities())
        {
            if (!e.active || !e.rigidBody || &e == center) continue;
            RigidBodyComponent& rb = *e.rigidBody;
            if (rb.kinematic || Landed(physics, e)) continue;   // gök cisimleri: CelestialFrame; yüzeydekiler yerinde
            double r[3] = { e.transform.position.x - c.x, e.transform.position.y - c.y, e.transform.position.z - c.z };
            double v[3] = { rb.velocity[0], rb.velocity[1], rb.velocity[2] };
            Orbital::CartesianState s0, s1;
            CelestialFrame::LocalToInertial(f0, r, v, s0.r, s0.v);
            if (nBody)
            {
                s1 = s0;
                if (!propagator.PropagateSeconds(jd0, s1, seconds)) return false;
            }
            else
            {
                Kepler::State k0, k1;
                std::copy(s0.r, s0.r + 3, k0.r);
                std::copy(s0.v, s0.v + 3, k0.v);
                if (!Kepler::Propagate(list[0].gm, k0, seconds, k1)) return false;
                std::copy(k1.r, k1.r + 3, s1.r);
                std::copy(k1.v, k1.v + 3, s1.v);
            }
            CelestialFrame::InertialToLocal(f1, s1.r, s1.v, r, v);
            const Geometry::DVec3 p{ c.x + r[0], c.y + r[1], c.z + r[2] };
            e.transform.position = p;
            rb.writtenPosition = p;
            for (int k = 0; k < 3; ++k)
            {
                rb.simPosition[k] = r[k] + (k == 0 ? c.x : k == 1 ? c.y : c.z);
                rb.velocity[k] = v[k];
                rb.writtenVelocity[k] = rb.velocity[k];
            }
        }
        physics.AdvanceClock(seconds);
        return true;
    }

    int TimeWarp::Advance(Scene& scene, PhysicsWorld& physics, double frameSeconds)
    {
        const double dt = std::clamp(frameSeconds, 0.0, MaxFrameSeconds);   // takılan kareden sonra ray sıçramasını sınırlar
        const double scale = scene.environment.timeScale > 0.0 ? scene.environment.timeScale : 0.0;
        if (OnRails())
        {
            std::string why;
            if (RailsAllowed(scene, physics, &why) && AdvanceRails(scene, physics, dt * scale * Rate()))
            {
                m_effectiveRate = scale * Rate();
                return 0;
            }
            m_level = FirstRailsLevel - 1;
            m_notice = "Ray kademesinden çıkıldı: " + (why.empty() ? std::string("yörünge çözümü yakınsamadı") : why);
        }
        const double before = physics.GetDiagnostics().time;
        const int steps = physics.Update(scene, frameSeconds, Rate(), Rate() > 1.0 ? wallBudget : 0.0);
        if (frameSeconds > 0.0)
        {
            const double now = (physics.GetDiagnostics().time - before) / frameSeconds;
            m_effectiveRate += (now - m_effectiveRate) * 0.1;   // üstel ortalama (yalnız gösterge)
        }
        return steps;
    }
}
