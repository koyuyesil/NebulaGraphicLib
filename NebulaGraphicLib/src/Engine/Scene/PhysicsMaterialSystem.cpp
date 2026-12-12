#include "PhysicsMaterialSystem.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    const char* VolumeModelName(VolumeModel model)
    {
        switch (model)
        {
        case VolumeModel::SphereCollider: return "küre çarpıştırıcı";
        case VolumeModel::ClosedMesh: return "kapalı mesh";
        default: return "tanımsız";
        }
    }

    PhysicalVolume ComputePhysicalVolume(const Entity& e, const MeshVolumeQuery& meshVolume)
    {
        PhysicalVolume out;
        const Geometry::Vec3& s = e.transform.scale;
        if (e.collider && e.collider->shape == ColliderShape::Sphere)
        {
            const double maxScale = std::max({ std::fabs(s.x), std::fabs(s.y), std::fabs(s.z) });
            const double r = static_cast<double>(e.collider->radius) * maxScale;
            out.model = VolumeModel::SphereCollider;
            out.volume = 4.0 / 3.0 * 3.14159265358979323846 * r * r * r;
            return out;
        }
        if (e.meshRenderer && meshVolume)
        {
            if (const std::optional<double> v = meshVolume(e.meshRenderer->mesh))
            {
                out.model = VolumeModel::ClosedMesh;
                out.volume = *v * std::fabs(static_cast<double>(s.x) * s.y * s.z);
            }
        }
        return out;
    }

    namespace
    {
        bool Assign(double& target, double value)
        {
            if (target == value) return false;
            target = value;
            return true;
        }
    }

    bool ApplyPhysicalMaterial(Entity& e, const PhysicalMaterial& material, const MeshVolumeQuery& meshVolume)
    {
        bool changed = false;
        if (e.collider)
        {
            changed |= Assign(e.collider->friction, material.friction);
            changed |= Assign(e.collider->restitution, material.restitution);
        }
        if (e.rigidBody && e.physicsMaterial && e.physicsMaterial->massFromVolume)
        {
            const PhysicalVolume v = ComputePhysicalVolume(e, meshVolume);
            if (v.model != VolumeModel::None && v.volume > 0.0)
            {
                const double mass = material.density * v.volume;
                // Bağıl 1e-12'den küçük fark yazılmaz (fizik, kütle değişince enerji ölçümünü sıfırlar).
                if (std::fabs(e.rigidBody->mass - mass) > 1e-12 * mass) { e.rigidBody->mass = mass; changed = true; }
            }
        }
        return changed;
    }

    void ApplyMaterialLook(Entity& e, const PhysicalMaterial& material)
    {
        if (!e.meshRenderer) return;
        e.meshRenderer->material = material.look;
        e.meshRenderer->useModelMaterials = false;
        // Tel kafes / katı görünümlerindeki nesne rengi de malzemenin rengini izlesin.
        e.meshRenderer->useColor = true;
        for (int k = 0; k < 3; ++k) e.meshRenderer->color[k] = material.look.baseColor[k];
    }

    size_t UpdatePhysicalMaterials(Scene& scene, const PhysicalMaterialDatabase& database, const MeshVolumeQuery& meshVolume)
    {
        size_t changed = 0;
        for (Entity& e : scene.Entities())
        {
            if (!e.physicsMaterial) continue;
            if (const PhysicalMaterial* m = database.Find(e.physicsMaterial->material))
                if (ApplyPhysicalMaterial(e, *m, meshVolume)) ++changed;
        }
        return changed;
    }
}
