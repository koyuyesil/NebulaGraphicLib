#include "TimeWarp.h"

#include "../Orbital/Kepler.h"
#include "CelestialFrame.h"
#include "Ephemeris.h"
#include "PhysicsWorld.h"

#include <algorithm>
#include <cmath>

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
            const std::string& name = scene.environment.gravityFrame;
            if (name.empty()) return nullptr;
            for (const Entity& e : scene.Entities())
                if (e.active && e.name == name && e.rigidBody && e.rigidBody->mutualGravity && e.rigidBody->mass > 0.0) return &e;
            return nullptr;
        }

        // Merkez cismin arazisinin üst sınırı (m): kabartma haritası 16 bitlik olduğundan reliefBase + 65535·reliefScale;
        // haritasızsa küre yarıçapı.
        double SurfaceBound(const Entity& center)
        {
            if (!center.collider) return 0.0;
            const ColliderComponent& c = *center.collider;
            const Geometry::Vec3& s = center.transform.scale;
            const double scale = std::max({ std::fabs(s.x), std::fabs(s.y), std::fabs(s.z) });
            if (!c.reliefMap.empty()) return std::max(c.reliefBase + 65535.0 * c.reliefScale, double(c.radius) * scale);
            return double(c.radius) * scale;
        }

        // Çerçevenin eylemsiz (J2000) eksenlere dönüşümü ve açısal hızı jd anında.
        struct FrameState
        {
            double toLocal[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
            double omega[3] = { 0, 0, 0 };
        };

        FrameState FrameAt(const SceneEnvironment& env, double jd)
        {
            FrameState f;
            if (!env.celestialFrame) return f;
            const CelestialFrame::Site site = CelestialFrame::MoonSite(jd, env.siteLatitudeDeg, env.siteLongitudeDeg);
            std::copy(site.toLocal, site.toLocal + 9, f.toLocal);
            double omegaDot[3];
            CelestialFrame::MoonSiteRotation(jd, env.siteLatitudeDeg, env.siteLongitudeDeg, f.omega, omegaDot);
            return f;
        }

        void ToInertial(const double m[9], const double v[3], double out[3])   // mᵀ v
        {
            for (int k = 0; k < 3; ++k) out[k] = m[k] * v[0] + m[3 + k] * v[1] + m[6 + k] * v[2];
        }
        void ToLocal(const double m[9], const double v[3], double out[3])      // m v
        {
            for (int k = 0; k < 3; ++k) out[k] = m[k * 3] * v[0] + m[k * 3 + 1] * v[1] + m[k * 3 + 2] * v[2];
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

    void TimeWarp::Decrease()
    {
        if (m_level > 0) --m_level;
        m_notice.clear();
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
        const double mu = Scene::GravitationalConstant * center->rigidBody->mass;
        const double minRadius = SurfaceBound(*center) + minAltitude;
        // Etki alanı (Laplace): r_SOI = a (m/M)^(2/5); gök çerçevesinde Ay–Dünya, yoksa sınırsız.
        double soi = 1e300;
        if (env.celestialFrame)
        {
            double earth[3];
            Ephemeris::MoonCentric(Ephemeris::Body::Earth, CelestialFrame::JulianDate(env, physics.GetDiagnostics().time), earth);
            soi = std::sqrt(Dot(earth, earth)) * std::pow(mu / Ephemeris::Info(Ephemeris::Body::Earth).gm, 0.4);
        }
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
            const double r[3] = { e.transform.position.x - c.x, e.transform.position.y - c.y, e.transform.position.z - c.z };
            double wr[3], v[3];
            Cross(env.frameOmega, r, wr);
            for (int k = 0; k < 3; ++k) v[k] = rb.velocity[k] + wr[k];   // eylemsiz hız (yerel eksenlerde)
            double hv[3];
            Cross(r, v, hv);
            const double rn = std::sqrt(Dot(r, r)), v2 = Dot(v, v), h2 = Dot(hv, hv);
            const double energy = 0.5 * v2 - mu / rn;
            const double ecc = std::sqrt(std::max(0.0, 1.0 + 2.0 * energy * h2 / (mu * mu)));
            const double periapsis = h2 / (mu * (1.0 + ecc));
            if (periapsis < minRadius) return fail(e.name + ": yörünge yüzeye yakın geçiyor (uçuşta)");
            if (ecc >= 1.0 || h2 / (mu * (1.0 - ecc)) > soi) return fail(e.name + ": yörünge etki alanının dışına çıkıyor");
        }
        return true;
    }

    bool TimeWarp::AdvanceRails(Scene& scene, PhysicsWorld& physics, double seconds)
    {
        const SceneEnvironment& env = scene.environment;
        const Entity* center = FindCenter(scene);
        if (!center) return false;
        const double mu = Scene::GravitationalConstant * center->rigidBody->mass;
        const double jd0 = CelestialFrame::JulianDate(env, physics.GetDiagnostics().time);
        const FrameState f0 = FrameAt(env, jd0), f1 = FrameAt(env, jd0 + seconds / 86400.0);
        const Geometry::DVec3 c = center->transform.position;
        for (Entity& e : scene.Entities())
        {
            if (!e.active || !e.rigidBody || &e == center) continue;
            RigidBodyComponent& rb = *e.rigidBody;
            if (rb.kinematic || Landed(physics, e)) continue;   // gök cisimleri: CelestialFrame; yüzeydekiler yerinde
            const double r[3] = { e.transform.position.x - c.x, e.transform.position.y - c.y, e.transform.position.z - c.z };
            double wr[3], v[3];
            Cross(f0.omega, r, wr);
            for (int k = 0; k < 3; ++k) v[k] = rb.velocity[k] + wr[k];
            Kepler::State s0, s1;
            ToInertial(f0.toLocal, r, s0.r);
            ToInertial(f0.toLocal, v, s0.v);
            if (!Kepler::Propagate(mu, s0, seconds, s1)) return false;
            double r1[3], v1[3], w1[3];
            ToLocal(f1.toLocal, s1.r, r1);
            ToLocal(f1.toLocal, s1.v, v1);
            Cross(f1.omega, r1, w1);
            const Geometry::DVec3 p{ c.x + r1[0], c.y + r1[1], c.z + r1[2] };
            e.transform.position = p;
            rb.writtenPosition = p;
            for (int k = 0; k < 3; ++k)
            {
                rb.simPosition[k] = r1[k] + (k == 0 ? c.x : k == 1 ? c.y : c.z);
                rb.velocity[k] = v1[k] - w1[k];
                rb.writtenVelocity[k] = rb.velocity[k];
            }
        }
        physics.AdvanceClock(seconds);
        return true;
    }

    int TimeWarp::Advance(Scene& scene, PhysicsWorld& physics, double frameSeconds)
    {
        const double dt = std::clamp(frameSeconds, 0.0, 0.1);   // takılan kareden sonra ray sıçramasını sınırlar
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
            m_notice = "Ray kademesinden çıkıldı: " + (why.empty() ? std::string("Kepler çözümü yakınsamadı") : why);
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
