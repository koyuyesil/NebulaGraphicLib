#include "TimeWarp.h"

#include "../Orbital/Kepler.h"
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
            if (!receding && periapsis < a.surfaceBound + minAltitude)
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
        // Yamalı konikler (yaklaşık yöntem; Curtis §8.5): her cisim, bulunduğu etki alanının sahibine göre Kepler
        // yörüngesinde ilerler; alt adım sonunda etkin cisim yeniden seçilir (sınır geçişi alt adım içinde kalır,
        // geçiş konumu hatası ≲ alt adımdaki yol). Etkin cisim merkezse ve tek alt adımsa sonuç eskisiyle aynıdır.
        const SceneEnvironment& env = scene.environment;
        const Entity* center = FindCenter(scene);
        if (!center) return false;
        const double jd0 = CelestialFrame::JulianDate(env, physics.GetDiagnostics().time);
        const Geometry::DVec3 c = center->transform.position;
        constexpr int MaxSubSteps = 4000;
        for (Entity& e : scene.Entities())
        {
            if (!e.active || !e.rigidBody || &e == center) continue;
            RigidBodyComponent& rb = *e.rigidBody;
            if (rb.kinematic || Landed(physics, e)) continue;   // gök cisimleri: CelestialFrame; yüzeydekiler yerinde
            double r[3] = { e.transform.position.x - c.x, e.transform.position.y - c.y, e.transform.position.z - c.z };
            double v[3] = { rb.velocity[0], rb.velocity[1], rb.velocity[2] };
            double t = 0.0;
            for (int step = 0; t < seconds; ++step)
            {
                if (step >= MaxSubSteps) return false;
                const double jd = jd0 + t / 86400.0;
                const std::vector<CelestialFrame::Attractor> list = CelestialFrame::Attractors(scene, jd);
                if (list.empty()) return false;
                const CelestialFrame::Attractor& a = list[static_cast<size_t>(CelestialFrame::DominantAttractor(list, r))];
                const double rr[3] = { r[0] - a.r[0], r[1] - a.r[1], r[2] - a.r[2] };
                const double vr[3] = { v[0] - a.v[0], v[1] - a.v[1], v[2] - a.v[2] };
                const CelestialFrame::FrameState f0 = CelestialFrame::FrameAt(env, jd);
                Kepler::State s0, s1;
                CelestialFrame::LocalToInertial(f0, rr, vr, s0.r, s0.v);
                // Alt adım: tek çekici cisim (merkez, başka çekici yok) → tümü; yoksa göreli yolun %2'si (etki alanı geçişi).
                double h = seconds - t;
                if (list.size() > 1)
                {
                    const double speed = std::sqrt(Dot(s0.v, s0.v)), dist = std::sqrt(Dot(s0.r, s0.r));
                    if (speed > 0.0) h = std::min(h, std::max(1.0, 0.02 * dist / speed));
                }
                if (!Kepler::Propagate(a.gm, s0, h, s1)) return false;
                const double jd1 = jd0 + (t + h) / 86400.0;
                double ar[3], av[3];
                if (!CelestialFrame::AttractorState(scene, a, jd1, ar, av)) return false;
                double r1[3], v1[3];
                CelestialFrame::InertialToLocal(CelestialFrame::FrameAt(env, jd1), s1.r, s1.v, r1, v1);
                for (int k = 0; k < 3; ++k) { r[k] = ar[k] + r1[k]; v[k] = av[k] + v1[k]; }
                t += h;
            }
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
