#include "PhysicsWorld.h"

#include <cmath>

namespace Nebula
{
    namespace
    {
        int BodyFlags(const RigidBodyComponent& rb)
        {
            return (rb.useGravity ? 1 : 0) | (rb.mutualGravity ? 2 : 0) | (rb.kinematic ? 4 : 0);
        }
    }

    void PhysicsWorld::Reset()
    {
        m_accumulator = 0.0;
        m_diagnostics = PhysicsDiagnostics{};
        m_baselineDirty = true;
        m_lastBodyCount = -1;
    }

    int PhysicsWorld::Update(Scene& scene, double frameSeconds)
    {
        const SceneEnvironment& env = scene.environment;
        const double h = env.fixedTimeStep > 1e-6 ? env.fixedTimeStep : 1e-6;
        m_accumulator += frameSeconds * (env.timeScale > 0.0 ? env.timeScale : 0.0);
        int steps = 0;
        const int maxSteps = env.maxSubSteps > 0 ? env.maxSubSteps : 1;
        while (m_accumulator >= h && steps < maxSteps)
        {
            Step(scene);
            m_accumulator -= h;
            ++steps;
        }
        // Adım sınırı aşıldıysa kalan süre atılır: simülasyon gerçek zamandan yavaş akar, ama her adım aynı
        // h ile atıldığı için sonuç değişmez (yalnızca oynatma hızı düşer).
        m_diagnostics.fellBehind = m_accumulator >= h;
        if (m_diagnostics.fellBehind) m_accumulator = 0.0;
        return steps;
    }

    void PhysicsWorld::Gather(Scene& scene)
    {
        m_bodies.clear();
        for (Entity& e : scene.Entities())
        {
            if (!e.active || !e.rigidBody) continue;
            RigidBodyComponent& rb = *e.rigidBody;
            const Geometry::Vec3& p = e.transform.position;
            const bool moved = p.x != rb.writtenPosition.x || p.y != rb.writtenPosition.y || p.z != rb.writtenPosition.z;
            if (!rb.simSynced || moved)
            {
                rb.simPosition[0] = p.x; rb.simPosition[1] = p.y; rb.simPosition[2] = p.z;
                rb.writtenPosition = p;
                rb.simSynced = true;
                m_baselineDirty = true;
            }
            if (rb.velocity[0] != rb.writtenVelocity[0] || rb.velocity[1] != rb.writtenVelocity[1] ||
                rb.velocity[2] != rb.writtenVelocity[2] || rb.mass != rb.writtenMass || BodyFlags(rb) != rb.writtenFlags)
            {
                m_baselineDirty = true;
            }

            Body b;
            b.entity = &e;
            for (int k = 0; k < 3; ++k) { b.x[k] = rb.simPosition[k]; b.v[k] = rb.velocity[k]; }
            b.m = rb.mass > 0.0 ? rb.mass : 0.0;
            b.dynamic = !rb.kinematic;
            b.uniform = rb.useGravity;
            b.mutual = rb.mutualGravity;
            m_bodies.push_back(b);
        }
        if (static_cast<int>(m_bodies.size()) != m_lastBodyCount) m_baselineDirty = true;
        m_lastBodyCount = static_cast<int>(m_bodies.size());
    }

    void PhysicsWorld::ComputeAccelerations(const SceneEnvironment& env, bool next)
    {
        const size_t n = m_bodies.size();
        for (Body& b : m_bodies)
        {
            double* a = next ? b.a1 : b.a;
            for (int k = 0; k < 3; ++k) a[k] = b.uniform ? env.gravity[k] : 0.0;
        }
        if (!env.mutualGravity) return;
        const double G = Scene::GravitationalConstant;
        for (size_t i = 0; i < n; ++i)
        {
            Body& bi = m_bodies[i];
            if (!bi.mutual) continue;
            for (size_t j = i + 1; j < n; ++j)
            {
                Body& bj = m_bodies[j];
                if (!bj.mutual) continue;
                const double d[3] = { bj.x[0] - bi.x[0], bj.x[1] - bi.x[1], bj.x[2] - bi.x[2] };
                const double r2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
                if (r2 <= 0.0) continue; // çakışık nokta kütleler: kuvvet tanımsız
                const double invR3 = 1.0 / (r2 * std::sqrt(r2));
                double* ai = next ? bi.a1 : bi.a;
                double* aj = next ? bj.a1 : bj.a;
                for (int k = 0; k < 3; ++k)
                {
                    ai[k] += G * bj.m * d[k] * invR3;   // Newton'un 3. yasası: eşit ve zıt kuvvetler
                    aj[k] -= G * bi.m * d[k] * invR3;
                }
            }
        }
    }

