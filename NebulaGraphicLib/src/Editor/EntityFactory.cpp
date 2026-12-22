#include "EntityFactory.h"

#include <algorithm>

namespace NebulaApp
{
    Nebula::EntityId CreateGroundEntity(Nebula::Scene& scene, float height)
    {
        Nebula::Entity& e = scene.CreateEntity("Zemin");
        e.transform.position = { 0.0f, height, 0.0f };
        e.transform.scale = { 20.0f, 1.0f, 20.0f };
        e.meshRenderer = Nebula::MeshRendererComponent{};
        e.meshRenderer->mesh = "Grid Plane";
        e.collider = Nebula::ColliderComponent{};
        e.collider->shape = Nebula::ColliderShape::Plane;
        return e.id;
    }

    namespace
    {
        void SetColor(Nebula::Entity& e, float r, float g, float b)
        {
            if (!e.meshRenderer) return;
            e.meshRenderer->useColor = true;
            e.meshRenderer->color[0] = r;
            e.meshRenderer->color[1] = g;
            e.meshRenderer->color[2] = b;
        }
    }

    Nebula::EntityId CreateWallEntity(Nebula::Scene& scene, const Nebula::Geometry::Vec3& position, float yawDeg, float width)
    {
        constexpr float Height = 1.5f;
        Nebula::Entity& e = scene.CreateEntity("Duvar");
        // Rx(90°) yerel +Y'yi +Z'ye çevirir (ızgara dikilir), ardından Ry(ψ) normali (sin ψ, 0, cos ψ) yapar.
        e.transform.position = { position.x, Height * 0.5f, position.z };
        e.transform.rotationDeg = { 90.0f, yawDeg, 0.0f };
        e.transform.scale = { width, 1.0f, Height };
        e.meshRenderer = Nebula::MeshRendererComponent{};
        e.meshRenderer->mesh = "Grid Plane";
        SetColor(e, 0.35f, 0.55f, 0.75f);
        e.collider = Nebula::ColliderComponent{};
        e.collider->shape = Nebula::ColliderShape::Plane;
        e.collider->restitution = 0.5;
        e.collider->friction = 0.2;
        return e.id;
    }

    Nebula::EntityId CreatePlayerEntity(Nebula::Scene& scene, const Nebula::Geometry::Vec3& position)
    {
        constexpr float Radius = 0.35f;
        Nebula::Entity& e = scene.CreateEntity("Oyuncu");
        e.transform.position = { position.x, std::max(position.y, Radius), position.z };
        e.transform.scale = { Radius, Radius, Radius };
        e.meshRenderer = Nebula::MeshRendererComponent{};
        e.meshRenderer->mesh = "Ico Sphere";
        SetColor(e, 1.0f, 0.55f, 0.1f);
        e.rigidBody = Nebula::RigidBodyComponent{};
        e.rigidBody->mass = 1.0;
        e.rigidBody->mutualGravity = false;
        // k = F / v_son² : 12 N itmede (sürtünme 4,9 N düşülünce) son hız ≈ 4,6 m/s.
        e.rigidBody->drag = 0.33;
        e.collider = Nebula::ColliderComponent{};
        e.collider->radius = 1.0f;
        e.collider->restitution = 0.2;
        e.collider->friction = 0.5;
        e.playerController = Nebula::PlayerControllerComponent{};
        e.playerController->moveForce = 12.0;
        // Δv = 5 m/s; karesel dirençle düşey atışın tepesi h = (m / 2k) ln(1 + k v² / (m g)) ≈ 0,93 m (dirençsiz 1,27 m).
        e.playerController->jumpImpulse = 5.0;
        e.playerController->respawnHeight = -5.0f;
        return e.id;
    }

    Nebula::EntityId CreatePickupEntity(Nebula::Scene& scene, const Nebula::Geometry::Vec3& position)
    {
        Nebula::Entity& e = scene.CreateEntity("Halka");
        e.transform.position = position;
        e.transform.rotationDeg = { 90.0f, 0.0f, 0.0f };
        e.transform.scale = { 0.25f, 0.25f, 0.25f };
        e.meshRenderer = Nebula::MeshRendererComponent{};
        e.meshRenderer->mesh = "Torus";
        SetColor(e, 1.0f, 0.85f, 0.2f);
        e.rotator = Nebula::RotatorComponent{};
        e.rotator->degreesPerSecond = { 0.0f, 120.0f, 0.0f };
        e.pickup = Nebula::PickupComponent{};
        e.pickup->radius = 1.0f;
        return e.id;
    }

    Nebula::EntityId CreateMeshEntity(Nebula::Scene& scene, const std::string& mesh, bool withRigidBody)
    {
        Nebula::Entity& e = scene.CreateEntity(mesh);
        e.meshRenderer = Nebula::MeshRendererComponent{};
        e.meshRenderer->mesh = mesh;
        if (withRigidBody)
        {
            e.rigidBody = Nebula::RigidBodyComponent{};
            e.trail = Nebula::TrailComponent{};
        }
        return e.id;
    }
}
