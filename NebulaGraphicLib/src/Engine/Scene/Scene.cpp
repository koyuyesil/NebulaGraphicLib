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
        if (copy.trail) copy.trail->points.clear();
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

    void UpdateTrails(Scene& scene)
    {
        for (Entity& e : scene.Entities())
        {
            if (!e.trail) continue;
            TrailComponent& t = *e.trail;
            const Geometry::DVec3 p = e.transform.position;
            if (!t.points.empty())
            {
                const Geometry::DVec3& q = t.points.back();
                const double dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
                if (dx * dx + dy * dy + dz * dz < t.minSpacing * t.minSpacing) continue;
            }
            t.points.push_back(p);
            while (static_cast<int>(t.points.size()) > std::max(t.maxPoints, 2)) t.points.pop_front();
        }
    }

    void ClearTrails(Scene& scene)
    {
        for (Entity& e : scene.Entities()) if (e.trail) e.trail->points.clear();
    }
}