    void PhysicsWorld::Step(Scene& scene)
    {
        const SceneEnvironment& env = scene.environment;
        const double h = env.fixedTimeStep > 1e-6 ? env.fixedTimeStep : 1e-6;
        Gather(scene);
        if (m_baselineDirty) Measure(env); // değişiklikten sonraki ilk durum yeni ölçüm başlangıcıdır

        // Hız-Verlet: x(t+h) = x + v h + a h²/2;  v(t+h) = v + (a(t) + a(t+h)) h / 2.
        ComputeAccelerations(env, false);
        for (Body& b : m_bodies)
        {
            for (int k = 0; k < 3; ++k)
                b.x[k] += b.v[k] * h + (b.dynamic ? 0.5 * b.a[k] * h * h : 0.0);
        }
        ComputeAccelerations(env, true);
        for (Body& b : m_bodies)
        {
            if (b.dynamic)
                for (int k = 0; k < 3; ++k) b.v[k] += 0.5 * (b.a[k] + b.a1[k]) * h;

            RigidBodyComponent& rb = *b.entity->rigidBody;
            for (int k = 0; k < 3; ++k)
            {
                rb.simPosition[k] = b.x[k];
                rb.velocity[k] = b.v[k];
                rb.writtenVelocity[k] = b.v[k];
            }
            rb.writtenMass = rb.mass;
            rb.writtenFlags = BodyFlags(rb);
            Geometry::Vec3& p = b.entity->transform.position;
            p = { static_cast<float>(b.x[0]), static_cast<float>(b.x[1]), static_cast<float>(b.x[2]) };
            rb.writtenPosition = p;
        }

        m_diagnostics.time += h;
        ++m_diagnostics.steps;
        Measure(env);
    }

    void PhysicsWorld::Measure(const SceneEnvironment& env)
    {
        double kinetic = 0.0, potential = 0.0;
        double momentum[3] = { 0, 0, 0 };
        bool conserved = true;
        const double G = Scene::GravitationalConstant;
        for (size_t i = 0; i < m_bodies.size(); ++i)
        {
            const Body& b = m_bodies[i];
            if (b.dynamic)
            {
                kinetic += 0.5 * b.m * (b.v[0] * b.v[0] + b.v[1] * b.v[1] + b.v[2] * b.v[2]);
                for (int k = 0; k < 3; ++k) momentum[k] += b.m * b.v[k];
                if (b.uniform) potential -= b.m * (env.gravity[0] * b.x[0] + env.gravity[1] * b.x[1] + env.gravity[2] * b.x[2]);
            }
            if (!env.mutualGravity || !b.mutual) continue;
            if (!b.dynamic && b.m > 0.0) conserved = false;
            for (size_t j = i + 1; j < m_bodies.size(); ++j)
            {
                const Body& c = m_bodies[j];
                if (!c.mutual) continue;
                const double d[3] = { c.x[0] - b.x[0], c.x[1] - b.x[1], c.x[2] - b.x[2] };
                const double r = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                if (r > 0.0) potential -= G * b.m * c.m / r;
            }
        }
        // Sahne yerçekimi değişirse potansiyelin sıfır noktası ve kuvvetler değişir: ölçüm yeniden başlar.
        if (env.gravity[0] != m_lastGravity[0] || env.gravity[1] != m_lastGravity[1] || env.gravity[2] != m_lastGravity[2] ||
            env.mutualGravity != m_lastMutual)
        {
            m_baselineDirty = true;
            for (int k = 0; k < 3; ++k) m_lastGravity[k] = env.gravity[k];
            m_lastMutual = env.mutualGravity;
        }

        m_diagnostics.kineticEnergy = kinetic;
        m_diagnostics.potentialEnergy = potential;
        for (int k = 0; k < 3; ++k) m_diagnostics.momentum[k] = momentum[k];
        m_diagnostics.bodyCount = static_cast<int>(m_bodies.size());
        m_diagnostics.energyConserved = conserved;
        m_diagnostics.energyValid = !m_bodies.empty();
        if (m_baselineDirty)
        {
            m_diagnostics.baselineEnergy = kinetic + potential;
            m_diagnostics.baselineTime = m_diagnostics.time;
            m_baselineDirty = false;
        }
    }
}
