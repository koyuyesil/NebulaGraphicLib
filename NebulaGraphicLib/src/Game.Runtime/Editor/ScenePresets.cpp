#include "ScenePresets.h"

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
        default: return "?";
        }
    }

    bool ScenePresetAutoPlay(ScenePreset preset)
    {
        return preset == ScenePreset::TwoBodyOrbit || preset == ScenePreset::FigureEight;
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

        default:
            break;
        }
    }
}
