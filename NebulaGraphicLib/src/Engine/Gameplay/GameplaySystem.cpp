#include "GameplaySystem.h"

#include "../Physics/PhysicsWorld.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace
    {
        double Dot3(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

        // Yukarı yön: yerçekimine zıt birim vektör (yerçekimi yoksa +Y).
        void UpDirection(const SceneEnvironment& env, double up[3])
        {
            const double g = std::sqrt(Dot3(env.gravity, env.gravity));
            if (g > 0.0) for (int k = 0; k < 3; ++k) up[k] = -env.gravity[k] / g;
            else { up[0] = 0.0; up[1] = 1.0; up[2] = 0.0; }
        }

        double MaxAbsScale(const TransformComponent& t)
        {
            return std::max({ std::fabs(static_cast<double>(t.scale.x)), std::fabs(static_cast<double>(t.scale.y)),
                std::fabs(static_cast<double>(t.scale.z)) });
        }

        void Position(const Entity& e, double p[3])
        {
            // Rijit cisimde fiziğin çift duyarlıklı konumu (Transform ile eşleşiyorsa) daha doğrudur.
            if (e.rigidBody && e.rigidBody->simSynced && e.rigidBody->writtenPosition.x == e.transform.position.x &&
                e.rigidBody->writtenPosition.y == e.transform.position.y && e.rigidBody->writtenPosition.z == e.transform.position.z)
            {
                for (int k = 0; k < 3; ++k) p[k] = e.rigidBody->simPosition[k];
                return;
            }
            p[0] = e.transform.position.x; p[1] = e.transform.position.y; p[2] = e.transform.position.z;
        }
    }

    bool GameplaySystem::HasGameplay(const Scene& scene)
    {
        for (const Entity& e : scene.Entities())
            if (e.active && (e.playerController || e.pickup || e.trigger || e.vehicle || e.combat || (e.script && e.script->enabled))) return true;
        return false;
    }

    void GameplaySystem::FinishLevel(bool success, const std::string& message)
    {
        if (Ended()) return;
        if (success) m_state.finished = true;
        else m_state.failed = true;
        m_state.message = message;
    }

    void GameplaySystem::UpdateTriggers(Scene& scene)
    {
        m_triggerEvents.clear();
        for (const Entity& t : scene.Entities())
        {
            if (!t.active || !t.trigger || m_spent.count(t.id)) continue;
            const TriggerComponent& tc = *t.trigger;
            double c[3];
            Position(t, c);
            const double h[3] = { std::fabs(tc.halfExtents[0] * t.transform.scale.x), std::fabs(tc.halfExtents[1] * t.transform.scale.y),
                std::fabs(tc.halfExtents[2] * t.transform.scale.z) };
            for (const Entity& o : scene.Entities())
            {
                if (&o == &t || !o.active) continue;
                if (tc.target.empty() ? !o.rigidBody : o.name != tc.target) continue;
                double p[3];
                Position(o, p);
                const double r = o.collider && o.collider->shape == ColliderShape::Sphere ? ColliderWorldRadius(o) : 0.0;
                // Küre-AABB: kutunun küre merkezine en yakın noktası ile merkez arası uzaklık ≤ r (Ericson §5.2.5).
                double d2 = 0.0;
                for (int k = 0; k < 3; ++k)
                {
                    const double q = std::clamp(p[k], c[k] - h[k], c[k] + h[k]);
                    d2 += (p[k] - q) * (p[k] - q);
                }
                const bool inside = d2 <= r * r;
                const auto key = std::make_pair(t.id, o.id);
                if (inside && !m_inside.count(key))
                {
                    m_inside.insert(key);
                    m_triggerEvents.push_back({ t.id, o.id });
                    if (tc.action == TriggerAction::Win) FinishLevel(true, tc.message);
                    else if (tc.action == TriggerAction::Lose) FinishLevel(false, tc.message);
                    if (tc.once) { m_spent.insert(t.id); break; }
                }
                else if (!inside) m_inside.erase(key);
            }
        }
    }

    EntityId GameplaySystem::CameraTarget(const Scene& scene)
    {
        for (const Entity& e : scene.Entities())
            if (e.active && e.playerController && e.playerController->enabled && e.playerController->cameraFollows) return e.id;
        // Motorun sürdüğü araç (VehicleComponent): önce kokpitli (insanın uçurduğu), yoksa ilk etkin araç.
        for (const Entity& e : scene.Entities())
            if (e.active && e.vehicle && e.cockpit && !e.vehicle->holdLvlh) return e.id;
        for (const Entity& e : scene.Entities())
            if (e.active && e.vehicle && !e.vehicle->holdLvlh) return e.id;
        return InvalidEntity;
    }

    bool GameplaySystem::IsGrounded(const Scene& scene, const Entity& body, double tolerance)
    {
        if (!body.collider || body.collider->shape != ColliderShape::Sphere) return false;
        double up[3];
        UpDirection(scene.environment, up);
        double p[3];
        Position(body, p);
        const double r = ColliderWorldRadius(body);
        constexpr double MinCos = 0.5; // 60°: daha dik yüzey duvar sayılır
        for (const Entity& other : scene.Entities())
        {
            if (&other == &body || !other.active || !other.collider) continue;
            double q[3];
            Position(other, q);
            const double d[3] = { p[0] - q[0], p[1] - q[1], p[2] - q[2] };
            if (other.collider->shape == ColliderShape::Plane)
            {
                double n[3];
                ColliderPlaneNormal(other.transform, n);
                const double gap = Dot3(d, n) - r;
                if (gap <= tolerance && gap >= -r && Dot3(n, up) >= MinCos) return true;
            }
            else
            {
                const double distance = std::sqrt(Dot3(d, d));
                if (distance <= 0.0) continue;
                const double gap = distance - r - ColliderWorldRadius(other);
                if (gap <= tolerance && Dot3(d, up) / distance >= MinCos) return true;
            }
        }
        return false;
    }

    void GameplaySystem::Begin(Scene& scene)
    {
        m_state = GameplayState{};
        m_state.started = true;
        m_spawn.clear();
        for (const Entity& e : scene.Entities())
        {
            if (e.pickup && e.active) ++m_state.totalPickups;
            if (e.playerController) m_spawn[e.id] = e.transform.position;
        }
    }

    void GameplaySystem::ClearForces(Scene& scene)
    {
        for (Entity& e : scene.Entities())
            if (e.rigidBody) e.rigidBody->externalForce[0] = e.rigidBody->externalForce[1] = e.rigidBody->externalForce[2] = 0.0;
    }

    void GameplaySystem::PrePhysics(Scene& scene, const GameInput& input, double dt)
    {
        (void)dt;
        if (!m_state.started) Begin(scene);
        double up[3];
        UpDirection(scene.environment, up);

        double mx = input.moveX, mz = input.moveZ;
        const double length = std::sqrt(mx * mx + mz * mz);
        if (length > 1.0) { mx /= length; mz /= length; }

        m_state.player = InvalidEntity;
        m_state.grounded = false;
        for (Entity& e : scene.Entities())
        {
            if (!e.rigidBody) continue;
            RigidBodyComponent& rb = *e.rigidBody;
            rb.externalForce[0] = rb.externalForce[1] = rb.externalForce[2] = 0.0;
            if (!e.active || !e.playerController || !e.playerController->enabled || rb.kinematic) continue;
            const PlayerControllerComponent& pc = *e.playerController;
            if (m_state.player == InvalidEntity) m_state.player = e.id;

            // Yatay itme kuvveti (yerçekimine dik düzlemde; düzgün alan +Y'ye zıt varsayılır).
            rb.externalForce[0] = pc.moveForce * mx;
            rb.externalForce[2] = pc.moveForce * mz;

            const bool grounded = IsGrounded(scene, e);
            if (e.id == m_state.player) m_state.grounded = grounded;
            if (input.jumpPressed && grounded && rb.mass > 0.0)
            {
                // Dürtü J: Δv = J / m (yukarı yönde). Yere doğru hız bileşeni varsa önce sıfırlanmaz: dürtü fizikseldir.
                const double dv = pc.jumpImpulse / rb.mass;
                for (int k = 0; k < 3; ++k) rb.velocity[k] += dv * up[k];
            }
        }
    }

    void GameplaySystem::PostPhysics(Scene& scene, double dt)
    {
        if (!m_state.started) Begin(scene);
        for (Entity& player : scene.Entities())
        {
            if (!player.active || !player.playerController || !player.playerController->enabled) continue;

            // Düşme sınırı (oyun kuralı): başlangıç konumuna dön, hız sıfır.
            if (player.transform.position.y < player.playerController->respawnHeight)
            {
                const auto spawn = m_spawn.find(player.id);
                if (spawn != m_spawn.end()) player.transform.position = spawn->second;
                if (player.rigidBody)
                {
                    RigidBodyComponent& rb = *player.rigidBody;
                    rb.velocity[0] = rb.velocity[1] = rb.velocity[2] = 0.0;
                    rb.simSynced = false;
                }
                ++m_state.respawns;
            }

            // Toplanabilirler: oyuncunun küresi ile tetik küresi örtüşürse toplanır.
            double p[3];
            Position(player, p);
            const double rp = player.collider ? ColliderWorldRadius(player) : 0.5 * MaxAbsScale(player.transform);
            for (Entity& item : scene.Entities())
            {
                if (!item.active || !item.pickup) continue;
                double q[3];
                Position(item, q);
                const double d[3] = { p[0] - q[0], p[1] - q[1], p[2] - q[2] };
                const double reach = rp + std::fabs(static_cast<double>(item.pickup->radius)) * MaxAbsScale(item.transform);
                if (Dot3(d, d) <= reach * reach)
                {
                    item.active = false;
                    m_state.score += item.pickup->value;
                    ++m_state.collected;
                }
            }
        }
        UpdateTriggers(scene);
        if (!Ended())
        {
            m_state.time += dt;
            if (m_state.totalPickups > 0 && m_state.collected >= m_state.totalPickups) FinishLevel(true, "Tüm halkalar toplandı!");
        }
    }
}
