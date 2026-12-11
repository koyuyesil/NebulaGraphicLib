#include "ScenePresets.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    const char* ScenePresetName(ScenePreset preset)
    {
        switch (preset)
        {
        case ScenePreset::Empty: return "Boş sahne";
        case ScenePreset::Default: return "Varsayılan (tek nesne)";
        case ScenePreset::TwoBodyOrbit: return "İki cisim: dairesel yörünge";
        case ScenePreset::FigureEight: return "Üç cisim: sekiz figürü";
        case ScenePreset::BouncingBalls: return "Fizik: zıplayan toplar (e = 0,8)";
        case ScenePreset::NewtonsCradle: return "Fizik: sıralı esnek çarpışma (e = 1)";
        case ScenePreset::GameBallRain: return "Oyun: top yağmuru";
        case ScenePreset::GameCollect: return "Oyun: halka toplama (WASD + Boşluk)";
        case ScenePreset::ScriptDemo: return "Betik örneği (Scripts/Ornekler.cpp)";
        default: return "?";
        }
    }

    bool ScenePresetAutoPlay(ScenePreset preset)
    {
        return preset != ScenePreset::Empty && preset != ScenePreset::Default;
    }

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

    namespace
    {
        // Yörünge sahnelerinde düzgün yerçekimi alanı yoktur (uzay); cisimler yalnızca birbirini çeker.
        void SetSpaceEnvironment(Nebula::Scene& scene)
        {
            scene.environment.gravity[0] = scene.environment.gravity[1] = scene.environment.gravity[2] = 0.0;
            scene.environment.mutualGravity = true;
        }

        Nebula::Entity& AddBody(Nebula::Scene& scene, const char* name, double mass, const double x[3], const double v[3], float size,
            const float trailColor[3])
        {
            Nebula::Entity& e = scene.CreateEntity(name);
            e.meshRenderer = Nebula::MeshRendererComponent{};
            e.meshRenderer->mesh = "Ico Sphere";
            e.transform.position = { static_cast<float>(x[0]), static_cast<float>(x[1]), static_cast<float>(x[2]) };
            e.transform.scale = { size, size, size };
            e.rigidBody = Nebula::RigidBodyComponent{};
            e.rigidBody->mass = mass;
            e.rigidBody->useGravity = false;
            for (int k = 0; k < 3; ++k) e.rigidBody->velocity[k] = v[k];
            // Konum double olarak verilir: float'a yuvarlanmış Transform'dan değil, tam değerden başlar.
            for (int k = 0; k < 3; ++k) e.rigidBody->simPosition[k] = x[k];
            e.rigidBody->writtenPosition = e.transform.position;
            e.rigidBody->simSynced = true;
            e.trail = Nebula::TrailComponent{};
            e.trail->maxPoints = 1500;
            e.trail->minSpacing = 0.01f;
            for (int k = 0; k < 3; ++k) e.trail->color[k] = trailColor[k];
            return e;
        }

        // Çarpıştırıcılı küre (Ico Sphere yarıçapı 1: ölçek = yarıçap). Karşılıklı kütleçekimi kapalı.
        Nebula::Entity& AddBall(Nebula::Scene& scene, const char* name, double mass, const double x[3], const double v[3], float radius,
            const float color[3], bool trail)
        {
            Nebula::Entity& e = AddBody(scene, name, mass, x, v, radius, color);
            e.rigidBody->useGravity = true;
            e.rigidBody->mutualGravity = false;
            e.collider = Nebula::ColliderComponent{};
            e.collider->radius = 1.0f;
            if (!trail) e.trail.reset();
            else e.trail->maxPoints = 600;
            return e;
        }
    }

    void BuildScenePreset(Nebula::Scene& scene, ScenePreset preset)
    {
        scene.Clear();
        scene.environment = Nebula::SceneEnvironment{};
        scene.name = ScenePresetName(preset);

        switch (preset)
        {
        case ScenePreset::Empty:
            break;

        case ScenePreset::Default:
        {
            Nebula::Entity& e = scene.CreateEntity("Küp");
            e.meshRenderer = Nebula::MeshRendererComponent{};
            e.meshRenderer->mesh = "Cube";
            e.rotator = Nebula::RotatorComponent{};
            break;
        }

        case ScenePreset::TwoBodyOrbit:
        {
            // İki cisim problemi, dairesel yörünge (Kepler; Goldstein, "Classical Mechanics", §3.7).
            // Ağırlık merkezi çerçevesinde: bağıl hız v = sqrt(G (M + m) / r), cisimler kütleleriyle ters orantılı
            // yarıçaplarda döner. Toplam momentum sıfırdır, ağırlık merkezi orijinde sabit kalır.
            SetSpaceEnvironment(scene);
            const double G = Nebula::Scene::GravitationalConstant;
            const double M = 1.5e11, m = 1.5e9, r = 2.0;   // kg, kg, m
            const double total = M + m;
            const double vRel = std::sqrt(G * total / r);
            const double xM[3] = { -r * m / total, 0, 0 }, vM[3] = { 0, 0, vRel * m / total };
            const double xm[3] = { r * M / total, 0, 0 }, vm[3] = { 0, 0, -vRel * M / total };
            const float orange[3] = { 1.0f, 0.7f, 0.3f }, blue[3] = { 0.4f, 0.75f, 1.0f };
            AddBody(scene, "Merkez cisim", M, xM, vM, 0.35f, orange);
            AddBody(scene, "Uydu", m, xm, vm, 0.12f, blue);
            break;
        }

        case ScenePreset::FigureEight:
        {
            // Eşit kütleli üç cismin periyodik "sekiz" çözümü (Moore 1993; varlık ispatı Chenciner & Montgomery 2000,
            // Annals of Mathematics 152, 881). Başlangıç değerleri G = m = 1 birimlerinde Simó'nun hesabı:
            // x1 = -x2 = (0,97000436, -0,24308753), x3 = 0, v3 = (-0,93240737, -0,86473146), v1 = v2 = -v3 / 2.
            // Periyot T = 6,32591398. SI'da m = 1/G kg seçilirse uzunluk 1 m, zaman 1 s olur: değerler aynen geçerlidir.
            SetSpaceEnvironment(scene);
            const double m = 1.0 / Nebula::Scene::GravitationalConstant;
            const double px = 0.97000436, pz = -0.24308753;
            const double v3x = -0.93240737, v3z = -0.86473146;
            const double x1[3] = { px, 0, pz }, x2[3] = { -px, 0, -pz }, x3[3] = { 0, 0, 0 };
            const double v1[3] = { -v3x / 2, 0, -v3z / 2 }, v3[3] = { v3x, 0, v3z };
            const float c1[3] = { 1.0f, 0.45f, 0.4f }, c2[3] = { 0.45f, 1.0f, 0.5f }, c3[3] = { 0.45f, 0.6f, 1.0f };
            AddBody(scene, "Cisim 1", m, x1, v1, 0.08f, c1);
            AddBody(scene, "Cisim 2", m, x2, v1, 0.08f, c2);
            AddBody(scene, "Cisim 3", m, x3, v3, 0.08f, c3);
            break;
        }

        case ScenePreset::BouncingBalls:
        {
            // Düzgün yerçekiminde zemine çarpan toplar (fizik modu, e = 0,8). Her zıplamada hız e katına iner;
            // toplar sonlu sürede durur (Zeno limiti): t_dur = t₀ + 2 e v₀ / (g (1 - e)).
            scene.environment.restitution = 0.8;
            scene.environment.mutualGravity = false;
            CreateGroundEntity(scene, 0.0f);
            const float colors[3][3] = { { 1.0f, 0.45f, 0.4f }, { 0.45f, 1.0f, 0.5f }, { 0.45f, 0.6f, 1.0f } };
            for (int i = 0; i < 3; ++i)
            {
                const double x[3] = { -1.0 + i * 1.0, 1.0 + i * 0.75, 0.0 }, v[3] = { 0, 0, 0 };
                AddBall(scene, i == 0 ? "Top 1" : (i == 1 ? "Top 2" : "Top 3"), 0.5, x, v, 0.25f, colors[i], true);
            }
            break;
        }

        case ScenePreset::NewtonsCradle:
        {
            // Değen beş eşit küre + çarpan küre (uzay, e = 1). Olay güdümlü çözümde çarpışmalar sırayla iletilir:
            // eşit kütlelerde esnek çarpışma hızları takas eder, en sondaki küre aynı hızla ayrılır.
            scene.environment.restitution = 1.0;
            scene.environment.mutualGravity = false;
            scene.environment.gravity[0] = scene.environment.gravity[1] = scene.environment.gravity[2] = 0.0;
            const float grey[3] = { 0.7f, 0.75f, 0.85f }, red[3] = { 1.0f, 0.45f, 0.35f };
            // Yarıçap, çarpıştırıcının kullanacağı değerle aynı olmalı: ölçek float tutulur (0,2f ≠ 0,2).
            const double r = static_cast<double>(0.2f), zero[3] = { 0, 0, 0 };
            for (int i = 0; i < 5; ++i)
            {
                const double x[3] = { i * 2.0 * r, 0.0, 0.0 };
                AddBall(scene, "Küre", 1.0, x, zero, static_cast<float>(r), grey, false).rigidBody->useGravity = false;
            }
            const double xs[3] = { -2.0, 0.0, 0.0 }, vs[3] = { 1.0, 0.0, 0.0 };
            AddBall(scene, "Çarpan küre", 1.0, xs, vs, static_cast<float>(r), red, true).rigidBody->useGravity = false;
            break;
        }

        case ScenePreset::GameBallRain:
        {
            // Oyun modu (yaklaşık yöntem): yarı örtük Euler + ardışık dürtüler + sürtünme.
            scene.environment.mode = Nebula::SimulationMode::Game;
            scene.environment.mutualGravity = false;
            scene.environment.fixedTimeStep = 1.0 / 60.0;
            CreateGroundEntity(scene, 0.0f);
            unsigned seed = 2026u;
            auto random01 = [&seed]() { seed = seed * 1664525u + 1013904223u; return static_cast<double>(seed >> 8) / 16777216.0; };
            for (int i = 0; i < 40; ++i)
            {
                const double x[3] = { random01() * 3.0 - 1.5, 1.0 + i * 0.35, random01() * 3.0 - 1.5 }, v[3] = { 0, 0, 0 };
                const float color[3] = { 0.4f + 0.6f * static_cast<float>(random01()), 0.4f + 0.6f * static_cast<float>(random01()), 1.0f };
                Nebula::Entity& e = AddBall(scene, "Top", 1.0, x, v, 0.15f + 0.1f * static_cast<float>(random01()), color, false);
                e.collider->restitution = 0.3;
                e.collider->friction = 0.4;
            }
            break;
        }

        case ScenePreset::GameCollect:
        {
            // Basit oyun: kapalı alanda turuncu topu sür (WASD, kameraya göre), halkaları topla; ikisi kaya
            // tepesinde, zıplamak (Boşluk) gerekir. Mavi toplar itilebilir (momentum aktarımı), kayalar durağandır.
            // Oyun modu (yaklaşık yöntem): yarı örtük Euler, ardışık dürtüler, Coulomb sürtünmesi, hava direnci.
            scene.environment.mode = Nebula::SimulationMode::Game;
            scene.environment.mutualGravity = false;
            scene.environment.fixedTimeStep = 1.0 / 120.0;
            scene.environment.background[0] = 0.02f;
            scene.environment.background[1] = 0.03f;
            scene.environment.background[2] = 0.05f;
            scene.environment.showGrid = false;

            CreatePlayerEntity(scene, { 0.0f, 0.35f, 6.5f });
            const Nebula::EntityId ground = CreateGroundEntity(scene, 0.0f);
            if (Nebula::Entity* g = scene.Find(ground))
            {
                SetColor(*g, 0.15f, 0.45f, 0.35f);
                g->collider->friction = 0.5;
                g->collider->restitution = 0.2;
            }
            constexpr float Half = 9.0f;
            CreateWallEntity(scene, { 0.0f, 0.0f, -Half }, 0.0f, 2.0f * Half);
            CreateWallEntity(scene, { 0.0f, 0.0f, Half }, 180.0f, 2.0f * Half);
            CreateWallEntity(scene, { -Half, 0.0f, 0.0f }, 90.0f, 2.0f * Half);
            CreateWallEntity(scene, { Half, 0.0f, 0.0f }, -90.0f, 2.0f * Half);

            // Kayalar: durağan küre çarpıştırıcılar (rijit cisim yok = sonsuz kütle), tepeleri y = 0,7 m olacak kadar gömülü.
            struct Rock { float x, z, r; };
            const Rock rocks[] = { { 3.5f, -1.0f, 1.0f }, { -3.5f, 1.5f, 0.8f }, { 0.0f, -4.5f, 1.2f } };
            for (const Rock& r : rocks)
            {
                Nebula::Entity& e = scene.CreateEntity("Kaya");
                e.transform.position = { r.x, 0.7f - r.r, r.z };
                e.transform.scale = { r.r, r.r, r.r };
                e.meshRenderer = Nebula::MeshRendererComponent{};
                e.meshRenderer->mesh = "Ico Sphere";
                SetColor(e, 0.55f, 0.55f, 0.6f);
                e.collider = Nebula::ColliderComponent{};
                e.collider->restitution = 0.3;
                e.collider->friction = 0.6;
            }

            // İtilebilir toplar: 3 kg, oyuncudan ağır.
            const float pushables[][2] = { { -2.0f, -1.5f }, { 2.0f, 3.0f }, { -5.0f, -5.0f } };
            for (const auto& p : pushables)
            {
                const double x[3] = { p[0], 0.4, p[1] }, v[3] = { 0, 0, 0 };
                const float color[3] = { 0.3f, 0.6f, 1.0f };
                Nebula::Entity& e = AddBall(scene, "İtilebilir top", 3.0, x, v, 0.4f, color, false);
                SetColor(e, 0.3f, 0.6f, 1.0f);
                e.collider->restitution = 0.4;
                e.collider->friction = 0.3;
                e.rigidBody->drag = 0.1;
            }

            // Halkalar: on tanesi çember üzerinde, ikisi kaya tepesinde (zıplama gerekir).
            constexpr float Pi = 3.14159265358979323846f;
            for (int i = 0; i < 10; ++i)
            {
                const float a = 2.0f * Pi * static_cast<float>(i) / 10.0f;
                CreatePickupEntity(scene, { 6.0f * std::sin(a), 0.5f, 6.0f * std::cos(a) - 0.5f });
            }
            // Zıplama tepesinde top merkezi y ≈ 0,35 + 0,93 = 1,28 m; halka 1,3 m'de (erişim 0,35 + 0,25 m), kaya tepesinin 0,6 m üstünde.
            CreatePickupEntity(scene, { 3.5f, 1.3f, -1.0f });
            CreatePickupEntity(scene, { 0.0f, 1.3f, -4.5f });
            break;
        }

        case ScenePreset::ScriptDemo:
        {
            // Scripts/Ornekler.cpp'deki sınıfları kullanan sahne: Fıskiye top fırlatır, Takipçi oyuncuya doğru itilir,
            // Salınım ve RenkDöngüsü animasyondur, PuanKristali yakınlaşınca puan verir. Betikler derlenmemişse
            // nesneler durur ve Konsol penceresi uyarır. Oyun modu (yaklaşık yöntem).
            scene.environment.mode = Nebula::SimulationMode::Game;
            scene.environment.mutualGravity = false;
            scene.environment.fixedTimeStep = 1.0 / 120.0;
            scene.environment.showGrid = false;
            const Nebula::EntityId ground = CreateGroundEntity(scene, 0.0f);
            if (Nebula::Entity* g = scene.Find(ground))
            {
                SetColor(*g, 0.18f, 0.22f, 0.32f);
                g->collider->friction = 0.5;
                g->collider->restitution = 0.3;
            }
            constexpr float Half = 8.0f;
            CreateWallEntity(scene, { 0.0f, 0.0f, -Half }, 0.0f, 2.0f * Half);
            CreateWallEntity(scene, { 0.0f, 0.0f, Half }, 180.0f, 2.0f * Half);
            CreateWallEntity(scene, { -Half, 0.0f, 0.0f }, 90.0f, 2.0f * Half);
            CreateWallEntity(scene, { Half, 0.0f, 0.0f }, -90.0f, 2.0f * Half);
            CreatePlayerEntity(scene, { 0.0f, 0.35f, 5.0f });

            auto scripted = [&](const char* name, const char* mesh, const char* cls, Nebula::Geometry::Vec3 p, float scale, float r, float g, float b) -> Nebula::Entity& {
                const Nebula::EntityId id = CreateMeshEntity(scene, mesh, false);
                Nebula::Entity& e = *scene.Find(id);
                e.name = name;
                e.transform.position = p;
                e.transform.scale = { scale, scale, scale };
                SetColor(e, r, g, b);
                e.script = Nebula::ScriptComponent{ cls, true };
                return e;
            };
            scripted("Fıskiye", "Cylinder", "Fiskiye", { -4.0f, 0.25f, -3.0f }, 0.3f, 0.3f, 0.8f, 1.0f);
            scripted("Salınan küp", "Cube", "Salinim", { 4.0f, 1.5f, -3.0f }, 0.4f, 1.0f, 0.6f, 0.2f);
            scripted("Renkli halka", "Torus", "RenkDongusu", { 0.0f, 1.5f, -5.0f }, 0.8f, 1.0f, 1.0f, 1.0f);
            Nebula::Entity& chaser = scripted("Takipçi", "Ico Sphere", "Takipci", { 4.0f, 0.3f, 3.0f }, 0.3f, 0.9f, 0.2f, 0.3f);
            chaser.rigidBody = Nebula::RigidBodyComponent{};
            chaser.rigidBody->mass = 1.0;
            chaser.rigidBody->drag = 0.5;
            chaser.rigidBody->mutualGravity = false;
            chaser.collider = Nebula::ColliderComponent{};
            chaser.collider->restitution = 0.3;
            const float crystals[][2] = { { -5.0f, 3.0f }, { 5.5f, -5.5f }, { -6.0f, -6.0f }, { 2.0f, -2.0f } };
            for (const auto& c : crystals)
                scripted("Kristal", "Octahedron", "PuanKristali", { c[0], 0.5f, c[1] }, 0.25f, 0.6f, 1.0f, 0.7f);
            break;
        }

        default:
            break;
        }
    }
}
