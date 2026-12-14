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
                if (AtmosphereOf(body, info.radius, info.radius * info.polarRatio, atmosphere)) e.atmosphere = atmosphere;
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

        bool AtmosphereOf(Ephemeris::Body body, double a, double b, AtmosphereComponent& out)
        {
            if (body != Ephemeris::Body::Earth) return false;
            out = AtmosphereComponent{};   // Dünya katsayıları (Scene.h: Bruneton 2017, Hillaire 2020)
            out.equatorialRadius = a;
            out.polarRadius = b;
            return true;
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
                if (AtmosphereOf(body, collider.radius, collider.radius * info.polarRatio, atmosphere)) e.atmosphere = atmosphere;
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
            Entity& surface = scene.CreateEntity(std::string(info.name) + " yüzeyi");
            surface.meshRenderer = MeshRendererComponent{};
            surface.meshRenderer->mesh = std::string("planet:") + info.name;
            surface.meshRenderer->material.baseColor[0] = surface.meshRenderer->material.baseColor[1] =
                surface.meshRenderer->material.baseColor[2] = 1.0f;
            surface.meshRenderer->material.roughness = roughness;
            surface.meshRenderer->material.metallic = 0.0f;
            surface.meshRenderer->material.baseColorMap = colorMap;
            surface.meshRenderer->material.uvScale = 1.0f;
            surface.meshRenderer->castShadows = true;
            return index;
        }
    }
}
