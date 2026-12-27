#include "CelestialBodies.h"

#include <algorithm>

namespace Nebula
{
    namespace CelestialBodies
    {
        namespace
        {
            struct Look { const char* file; float color[3]; };
            const Look& LookOf(Ephemeris::Body body)
            {
                static const Look looks[] = {
                    { "gunes.glb", { 1.0f, 0.85f, 0.40f } }, { "merkur.glb", { 0.78f, 0.75f, 0.72f } },
                    { "venus.glb", { 0.98f, 0.90f, 0.62f } }, { "dunya.glb", { 0.45f, 0.72f, 1.0f } },
                    { "ay.glb", { 0.85f, 0.85f, 0.8f } }, { "mars.glb", { 1.0f, 0.52f, 0.32f } },
                    { "jupiter.glb", { 0.96f, 0.82f, 0.62f } }, { "saturn.glb", { 0.96f, 0.86f, 0.56f } },
                    { "uranus.glb", { 0.62f, 0.90f, 0.95f } }, { "neptun.glb", { 0.48f, 0.62f, 1.0f } } };
                const int i = std::clamp(static_cast<int>(body), 0, static_cast<int>(Ephemeris::Body::Count) - 1);
                return looks[i];
            }
        }

        std::string ModelPath(Ephemeris::Body body) { return std::string("Assets/Models/GokCisimleri/") + LookOf(body).file; }
        const float* MarkerColor(Ephemeris::Body body) { return LookOf(body).color; }

        void ModelToBodyFrame(double frame[9])
        {
            // Model x = asal meridyen, y = kutup, z = −(boylam 90° D) (CelestialFrame BodyAxes): sütunlar gövdede
            // (1,0,0), (0,0,1), (0,−1,0).
            const double f[9] = { 1.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 1.0, 0.0 };
            std::copy(f, f + 9, frame);
        }

        void AddSkyBodies(Scene& scene, Ephemeris::Body center, std::initializer_list<Ephemeris::Body> withCollider)
        {
            for (int b = 0; b < static_cast<int>(Ephemeris::Body::Count); ++b)
            {
                const auto body = static_cast<Ephemeris::Body>(b);
                if (body == center) continue;
                const Ephemeris::BodyInfo& info = Ephemeris::Info(body);
                Entity& e = scene.CreateEntity(info.name);
                const float r = float(info.radius);
                e.transform.scale = { r, r * float(info.polarRatio), r };
                AtmosphereComponent atmosphere;
                if (AtmosphereOf(body, atmosphere)) e.atmosphere = atmosphere;
                e.meshRenderer = MeshRendererComponent{};
                e.meshRenderer->mesh = "model:" + ModelPath(body);
                e.meshRenderer->castShadows = false;
                e.celestial = CelestialBodyComponent{};
                e.celestial->body = b;
                e.rigidBody = RigidBodyComponent{};
                e.rigidBody->mass = info.gm / Scene::GravitationalConstant;
                e.rigidBody->kinematic = true;
                e.rigidBody->useGravity = false;
                e.rigidBody->mutualGravity = true;
                if (std::find(withCollider.begin(), withCollider.end(), body) != withCollider.end())
                {
                    e.collider = ColliderComponent{};
                    e.collider->radius = 1.0f;   // yarıçap = 1 × ölçek
                }
                e.marker = MarkerComponent{};
                e.marker->label = info.name;
                std::copy(LookOf(body).color, LookOf(body).color + 3, e.marker->color);
                e.marker->bodyRadius = info.radius;
            }
        }

        bool AtmosphereOf(Ephemeris::Body body, AtmosphereComponent& out)
        {
            if (body != Ephemeris::Body::Earth) return false;
            // Dünya katsayıları (Scene.h: Bruneton 2017, Hillaire 2020); elipsoit WGS 84 (Scene.h varsayılanı, NIMA TR8350.2).
            out = AtmosphereComponent{};
            return true;
        }

        Entity* AddTerrainSurface(Scene& scene, const std::string& name, const ColliderComponent& collider, const std::string& colorMap,
            float roughness)
        {
            Entity* body = nullptr;
            for (Entity& e : scene.Entities()) if (e.name == name) { body = &e; break; }
            if (!body) return nullptr;
            body->transform.scale = { 1.0f, 1.0f, 1.0f };
            body->meshRenderer.reset();
            body->collider = collider;
            Entity& surface = scene.CreateEntity(name + " yüzeyi");   // body bundan sonra geçersiz
            surface.meshRenderer = MeshRendererComponent{};
            surface.meshRenderer->mesh = "planet:" + name;
            SurfaceMaterial& m = surface.meshRenderer->material;
            m.baseColor[0] = m.baseColor[1] = m.baseColor[2] = 1.0f;
            m.roughness = roughness;
            m.metallic = 0.0f;
            m.baseColorMap = colorMap;
            m.uvScale = 1.0f;
            surface.meshRenderer->castShadows = true;
            return &surface;
        }

        size_t AddCenterBody(Scene& scene, Ephemeris::Body body, const ColliderComponent& collider, const Geometry::DVec3& position,
            const std::string& colorMap, float roughness, bool orientFromDate, bool marker)
        {
            const Ephemeris::BodyInfo& info = Ephemeris::Info(body);
            {
                Entity& e = scene.CreateEntity(info.name);
                e.transform.position = position;
                e.rigidBody = RigidBodyComponent{};
                e.rigidBody->mass = info.gm / Scene::GravitationalConstant;
                e.rigidBody->kinematic = true;
                e.rigidBody->useGravity = false;
                e.rigidBody->mutualGravity = true;
                e.collider = collider;
                AtmosphereComponent atmosphere;
                if (AtmosphereOf(body, atmosphere)) e.atmosphere = atmosphere;
                if (orientFromDate)
                {
                    e.celestial = CelestialBodyComponent{};
                    e.celestial->body = static_cast<int>(body);
                }
                if (marker)
                {
                    e.marker = MarkerComponent{};
                    e.marker->label = info.name;
                    std::copy(LookOf(body).color, LookOf(body).color + 3, e.marker->color);
                    e.marker->bodyRadius = collider.radius;
                }
            }
            const size_t index = scene.Entities().size() - 1;
            AddTerrainSurface(scene, info.name, collider, colorMap, roughness);
            return index;
        }
    }
}
