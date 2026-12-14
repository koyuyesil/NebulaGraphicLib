#include "Scene.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    const char* ColliderShapeName(ColliderShape shape)
    {
        switch (shape)
        {
        case ColliderShape::Sphere: return "Küre";
        case ColliderShape::Plane: return "Sonsuz düzlem (zemin)";
        default: return "?";
        }
    }

    const char* TriggerActionName(TriggerAction action)
    {
        switch (action)
        {
        case TriggerAction::None: return "Yalnız olay (betik)";
        case TriggerAction::Win: return "Görevi kazandır";
        case TriggerAction::Lose: return "Görevi kaybettir";
        default: return "?";
        }
    }

    const char* SimulationModeName(SimulationMode mode)
    {
        switch (mode)
        {
        case SimulationMode::Physics: return "Fizik modu (kesin)";
        case SimulationMode::Game: return "Oyun modu (yaklaşık yöntem)";
        default: return "?";
        }
    }

    Entity& Scene::CreateEntity(const std::string& entityName)
    {
        Entity entity;
        entity.id = m_nextId++;
        entity.name = entityName.empty() ? "Nesne " + std::to_string(entity.id) : entityName;
        m_entities.push_back(std::move(entity));
        return m_entities.back();
    }

    Entity& Scene::CreateEntityWithId(const std::string& entityName, EntityId id)
    {
        if (id == InvalidEntity || Find(id)) return CreateEntity(entityName);
        Entity entity;
        entity.id = id;
        entity.name = entityName.empty() ? "Nesne " + std::to_string(id) : entityName;
        m_nextId = std::max(m_nextId, id + 1);
        m_entities.push_back(std::move(entity));
        return m_entities.back();
    }

    EntityId Scene::Duplicate(EntityId id)
    {
        const Entity* source = Find(id);
        if (!source) return InvalidEntity;
        Entity copy = *source;
        copy.id = m_nextId++;
        copy.name = source->name + " (kopya)";
        if (copy.rigidBody) copy.rigidBody->simSynced = false;
        if (copy.trail) { copy.trail->points.clear(); copy.trail->skipped.clear(); copy.trail->hasHead = false; }
        m_entities.push_back(std::move(copy));
        return m_entities.back().id;
    }

    bool Scene::Destroy(EntityId id)
    {
        const auto it = std::find_if(m_entities.begin(), m_entities.end(), [id](const Entity& e) { return e.id == id; });
        if (it == m_entities.end()) return false;
        m_entities.erase(it);
        return true;
    }

    void Scene::Clear()
    {
        m_entities.clear();
        m_nextId = 1;
    }

    Entity* Scene::Find(EntityId id)
    {
        for (Entity& e : m_entities) if (e.id == id) return &e;
        return nullptr;
    }

    const Entity* Scene::Find(EntityId id) const
    {
        for (const Entity& e : m_entities) if (e.id == id) return &e;
        return nullptr;
    }

    void UpdateRotators(Scene& scene, float deltaSeconds)
    {
        for (Entity& e : scene.Entities())
        {
            if (!e.active || !e.rotator || !e.rotator->enabled) continue;
            Geometry::Vec3& r = e.transform.rotationDeg;
            const Geometry::Vec3& w = e.rotator->degreesPerSecond;
            r.x = std::fmod(r.x + w.x * deltaSeconds, 360.0f);
            r.y = std::fmod(r.y + w.y * deltaSeconds, 360.0f);
            r.z = std::fmod(r.z + w.z * deltaSeconds, 360.0f);
        }
    }

    void RotationMatrix(const TransformComponent& t, double m[9])
    {
        constexpr double DegToRad = 3.14159265358979323846 / 180.0;
        const double a = t.rotationDeg.x * DegToRad, b = t.rotationDeg.y * DegToRad, g = t.rotationDeg.z * DegToRad;
        const double ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b), cg = std::cos(g), sg = std::sin(g);
        m[0] = cg * cb; m[1] = cg * sb * sa - sg * ca; m[2] = cg * sb * ca + sg * sa;
        m[3] = sg * cb; m[4] = sg * sb * sa + cg * ca; m[5] = sg * sb * ca - cg * sa;
        m[6] = -sb;     m[7] = cb * sa;                m[8] = cb * ca;
    }

    Geometry::DVec3 TrailReferencePosition(const Scene& scene, const TrailComponent& trail)
    {
        if (trail.reference.empty()) return Geometry::DVec3{ 0.0, 0.0, 0.0 };
        for (const Entity& e : scene.Entities())
            if (e.name == trail.reference) return e.transform.position;
        return Geometry::DVec3{ 0.0, 0.0, 0.0 };
    }

    namespace
    {
        // Noktanın a–b doğru parçasına uzaklığının karesi (Ericson 2005, §5.1.2).
        double SegmentDistanceSq(const Geometry::DVec3& p, const Geometry::DVec3& a, const Geometry::DVec3& b)
        {
            const double abx = b.x - a.x, aby = b.y - a.y, abz = b.z - a.z;
            const double apx = p.x - a.x, apy = p.y - a.y, apz = p.z - a.z;
            const double len2 = abx * abx + aby * aby + abz * abz;
            double t = len2 > 0.0 ? (apx * abx + apy * aby + apz * abz) / len2 : 0.0;
            t = std::clamp(t, 0.0, 1.0);
            const double dx = apx - t * abx, dy = apy - t * aby, dz = apz - t * abz;
            return dx * dx + dy * dy + dz * dz;
        }

        void PushPoint(TrailComponent& t, const Geometry::DVec3& p)
        {
            t.points.push_back(p);
            while (static_cast<int>(t.points.size()) > std::max(t.maxPoints, 2)) t.points.pop_front();
        }
    }

    void UpdateTrails(Scene& scene)
    {
        constexpr size_t MaxSkipped = 512;   // atlanan nokta tamponu (aşılırsa son nokta tutulur; bellek ve süre sınırı)
        for (Entity& e : scene.Entities())
        {
            if (!e.trail) continue;
            TrailComponent& t = *e.trail;
            const Geometry::DVec3 ref = TrailReferencePosition(scene, t);
            const Geometry::DVec3 p{ e.transform.position.x - ref.x, e.transform.position.y - ref.y, e.transform.position.z - ref.z };
            if (t.points.empty()) { PushPoint(t, p); t.head = p; t.hasHead = true; continue; }
            const Geometry::DVec3& q = t.hasHead ? t.head : t.points.back();
            const double dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
            if (dx * dx + dy * dy + dz * dz < double(t.minSpacing) * t.minSpacing) continue;
            if (t.curveTolerance <= 0.0f)
            {
                PushPoint(t, p);
                t.head = p;
                t.hasHead = true;
                continue;
            }
            // Akışlı sadeleştirme: atlanan noktalardan biri son tutulan nokta → p parçasından ε'dan uzaksa önceki baş tutulur.
            const double eps = double(t.curveTolerance) * std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
            const Geometry::DVec3& anchor = t.points.back();
            bool keep = t.skipped.size() >= MaxSkipped;
            for (size_t i = 0; i < t.skipped.size() && !keep; ++i)
                keep = SegmentDistanceSq(t.skipped[i], anchor, p) > eps * eps;
            if (keep && t.hasHead)
            {
                PushPoint(t, t.head);
                t.skipped.clear();
            }
            if (t.hasHead) t.skipped.push_back(t.head);
            t.head = p;
            t.hasHead = true;
        }
    }

    void ClearTrails(Scene& scene)
    {
        for (Entity& e : scene.Entities())
            if (e.trail) { e.trail->points.clear(); e.trail->skipped.clear(); e.trail->hasHead = false; }
    }
}
