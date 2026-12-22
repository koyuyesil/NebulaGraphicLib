#include "ScenePresets.h"
#include "MissionPresets.h"
#include "../Engine/Math/CelestialMath.h"
#include "../Engine/Orbital/Kepler.h"
#include "../Engine/Physics/CelestialBodies.h"
#include "../Engine/Orbital/Lambert.h"
#include "../Engine/Physics/CelestialFrame.h"
#include "../Engine/Physics/CraterTerrain.h"
#include "../Engine/Physics/Ephemeris.h"
#include "../Engine/Graphics/Pbr/StarField.h"
#include "../Runtime/Assets/TerrainMesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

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
        case ScenePreset::MoonLanding: return "Görev: Ay'a iniş (Scripts/AyGorevi.cpp)";
        case ScenePreset::MoonAscentToOrion: return "Görev: Ay'dan kalkış, Orion'la buluşma";
        case ScenePreset::OrionRendezvous: return "Görev: yörüngede Orion'la buluşma";
        case ScenePreset::OrionToMoon: return "Görev: Orion'dan Ay'a iniş";
        case ScenePreset::IssToMoon: return "Görev: ISS'den Ay yörüngesine (Orion + itki katı)";
        case ScenePreset::MoonToIss: return "Görev: Ay yörüngesinden ISS yörüngesine (Orion + itki katı)";
        case ScenePreset::SolarSystem: return "Menü: Güneş sistemi (gerçek efemeris, şematik boyut)";
        case ScenePreset::ArtemisTli: return "Artemis II: Ay'a geçiş (TLI, 2 Nisan 2026)";
        case ScenePreset::ArtemisFlyby: return "Artemis II: Ay yakın geçişi (6 Nisan 2026)";
        case ScenePreset::ArtemisLaunch: return "Artemis II: Kalkış ve kademe ayrılmaları (1 Nisan 2026)";
        case ScenePreset::ArtemisOrbit: return "Artemis II: Yörünge ve sistem kontrolleri (1 Nisan 2026)";
        case ScenePreset::ArtemisReturn: return "Artemis II: Dönüş ve servis modülü ayrılması (10 Nisan 2026)";
        case ScenePreset::IssDefense: return "Oyun: ISS savunması (kurgu)";
        default: return "?";
        }
    }

    bool ScenePresetAutoPlay(ScenePreset preset)
    {
        // Görev sahneleri Oynat'la başlar (iniş modülü düzenlerken düşmesin).
        return preset != ScenePreset::Empty && preset != ScenePreset::Default && preset != ScenePreset::MoonLanding &&
            preset != ScenePreset::MoonAscentToOrion && preset != ScenePreset::OrionRendezvous && preset != ScenePreset::OrionToMoon &&
            preset != ScenePreset::IssToMoon && preset != ScenePreset::MoonToIss;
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

    namespace
    {
        // Dünya merkezli aktarım sahnesi (ISS ↔ Ay yörüngesi). Fizik modu (kesin), Dünya merkezli serbest düşen ve
        // dönmeyen gök çerçevesi (eksenler epochJd anındaki yerel ufukta sabit; ω = 0, Coriolis yok):
        //  - Dünya: merkez (gravityFrame), GM⊕ = 3,986·10¹⁴ m³/s² (JPL DE440), R = 6371 km küre çarpıştırıcısı. Atmosfer
        //    modellenmez: 100 km altına inen araç kaybeder (görev kuralı, betikte).
        //  - Ay: efemeristen (JPL düşük duyarlık — yaklaşık yöntem) gerçek konum ve hızla kinematik kütle; küre çarpıştırıcısı.
        //    Güneş ve gezegenler gelgit ivmesi verir. Çerçeve Dünya merkezli serbest düşer.
        //  - ISS: 420 km, 51,6° dairesel Kepler yörüngesi. Düğüm boylamı (RAAN) senaryoya göre seçilir (oyun varsayımı; gerçek
        //    ISS'nin o tarihteki düğümü bilinmez): yamalı konik taramasında (tests/IssMissionTests.cpp) bu tarihte Ay'a
        //    gidiş RAAN ≈ 0°'de (~3,9 km/s), dönüş RAAN ≈ 110°'de (~3,95 km/s) en ucuzdur; ikisi aynı düğümde olmaz.
        //  - Araç: Orion (26,5 t; ESM 8,6 t yakıt, 26,7 kN, Isp 316 s; NASA Orion Reference Guide) + ICPS benzeri,
        //    büyütülmüş itki katı (oyun varsayımı): kuru 5,5 t, 55 t yakıt, iki RL10B-2 (2 × 110 kN, Isp 465 s; NASA SLS
        //    Reference Guide), çap 5 m, boy 19 m. Gerçek ICPS (27 t yakıt, tek RL10) sonlu itki kayıplarıyla Ay'dan dönüşte
        //    ISS yörüngesine yakalanmaya yetmez (tests/IssMissionTests.cpp); gerçek bir Orion görevi bunun için kat taşımaz.
        //    Katın günlerce sıvı hidrojen saklaması (buharlaşma) ihmal edilir.
        constexpr double IssRaanToMoon = 0.0, IssRaanFromMoon = 110.0;   // derece

        void BuildEarthMoonTransfer(Nebula::Scene& scene, ScenePreset scenario)
        {
            using Nebula::Ephemeris::Body;
            namespace CF = Nebula::CelestialFrame;
            constexpr double Epoch = 2461523.5;                        // Ay sahnesiyle aynı tarih (28 Nisan 2027)
            constexpr double SiteLatitude = 28.5, SiteLongitude = -80.6; // eksenlerin yönü için (Kennedy Uzay Merkezi)
            const Nebula::Ephemeris::BodyInfo& earthInfo = Nebula::Ephemeris::Info(Body::Earth);
            const Nebula::Ephemeris::BodyInfo& moonInfo = Nebula::Ephemeris::Info(Body::Moon);
            const double Re = earthInfo.radius;

            Nebula::SceneEnvironment& env = scene.environment;
            env.mode = Nebula::SimulationMode::Physics;
            env.gravity[0] = env.gravity[1] = env.gravity[2] = 0.0;
            env.mutualGravity = true;
            env.restitution = 0.1;
            env.fixedTimeStep = 1.0 / 60.0;   // alçak yörüngede adım başına ~130 m; Verlet faz hatası yörünge başına ~10⁻⁹
            env.showGrid = false;
            const float black[3] = { 0.0f, 0.0f, 0.0f };
            std::copy(black, black + 3, env.background);
            env.sunIntensity = 4.0f;
            const float sky[3] = { 0.02f, 0.02f, 0.03f }, ground[3] = { 0.05f, 0.06f, 0.08f };
            std::copy(sky, sky + 3, env.skyColor);
            std::copy(ground, ground + 3, env.groundColor);
            // Otomatik pozlamalı sahne (aşağıda, gece ışıklarıyla): yarıküre ortam ışığı (yaklaşık yöntem) gece tarafındaki
            // yeri şehir ışıklarından ~10³ kat parlak aydınlatırdı; uzayda ortam ışığı yoktur. Yıldızlar fiziksel ölçekte
            // (0 EV): gündüz pozlamasında görünmez, gece tarafına bakınca göz uyumuyla belirir.
            env.ambientIntensity = 0.0f;
            env.shadows = false;
            env.stars = true;
            env.starExposureEV = 0.0f;
            env.gravityFrame = "Dünya";
            env.celestialFrame = true;
            env.frameBody = static_cast<int>(Body::Earth);
            env.frameRotating = false;
            env.epochJd = Epoch;
            env.siteLatitudeDeg = SiteLatitude;
            env.siteLongitudeDeg = SiteLongitude;
            const CF::Site site = CF::FrameSite(env, Epoch);
            const Nebula::Geometry::DVec3 center{ 0.0, -Re, 0.0 };
            auto toScene = [&](const double eq[3], double out[3]) { Nebula::CelestialMath::Apply(site.toLocal, eq, out); };

            auto meshEntity = [&](const std::string& name, const std::string& mesh, double radius) -> Nebula::Entity& {
                Nebula::Entity& e = scene.CreateEntity(name);
                e.meshRenderer = Nebula::MeshRendererComponent{};
                e.meshRenderer->mesh = mesh;
                e.meshRenderer->castShadows = false;
                e.transform.scale = { float(radius), float(radius), float(radius) };
                return e;
            };
            // Dünya: merkez cisim. Yüzey Ay'la aynı yoldan (CelestialBodies::AddCenterBody, öbekli LOD): WGS 84 elipsoidi +
            // kara yüksekliği (Assets/Earth, NASA Blue Marble NG + GEBCO; tools/prepare_earth_maps.py) ve Blue Marble rengi.
            // Çerçeve dönmez: Dünya'nın yönelimini CelestialFrame IAU modelinden koyar, fizik ve çizim bu dönüşü kullanır.
            {
                Nebula::ColliderComponent earthCollider;
                earthCollider.radius = float(Re);
                earthCollider.reliefMap = "Assets/Earth/dunya_yukseklik_8k.png";
                earthCollider.reliefBase = 6352000.0;   // yarıçap = 6 352 000 m + 0,5 m × değer
                earthCollider.reliefScale = 0.5;
                Nebula::CelestialBodies::ModelToBodyFrame(earthCollider.reliefFrame);
                const size_t earthIndex = Nebula::CelestialBodies::AddCenterBody(scene, Body::Earth, earthCollider, center,
                    "Assets/Earth/dunya_renk_8k.jpg", 0.6f, true);
                // Gece ışıkları: NASA Black Marble 2016 (VIIRS; tools/prepare_earth_maps.py --night), yüzeyin ışıması.
                // Haritanın doğrusal 1,0 değeri = 200 nW/(cm²·sr) = 2·10⁻³ W/(m²·sr) (VIIRS DNB'de parlak kent çekirdeği;
                // Elvidge ve ark. 2017, Int. J. Remote Sens. 38(21)). Motor birimi: Güneş ışınımı sunIntensity ≙ 1361 W/m²
                // (güneş sabiti; Kopp & Lean 2011), dolayısıyla ışıma = L · sunIntensity / 1361. Yaklaşık yöntem: JPEG
                // gerilmiş bir görselleştirmedir, değeri radyansla orantılı sayılır (KAYNAK.txt). Gündüzden ~10⁵ kat sönük:
                // ancak otomatik pozlamayla (göz uyumu) görünür.
                Nebula::Entity& surface = scene.Entities()[earthIndex + 1];
                Nebula::SurfaceMaterial& m = surface.meshRenderer->material;
                m.emissiveMap = "Assets/Earth/dunya_gece_8k.jpg";
                m.emissive[0] = m.emissive[1] = m.emissive[2] = 1.0f;
                constexpr double NightPeakRadiance = 2.0e-3;   // W/(m²·sr)
                constexpr double SolarConstant = 1361.0;       // W/m²
                m.emissiveStrength = float(NightPeakRadiance * env.sunIntensity / SolarConstant);
                env.autoExposure = true;
                // Bulutlar: NASA Blue Marble bulut örtüsü (tools/prepare_earth_maps.py --clouds). 5 km: orta seviye
                // bulut tabanı/tepesi arası temsilî ince katman (yaklaşık yöntem; WMO bulut atlası seviyeleri 2–7 km).
                if (Nebula::Entity& earth = scene.Entities()[earthIndex]; earth.atmosphere)
                    earth.atmosphere->cloudMap = "Assets/Earth/dunya_bulut_2k.png";
            }
            // Ay, Güneş ve gezegenler (CelestialBodies::AddSkyBodies; Ay çarpıştırıcılı)
            Nebula::CelestialBodies::AddSkyBodies(scene, Body::Earth, { Body::Moon });
            // ISS (Ay sahnesiyle aynı öğeler)
            Nebula::Kepler::Elements issElements;
            issElements.a = 6378137.0 + 420e3;
            issElements.inclinationDeg = 51.6;
            issElements.raanDeg = scenario == ScenePreset::IssToMoon ? IssRaanToMoon : IssRaanFromMoon;
            {
                Nebula::Entity& iss = meshEntity("ISS", "model:Assets/Models/Araclar/ISS.glb", 1.445);
                iss.celestial = Nebula::CelestialBodyComponent{};
                iss.celestial->body = -1;
                iss.celestial->parent = static_cast<int>(Body::Earth);
                iss.celestial->semiMajorAxis = issElements.a;
                iss.celestial->inclinationDeg = issElements.inclinationDeg;
                iss.celestial->raanDeg = issElements.raanDeg;
                iss.marker = Nebula::MarkerComponent{};
                iss.marker->label = "ISS";
                iss.orbitLine = Nebula::OrbitLineComponent{};
                iss.orbitLine->color[0] = 0.45f; iss.orbitLine->color[1] = 0.75f; iss.orbitLine->color[2] = 1.0f; iss.orbitLine->color[3] = 0.55f;   // Orion çizgisiyle aynı belirginlikte, mavi
                iss.orbitLine->tunnelHalfWidth = 35000.0; // 35 km görsel ISS yörünge koridoru
                iss.marker->color[0] = 0.85f; iss.marker->color[1] = 0.9f; iss.marker->color[2] = 1.0f;
            }

            // Aracın başlangıç durumu (J2000 ekvatoral, Dünya merkezli)
            double r[3] = { 0, 0, 0 }, v[3] = { 0, 0, 0 };
            const char* scriptClass = "IssdenAya";
            if (scenario == ScenePreset::IssToMoon)
            {
                // ISS'nin 2 km gerisinde, aynı yörüngede
                Nebula::Kepler::Elements el = issElements;
                el.meanAnomalyDeg = -2000.0 / el.a * 180.0 / 3.14159265358979323846;
                const Nebula::Kepler::State s = Nebula::Kepler::FromElements(earthInfo.gm, el);
                for (int k = 0; k < 3; ++k) { r[k] = s.r[k]; v[k] = s.v[k]; }
            }
            else
            {
                // Ay'ın çevresinde 100 km dairesel yörünge. Düzlem dönüş kaçışının v∞ yönünü içerir (yoksa kaçış asimptotu
                // ISS'ye giden yoldan sapar, dönüşte düzeltme Δv'si büyür): v∞, Ay merkezinden ISS'nin varıştaki konumuna Dünya
                // merkezli Lambert ızgarasından (kalkış 0,1–2 g, uçuş 2,5–5,5 g; maliyet kaçış + varışta ISS hızına eşleme;
                // PilotAssist kaçış planıyla aynı ölçüt). Normal, Ay'ın yörünge normaline en yakın, v∞'ye dik yön (aynı
                // dolanım yönü). Ay'ın hızı efemeristen merkezi farkla (±30 s).
                double m0[3], m1[3], rm[3];
                constexpr double Delta = 30.0;
                Nebula::Ephemeris::Centric(Body::Earth, Body::Moon, Epoch, rm);
                Nebula::Ephemeris::Centric(Body::Earth, Body::Moon, Epoch - Delta / 86400.0, m0);
                Nebula::Ephemeris::Centric(Body::Earth, Body::Moon, Epoch + Delta / 86400.0, m1);
                double vm[3];
                for (int k = 0; k < 3; ++k) vm[k] = (m1[k] - m0[k]) / (2.0 * Delta);
                const double rmLen = std::sqrt(rm[0] * rm[0] + rm[1] * rm[1] + rm[2] * rm[2]);
                double n[3] = { rm[1] * vm[2] - rm[2] * vm[1], rm[2] * vm[0] - rm[0] * vm[2], rm[0] * vm[1] - rm[1] * vm[0] };
                const double nLen = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                for (int k = 0; k < 3; ++k) n[k] /= nLen;
                const double r1 = moonInfo.radius + 100e3, vc = std::sqrt(moonInfo.gm / r1);
                {
                    auto moonAt = [&](double jd, double p[3], double w[3]) {
                        double a0[3], a1[3];
                        Nebula::Ephemeris::Centric(Body::Earth, Body::Moon, jd, p);
                        Nebula::Ephemeris::Centric(Body::Earth, Body::Moon, jd - Delta / 86400.0, a0);
                        Nebula::Ephemeris::Centric(Body::Earth, Body::Moon, jd + Delta / 86400.0, a1);
                        for (int k = 0; k < 3; ++k) w[k] = (a1[k] - a0[k]) / (2.0 * Delta);
                    };
                    const Nebula::Kepler::State iss0 = Nebula::Kepler::FromElements(earthInfo.gm, issElements);
                    double best = HUGE_VAL, vinf[3] = { 0, 0, 0 };
                    for (double T = 0.1; T <= 2.0; T += 0.05)
                        for (double tof = 2.5; tof <= 5.5 + 1e-9; tof += 0.1)
                        {
                            double pm[3], wm[3], v1[3], v2[3];
                            moonAt(Epoch + T, pm, wm);
                            Nebula::Kepler::State si;
                            if (!Nebula::Kepler::Propagate(earthInfo.gm, iss0, (T + tof) * 86400.0, si)) continue;
                            const double hm[3] = { pm[1] * wm[2] - pm[2] * wm[1], pm[2] * wm[0] - pm[0] * wm[2], pm[0] * wm[1] - pm[1] * wm[0] };
                            if (!Nebula::Lambert::Solve(earthInfo.gm, pm, si.r, tof * 86400.0, hm, v1, v2)) continue;
                            double vi[3], d2[3];
                            for (int k = 0; k < 3; ++k) { vi[k] = v1[k] - wm[k]; d2[k] = si.v[k] - v2[k]; }
                            const double vi2 = vi[0] * vi[0] + vi[1] * vi[1] + vi[2] * vi[2];
                            const double cost = std::sqrt(vi2 + 2.0 * moonInfo.gm / r1) - vc + std::sqrt(d2[0] * d2[0] + d2[1] * d2[1] + d2[2] * d2[2]);
                            if (cost < best) { best = cost; for (int k = 0; k < 3; ++k) vinf[k] = vi[k]; }
                        }
                    const double vl = std::sqrt(vinf[0] * vinf[0] + vinf[1] * vinf[1] + vinf[2] * vinf[2]);
                    if (vl > 0.0)
                    {
                        const double d = (n[0] * vinf[0] + n[1] * vinf[1] + n[2] * vinf[2]) / vl;
                        double m[3];
                        for (int k = 0; k < 3; ++k) m[k] = n[k] - d * vinf[k] / vl;
                        const double ml = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
                        if (ml > 1e-6) for (int k = 0; k < 3; ++k) n[k] = m[k] / ml;
                    }
                }
                // Araç Ay'ın Dünya'ya bakan yüzünün üstünde (yörünge düzlemine izdüşüm)
                double u[3];
                {
                    const double d = -(n[0] * rm[0] + n[1] * rm[1] + n[2] * rm[2]) / rmLen;
                    for (int k = 0; k < 3; ++k) u[k] = -rm[k] / rmLen - d * n[k];
                    const double ul = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
                    for (double& x : u) x /= ul;
                }
                const double t[3] = { n[1] * u[2] - n[2] * u[1], n[2] * u[0] - n[0] * u[2], n[0] * u[1] - n[1] * u[0] };
                for (int k = 0; k < 3; ++k) { r[k] = rm[k] + r1 * u[k]; v[k] = vm[k] + vc * t[k]; }
                scriptClass = "AydanIss";
            }
            double rl[3], vl[3];
            toScene(r, rl);
            toScene(v, vl);

            // Araç: Orion (burun +Y) ve altında itki katı (ayrı cisim; betik ayırana dek araca bağlı tutar)
            Nebula::Entity& orion = meshEntity("Orion", "model:Assets/Models/Araclar/orion_artemis.glb", 1.0);
            orion.transform.position = Nebula::Geometry::DVec3{ center.x + rl[0], center.y + rl[1], center.z + rl[2] };
            // Yörünge yönelimi (yerel yatay çerçeve, LVLH): burun (+Y) gidiş yönünde (hızın yerel yataya izdüşümü), −Z
            // yerel düşey (merkezden dışa), X = Y × Z. Betik başlangıç yönelimini bu dönüşten alır.
            double bodyY[3] = { 0.0, 1.0, 0.0 };
            {
                const double rn = std::sqrt(rl[0] * rl[0] + rl[1] * rl[1] + rl[2] * rl[2]);
                const double up[3] = { rl[0] / rn, rl[1] / rn, rl[2] / rn };
                const double vr = vl[0] * up[0] + vl[1] * up[1] + vl[2] * up[2];
                double y[3] = { vl[0] - vr * up[0], vl[1] - vr * up[1], vl[2] - vr * up[2] };
                const double yn = std::sqrt(y[0] * y[0] + y[1] * y[1] + y[2] * y[2]);
                if (yn > 1e-9)
                {
                    for (int k = 0; k < 3; ++k) { y[k] /= yn; bodyY[k] = y[k]; }
                    const double z[3] = { -up[0], -up[1], -up[2] };
                    const double x[3] = { y[1] * z[2] - y[2] * z[1], y[2] * z[0] - y[0] * z[2], y[0] * z[1] - y[1] * z[0] };
                    orion.transform.rotationDeg = Nebula::CelestialFrame::EulerFromColumns(x, y, z);
                }
            }
            orion.rigidBody = Nebula::RigidBodyComponent{};
            for (int k = 0; k < 3; ++k) orion.rigidBody->velocity[k] = vl[k];
            orion.rigidBody->mass = 26500.0 + 60500.0;    // betik yeniden yazar
            orion.rigidBody->useGravity = false;
            orion.rigidBody->mutualGravity = true;
            orion.collider = Nebula::ColliderComponent{};
            orion.collider->radius = 3.0f;
            orion.script = Nebula::ScriptComponent{ scriptClass, true };
            // Sonraki CreateEntity çağrıları varlık dizisini yeniden ayırabilir: orion başvurusu bundan sonra kullanılmaz.
            const Nebula::Geometry::DVec3 orionPosition = orion.transform.position;
            const Nebula::Geometry::Vec3 orionRotation = orion.transform.rotationDeg;
            // İz yok: geçmiş yol yerine yörünge çizgisi (gelecek) ve plan rotası gösterilir.
            orion.orbitLine = Nebula::OrbitLineComponent{};
            orion.orbitLine->color[0] = 1.0f; orion.orbitLine->color[1] = 0.8f; orion.orbitLine->color[2] = 0.4f; orion.orbitLine->color[3] = 0.55f;
            {
                Nebula::Entity& stage = meshEntity("İtki katı", "Cylinder", 1.0);
                stage.transform.scale = { 2.5f, 9.5f, 2.5f };   // çap 5 m, boy 19 m (silindir ilkeli: yarıçap 1, boy 2)
                // Betiğin kat konumu: gövde −Y yönünde 13,85 m, Orion'la aynı yönelim.
                stage.transform.position = Nebula::Geometry::DVec3{ orionPosition.x - 13.85 * bodyY[0], orionPosition.y - 13.85 * bodyY[1],
                    orionPosition.z - 13.85 * bodyY[2] };
                stage.transform.rotationDeg = orionRotation;
                stage.meshRenderer->useColor = true;
                stage.meshRenderer->color[0] = 0.92f; stage.meshRenderer->color[1] = 0.62f; stage.meshRenderer->color[2] = 0.3f;
                stage.meshRenderer->material.baseColor[0] = 0.92f; stage.meshRenderer->material.baseColor[1] = 0.62f;
                stage.meshRenderer->material.baseColor[2] = 0.3f;
                stage.meshRenderer->material.roughness = 0.6f;
                stage.rigidBody = Nebula::RigidBodyComponent{};
                for (int k = 0; k < 3; ++k) stage.rigidBody->velocity[k] = vl[k];
                stage.rigidBody->mass = 5500.0;
                stage.rigidBody->useGravity = false;
                stage.rigidBody->mutualGravity = true;
            }
            // İtici alevleri (Engine/Vehicle/Thrusters): grup 1 ESM ana motoru (çan ağzı gövdenin 5,6 m altında), grup 2 katın
            // RL10 motorları, grup 0 RCS: ESM üzerinde dört dörtlü (a = 45° + k·90°).
            auto flameEntity = [&](float r, float g, float b, float strength) -> Nebula::Entity& {
                Nebula::Entity& e = meshEntity("Orion/alev", "Cone", 1.0);
                e.transform.position = orionPosition;
                e.meshRenderer->useColor = true;
                e.meshRenderer->color[0] = r; e.meshRenderer->color[1] = g; e.meshRenderer->color[2] = b;
                e.meshRenderer->material.emissive[0] = r;
                e.meshRenderer->material.emissive[1] = g;
                e.meshRenderer->material.emissive[2] = b;
                e.meshRenderer->material.emissiveStrength = strength;
                e.meshRenderer->visible = false;
                e.thruster = Nebula::ThrusterComponent{};
                e.thruster->vehicle = "Orion";
                return e;
            };
            {
                Nebula::Entity& esm = flameEntity(1.0f, 0.6f, 0.25f, 6.0f);
                esm.thruster->mount[1] = -5.6f;
                esm.thruster->radius = 0.55f;
                esm.thruster->length = 5.0f;
                esm.thruster->minLength = 1.0f;
                esm.thruster->group = 1;
                for (int k = 0; k < 2; ++k)   // iki RL10: katın alt ucunda (gövdenin 23,35 m altı), x = ±1,1 m
                {
                    Nebula::Entity& rl10 = flameEntity(0.55f, 0.7f, 1.0f, 5.0f);   // hidrojen–oksijen: soluk mavi
                    rl10.thruster->mount[0] = k == 0 ? -1.1f : 1.1f;
                    rl10.thruster->mount[1] = -23.55f;
                    rl10.thruster->radius = 0.95f;
                    rl10.thruster->length = 9.0f;
                    rl10.thruster->minLength = 2.0f;
                    rl10.thruster->group = 2;
                }
            }
            for (int k = 0; k < 4; ++k)
            {
                const double a = (45.0 + 90.0 * k) * 3.14159265358979323846 / 180.0;
                const float cx = float(2.15 * std::cos(a)), cz = float(2.15 * std::sin(a));
                const float tx = float(-std::sin(a)), tz = float(std::cos(a));
                const float dirs[4][3] = { { 0.0f, 1.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, { tx, 0.0f, tz }, { -tx, 0.0f, -tz } };
                for (const auto& d : dirs)
                {
                    Nebula::Entity& jet = flameEntity(1.0f, 0.9f, 0.75f, 4.0f);
                    jet.thruster->mount[0] = cx + 0.2f * d[0];
                    jet.thruster->mount[1] = -2.6f + 0.2f * d[1];
                    jet.thruster->mount[2] = cz + 0.2f * d[2];
                    for (int i = 0; i < 3; ++i) jet.thruster->direction[i] = d[i];
                    jet.thruster->radius = 0.07f;
                    jet.thruster->length = 0.9f;
                    jet.thruster->minLength = 0.25f;
                }
            }
            CF::Update(scene, Epoch);
        }
    }

    void BuildScenePreset(Nebula::Scene& scene, ScenePreset preset)
    {
        scene.Clear();
        scene.environment = Nebula::SceneEnvironment{};
        Nebula::Ephemeris::Use("");   // önceki sahnenin kesiti kurulumu etkilemesin; bölüm kendi kaynağını seçer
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

        case ScenePreset::MoonAscentToOrion:
        case ScenePreset::OrionRendezvous:
        case ScenePreset::OrionToMoon:
        case ScenePreset::MoonLanding:
        {
            // Aynı Ay sahnesi dört senaryoda; yalnız aracın başlangıç durumu, Orion'un yörüngedeki yeri ve betik sınıfı değişir:
            //  MoonLanding        150 m'den pist üzerine iniş (AyModulu)
            //  MoonAscentToOrion  pistten kalkış, yörüngeye çıkış, Orion'la buluşma (AydanOrion; LM kalkış katı)
            //  OrionRendezvous    100 km yörüngede Orion'un 5 km gerisinde, buluşma (OrionBulusma)
            //  OrionToMoon        Orion'un 60 m gerisinde, yörüngeden inip pistin üzerine konma (OriondanAy; LM tam)
            const ScenePreset scenario = preset;
            // Ay yüzeyine kontrollü iniş, gerçek ölçekte. Fizik modu (kesin):
            //  - Ay: R = 1737,4 km küre çarpıştırıcısı; kütleçekimi nokta kütle olarak, GM☾ = 4,9028·10¹² m³/s²
            //    (NASA Moon Fact Sheet; yüzeyde g = GM/R² = 1,624 m/s²). Ay kinematik: çeker ama ivmelenmez
            //    (iniş modülünün Ay'a etkisi ~10⁻²⁰ m/s²). Atmosfer yok.
            //  - Yüzey: gerçek topoğrafya (NASA CGI Moon Kit, LRO LOLA 16 piksel/derece, Assets/Moon; bikübik) + haritanın
            //    çözemediği küçük kraterler (Pike 1977 profili). Renk: LRO LROC WAC mozaiği. Bütün küre çizilir
            //    ("planet:Ay", öbekli LOD); çarpışma, temas ve irtifa ışını aynı yükseklik fonksiyonunu kullanır.
            //  - Koordinat orijini iniş bölgesindeki yüzey noktasıdır; Ay merkezi (0, −(R + h₀), 0), h₀ o noktadaki
            //    topoğrafya yüksekliği. Sahne Ay'a bağlı, Ay'la birlikte dönen gök çerçevesidir (Physics/CelestialFrame.h):
            //    Ay'ın dönüşü (IAU WGCCRE, ω ≈ 2,66·10⁻⁶ rad/s) dinamik cisimlere Coriolis/merkezkaç ivmesi olarak girer;
            //    gökte Güneş, Dünya, gezegenler ve yıldızlar tarihe göre hareket eder.
            //  - Güneş, Dünya ve yedi gezegen efemeristen (Physics/Ephemeris.h, JPL düşük duyarlık — yaklaşık yöntem) gerçek
            //    boyut, uzaklık ve yönde; kütleli kinematik cisimlerdir (GM: JPL DE440). Çerçeve Ay merkezli serbest düşer
            //    (gravityFrame = "Ay"): iniş modülüne Ay'ın çekimi + Güneş/Dünya/gezegenlerin gelgit ivmesi etki eder
            //    (Dünya ~2·10⁻⁵, Güneş ~10⁻⁷ m/s²).
            //  - Yörüngedeki araçlar: Orion (Artemis) 100 km dairesel Ay yörüngesinde, dinamik (fizik integre eder); ISS
            //    Dünya yörüngesinde (420 km, 51,6°), Kepler yörüngesiyle (CelestialBodyComponent).
            // Motor itkisi, yakıt, yönelim dinamiği ve iniş kuralları betikte: Scripts/AyGorevi.cpp (AyModulu).
            constexpr double R = 1737400.0;                 // m
            const double GM = Nebula::Ephemeris::Info(Nebula::Ephemeris::Body::Moon).gm;   // m³/s², JPL DE440
            // Tarih ve yer: 28 Nisan 2027 00:00 UT (JD 2461523,5), Ay'da 67° G, 44,5° B: LOLA haritasında yakın çevrenin
            // en düz noktası (6 km yarıçapta kot farkı ~24 m, düz bir krater tabanı; yükseklik −2,34 km). O anda Güneş
            // kuzeybatıda 17°, Dünya kuzeydoğuda 14° yükseklikte (ufuk dağları 4–8°), yedi gezegenin hepsi ufkun üstünde.
            // Güney yarıkürede Dünya kuzey göğündedir: pist (−Z, kuzey) ile Dünya ve Güneş aynı yönde, kameranın önünde.
            constexpr double Epoch = 2461523.5, SiteLatitude = -67.0, SiteLongitude = -44.5;
            using Nebula::Ephemeris::Body;
            // Yerel çerçeve (yıldızlar ve gök cisimleriyle aynı dönüşüm; motor: CelestialFrame::MoonSite).
            const Nebula::CelestialFrame::Site site = Nebula::CelestialFrame::MoonSite(Epoch, SiteLatitude, SiteLongitude);
            auto localOf = [&](const double eq[3]) {
                std::array<double, 3> v{};
                Nebula::CelestialMath::Apply(site.toLocal, eq, v.data());
                return v;
            };
            auto bodyDirection = [&](Body body, double& distance) {
                double eq[3];
                Nebula::Ephemeris::MoonCentric(body, Epoch, eq);
                distance = std::sqrt(eq[0] * eq[0] + eq[1] * eq[1] + eq[2] * eq[2]);
                for (double& v : eq) v /= distance;
                return localOf(eq);
            };
            // Coğrafi azimut (kuzeyden doğuya). Sahne: +X doğu, +Y başucu, kuzey −Z (sağ elli; StarField::CelestialToLocal).
            auto azimuthOf = [](const std::array<double, 3>& d) { return float(std::fmod(std::atan2(d[0], -d[2]) * 180.0 / 3.14159265358979323846 + 360.0, 360.0)); };
            // Motorun güneş azimutu +Z'den +X'e ölçülür (PbrRenderer SunDirection): coğrafi A → 180° − A.
            auto engineAzimuth = [](float geographic) { return 180.0f - geographic; };
            double sunDistance = 0.0, earthDistance = 0.0;
            const auto sunDirection = bodyDirection(Body::Sun, sunDistance);
            const auto earthDirection = bodyDirection(Body::Earth, earthDistance);
            const float SunAzimuth = azimuthOf(sunDirection);
            const float EarthAzimuth = azimuthOf(earthDirection);

            Nebula::SceneEnvironment& env = scene.environment;
            env.mode = Nebula::SimulationMode::Physics;
            env.gravity[0] = env.gravity[1] = env.gravity[2] = 0.0;   // düzgün alan yok: Ay'ın radyal çekimi
            env.mutualGravity = true;
            env.restitution = 0.1;                                    // regolit: neredeyse tam esnek olmayan çarpma
            env.fixedTimeStep = 1.0 / 240.0;
            env.showGrid = false;
            const float black[3] = { 0.0f, 0.0f, 0.0f };
            std::copy(black, black + 3, env.background);
            env.sunIntensity = 4.0f;
            const float sun[3] = { 1.0f, 0.98f, 0.95f };
            std::copy(sun, sun + 3, env.sunColor);
            // Atmosfer yok: gökten saçılan ışık yok; zeminden yansıyan zayıf ışık (yarıküre ortam ışığı).
            const float sky[3] = { 0.02f, 0.02f, 0.03f }, ground[3] = { 0.25f, 0.24f, 0.23f };
            std::copy(sky, sky + 3, env.skyColor);
            std::copy(ground, ground + 3, env.groundColor);
            env.ambientIntensity = 0.35f;
            env.shadows = true;
            env.shadowDistance = 90.0f;
            // Yıldızlı gök (yönü gök çerçevesi her karede günceller). Güneş aydınlığındaki pozlamada yıldızlar görünmez;
            // +13,5 EV yalnız yıldızlara uygulanan ek pozlamadır (uzun pozlamalı gök fotoğrafı gibi).
            env.stars = true;
            env.starExposureEV = 13.5f;
            // Ay merkezli serbest düşen ve Ay'la dönen gök çerçevesi: Güneş yönü, yıldızlar, ekliptik ve gök cisimleri
            // CelestialFrame::Update ile tarihten konur (sahne sonunda t = 0 için çağrılır).
            env.gravityFrame = "Ay";
            env.celestialFrame = true;
            env.epochJd = Epoch;
            env.siteLatitudeDeg = SiteLatitude;
            env.siteLongitudeDeg = SiteLongitude;

            // Ay çarpıştırıcısı: gerçek topoğrafya. Gövde çerçevesi (x asal meridyen, z kuzey kutbu) ← yerel (doğu, başucu,
            // güney): sütunlar bu üç birim vektörün gövde çerçevesindeki halidir.
            Nebula::ColliderComponent moonCollider;
            moonCollider.radius = float(R);
            moonCollider.reliefMap = "Assets/Moon/ay_yukseklik_16ppd.png";
            moonCollider.reliefBase = 1727400.0;   // LOLA ldem_16_uint: yarıçap = 1 727 400 m + 0,5 m × değer
            moonCollider.reliefScale = 0.5;
            {
                constexpr double Deg = 3.14159265358979323846 / 180.0;
                const double sp = std::sin(SiteLatitude * Deg), cp = std::cos(SiteLatitude * Deg);
                const double sl = std::sin(SiteLongitude * Deg), cl = std::cos(SiteLongitude * Deg);
                const double east[3] = { -sl, cl, 0.0 }, up[3] = { cp * cl, cp * sl, sp }, south[3] = { sp * cl, sp * sl, -cp };
                for (int r = 0; r < 3; ++r)
                {
                    moonCollider.reliefFrame[r * 3 + 0] = east[r];
                    moonCollider.reliefFrame[r * 3 + 1] = up[r];
                    moonCollider.reliefFrame[r * 3 + 2] = south[r];
                }
            }
            // İniş noktasının yüksekliği h₀ (harita yoksa 0 ve düz küre). Önce yalnız topoğrafyadan; kraterler eklenince
            // (yakın kraterlerin fırlatma örtüsü orijine cm mertebesinde uzanır) yeniden hesaplanır.
            double siteHeight = 0.0;
            {
                const Nebula::CraterTerrain::Shape dem = Nebula::CraterTerrain::MakeShape(moonCollider, R);
                const double up[3] = { 0.0, 1.0, 0.0 };
                if (dem.Valid()) siteHeight = Nebula::CraterTerrain::Height(dem, up);
                else moonCollider.reliefMap.clear();
            }
            double Rs = R + siteHeight;   // merkezden iniş noktasına uzaklık

            // Yükseklik (orijine göre) Rs yarıçaplı kürede: √(Rs² − x² − z²) − Rs, iptalsiz biçim.
            auto surfaceY = [&](double x, double z) { const double q = x * x + z * z; return -q / (Rs + std::sqrt(Rs * Rs - q)); };
            // Yüzey normalini +Y'ye taşıyan dönüş (Rz·Rx; dönüş sırası Z·Y·X).
            auto surfaceRotation = [&](double x, double z) {
                const double nx = x / Rs, nz = z / Rs;
                const double alpha = std::asin(nz), gamma = std::asin(-nx / std::cos(alpha));
                return Nebula::Geometry::Vec3{ float(alpha * 180.0 / 3.14159265358979323846), 0.0f, float(gamma * 180.0 / 3.14159265358979323846) };
            };
            auto material = [](Nebula::Entity& e, float r, float g, float b, float roughness, float metallic) {
                Nebula::SurfaceMaterial& m = e.meshRenderer->material;
                m.baseColor[0] = r; m.baseColor[1] = g; m.baseColor[2] = b;
                m.roughness = roughness;
                m.metallic = metallic;
                SetColor(e, r, g, b);
            };
            auto meshEntity = [&](const std::string& name, const char* mesh, Nebula::Geometry::Vec3 p, Nebula::Geometry::Vec3 s) -> Nebula::Entity& {
                Nebula::Entity& e = scene.CreateEntity(name);
                e.transform.position = p;
                e.transform.scale = s;
                e.meshRenderer = Nebula::MeshRendererComponent{};
                e.meshRenderer->mesh = mesh;
                return e;
            };

            // Tekrarlanabilir sözde rastgele sayılar (Knuth MMIX doğrusal eşlik üreteci): sahne her üretimde aynı.
            uint64_t seed = 0x5EED1969ull;
            auto random = [&](double lo, double hi) {
                seed = seed * 6364136223846793005ull + 1442695040888963407ull;
                return lo + (hi - lo) * double(seed >> 11) / double(1ull << 53);
            };

            // Kraterler: Ay yüzeyine oyulur (CraterTerrain: Pike 1977 profili). Çarpışma, temas, irtifa ışını ve yüzey ağı
            // aynı yükseklik fonksiyonunu kullanır. İniş bölgesindekiler elle yerleştirildi { x, z, yarıçap (m) }; pist, üs ve
            // başlangıç noktası etki bölgelerinin (3 Rc) dışında kalır.
            constexpr double PadX = -8.0, PadZ = -70.0;
            constexpr double BaseX = PadX + 40.0, BaseZ = PadZ - 12.0;
            std::vector<Nebula::CraterFeature> craterList;
            auto craterAt = [&](double x, double z, double radius) {
                const double q = x * x + z * z;
                Nebula::CraterFeature c;
                c.direction[0] = x / Rs; c.direction[1] = std::sqrt(Rs * Rs - q) / Rs; c.direction[2] = z / Rs;
                c.radius = radius;
                craterList.push_back(c);
            };
            const double nearCraters[][3] = { { 30.0, -130.0, 22.0 }, { -45.0, -95.0, 14.0 }, { 55.0, -40.0, 9.0 }, { -40.0, 10.0, 18.0 },
                { 70.0, 40.0, 30.0 }, { -90.0, -150.0, 40.0 }, { 10.0, 60.0, 12.0 }, { -70.0, -30.0, 7.0 }, { 110.0, -110.0, 26.0 },
                { -20.0, -190.0, 16.0 }, { 140.0, 10.0, 35.0 }, { -130.0, 60.0, 28.0 } };
            for (const auto& c : nearCraters) craterAt(c[0], c[1], c[2]);
            // Uzak kraterler: denge (doygunluk) boyut dağılımı N(>D) ∝ D⁻² (Gault 1970, Radio Science 5, 273). Kraterlerin
            // uzaklığı log-düzgün dağılır, yarıçap Rmin(s) / √U ile örneklenir (yakında küçük, uzakta büyük). Üst sınır
            // Rc ≤ 1,5 km: LOLA haritası (~1,9 km/piksel) bundan büyük kraterleri zaten içerir; bunlar haritanın çözemediği
            // ölçekteki ayrıntıdır (sentetik, gerçek konumları değildir).
            for (int attempt = 0, placedCraters = 0; attempt < 2000 && placedCraters < 150; ++attempt)
            {
                const double s = 160.0 * std::pow(60000.0 / 160.0, random(0.0, 1.0));
                const double phi = random(0.0, 2.0 * 3.14159265358979323846);
                const double radius = std::min({ NebulaApp::TerrainMesh::MinimumCraterRadius(s) / std::sqrt(random(0.02, 1.0)), 1500.0, 0.3 * s });
                const double x = s * std::cos(phi), z = s * std::sin(phi);
                const double keepOut = 3.0 * radius + 15.0;
                if (std::hypot(x - PadX, z - PadZ) < keepOut || std::hypot(x - BaseX, z - BaseZ) < keepOut + 20.0 || std::hypot(x, z) < keepOut) continue;
                bool overlaps = false;   // aynı boyda kraterler iç içe binmesin (görsel çeşitlilik); küçük-büyük örtüşmesi serbest
                for (const Nebula::CraterFeature& c : craterList)
                {
                    const double cx = c.direction[0] * Rs, cz = c.direction[2] * Rs;
                    if (std::hypot(x - cx, z - cz) < 1.2 * (radius + c.radius) && std::max(radius, c.radius) < 2.5 * std::min(radius, c.radius)) { overlaps = true; break; }
                }
                if (overlaps) continue;
                const double theta = s / Rs;
                Nebula::CraterFeature c;
                c.direction[0] = std::sin(theta) * std::cos(phi); c.direction[1] = std::cos(theta); c.direction[2] = std::sin(theta) * std::sin(phi);
                c.radius = radius;
                craterList.push_back(c);
                ++placedCraters;
            }
            moonCollider.craters = craterList;
            Nebula::CraterTerrain::Shape relief = Nebula::CraterTerrain::MakeShape(moonCollider, R);
            {
                const double up[3] = { 0.0, 1.0, 0.0 };
                siteHeight = Nebula::CraterTerrain::Height(relief, up);
                Rs = R + siteHeight;   // krater yönleri cm farkla önceki Rs'ye göre: etkisi ihmal edilebilir (~10⁻⁸ rad)
            }
            // Pist tesviyesi: sekizgen pistin (r 7,7 m) altı 8 m yarıçapta düz (yükseklik pist merkezindeki arazi), 12 m'de
            // araziye geçer. Tesviyesiz LOLA eğimi (~0,2°) sürtünmesiz temasta (fizik kipi) duran aracı kaydırır.
            {
                const double y = -(PadX * PadX + PadZ * PadZ) / (Rs + std::sqrt(Rs * Rs - PadX * PadX - PadZ * PadZ));
                Nebula::TerrainPad pad;
                const double l = std::sqrt(PadX * PadX + (Rs + y) * (Rs + y) + PadZ * PadZ);
                pad.direction[0] = PadX / l; pad.direction[1] = (Rs + y) / l; pad.direction[2] = PadZ / l;
                pad.radius = 8.0;
                pad.blend = 12.0;
                pad.height = Nebula::CraterTerrain::Height(relief, pad.direction);
                moonCollider.pads.push_back(pad);
                relief = Nebula::CraterTerrain::MakeShape(moonCollider, R);
            }

            // Ay: topoğrafyalı küre çarpıştırıcısı + kütle (görünmez) ve bütün kürenin yüzeyi (öbekli LOD, LROC renkleri;
            // krater içleri kendi gölgesini alır). Çerçeve Ay'la döner: yönelim birim (yükseklik çerçevesi yereldir).
            Nebula::CelestialBodies::AddCenterBody(scene, Body::Moon, moonCollider, Nebula::Geometry::DVec3{ 0.0, -Rs, 0.0 },
                "Assets/Moon/ay_renk_8k.jpg", 0.97f, false, false);

            // Gök cisimleri: Güneş, Dünya ve yedi gezegen; gerçek boyut, uzaklık ve yönde (CelestialBodies::AddSkyBodies).
            // Kinematik ve kütleli (GM/G): Ay merkezli çerçevede gelgit ivmesi verir. HUD işareti ve gök haritası (M).
            Nebula::CelestialBodies::AddSkyBodies(scene, Body::Moon);

            // Uluslararası Uzay İstasyonu: Dünya yörüngesinde, dairesel 420 km, eğiklik 51,6° (NASA ISS Facts). Düğüm boylamı
            // ve faz temsilîdir (gerçek iki satırlık öğeler değil). Model (Assets/Models/Araclar/ISS.glb, gömülü dokular) kiriş
            // açıklığı 108,5 m olacak biçimde ölçeklenir (NASA: 108,5 m); yönelim LVLH (model +X hız, +Z yörünge normali).
            {
                constexpr double EarthRadius = 6378137.0;   // m, ekvator yarıçapı (WGS 84)
                Nebula::Entity& iss = meshEntity("ISS", "model:Assets/Models/Araclar/ISS.glb", { 0.0f, 0.0f, 0.0f }, { 1.445f, 1.445f, 1.445f });
                iss.meshRenderer->castShadows = false;
                iss.celestial = Nebula::CelestialBodyComponent{};
                iss.celestial->body = -1;
                iss.celestial->parent = static_cast<int>(Body::Earth);
                iss.celestial->semiMajorAxis = EarthRadius + 420e3;
                iss.celestial->inclinationDeg = 51.6;
                iss.celestial->raanDeg = 120.0;
                iss.marker = Nebula::MarkerComponent{};
                iss.marker->label = "ISS";
                iss.orbitLine = Nebula::OrbitLineComponent{};
                iss.orbitLine->color[0] = 0.45f; iss.orbitLine->color[1] = 0.75f; iss.orbitLine->color[2] = 1.0f; iss.orbitLine->color[3] = 0.55f;   // Orion çizgisiyle aynı belirginlikte, mavi
                iss.marker->color[0] = 0.85f; iss.marker->color[1] = 0.9f; iss.marker->color[2] = 1.0f;
            }

            // Orion (Artemis): 100 km dairesel Ay yörüngesinde, dinamik (Ay'ın çekimi + gelgit + dönen çerçeve ivmeleri).
            // Başlangıçta iniş bölgesinin tam üstünde, yerel kuzeye (−Z) gider: eylemsiz hız √(GM/r), dönen çerçevede
            // v = v_eylemsiz − ω × r. Kütle ~26,5 t (Orion + Avrupa servis modülü, NASA Orion Reference Guide).
            // Yörünge düzlemi iniş yerinden geçer (yerel kuzey–güney, x = 0); faz θ > 0 iniş yerinin ilerisi (−Z yönü).
            constexpr double OrbitAltitude = 100e3;
            double siteOmega[3], siteOmegaDot[3];
            Nebula::CelestialFrame::MoonSiteRotation(Epoch, SiteLatitude, SiteLongitude, siteOmega, siteOmegaDot);
            auto orbitState = [&](double phase, Nebula::Geometry::DVec3& position, double velocity[3]) {
                const double rOrbit = R + OrbitAltitude, vc = std::sqrt(GM / rOrbit);
                // 0.0 − x: faz 0'da işaretli sıfır (−0) yazılmasın (sahne dosyası kararlı kalsın)
                const double r[3] = { 0.0, rOrbit * std::cos(phase), 0.0 - rOrbit * std::sin(phase) };
                const double v[3] = { 0.0, 0.0 - vc * std::sin(phase), 0.0 - vc * std::cos(phase) };
                const double* w = siteOmega;
                const double wr[3] = { w[1] * r[2] - w[2] * r[1], w[2] * r[0] - w[0] * r[2], w[0] * r[1] - w[1] * r[0] };
                position = Nebula::Geometry::DVec3{ r[0], r[1] - Rs, r[2] };
                for (int k = 0; k < 3; ++k) velocity[k] = v[k] - wr[k];
            };
            constexpr double DegToRad = 3.14159265358979323846 / 180.0;
            // Orion'un fazı: kalkışta 10° geride (kalkış ~7 dk sürer, araç alçak yörüngede yetişir); Orion'dan inişte iniş
            // yerinden 150° önce (yörüngeden çıkış ve güçlü iniş için zaman); diğerlerinde iniş yerinin üstünde.
            const double orionPhase = scenario == ScenePreset::MoonAscentToOrion ? -10.0 * DegToRad
                : scenario == ScenePreset::OrionToMoon ? -150.0 * DegToRad : 0.0;
            {
                Nebula::Entity& orion = meshEntity("Orion", "model:Assets/Models/Araclar/orion_artemis.glb",
                    { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f });
                orion.rigidBody = Nebula::RigidBodyComponent{};
                orbitState(orionPhase, orion.transform.position, orion.rigidBody->velocity);
                orion.transform.rotationDeg = { float(-90.0 - orionPhase / DegToRad), 0.0f, 0.0f };   // burun (+Y) gidiş yönüne
                orion.meshRenderer->castShadows = false;
                orion.rigidBody->mass = 26500.0;
                orion.rigidBody->useGravity = false;
                orion.rigidBody->mutualGravity = true;
                orion.marker = Nebula::MarkerComponent{};
                orion.marker->label = "Orion";
                orion.marker->color[0] = 1.0f; orion.marker->color[1] = 0.8f; orion.marker->color[2] = 0.4f;
                orion.orbitLine = Nebula::OrbitLineComponent{};
                orion.orbitLine->color[0] = 1.0f; orion.orbitLine->color[1] = 0.8f; orion.orbitLine->color[2] = 0.4f; orion.orbitLine->color[3] = 0.5f;
            }
            Nebula::CelestialFrame::Update(scene, Epoch);   // gök cisimleri, Güneş, yıldızlar: t = 0

            // Modeller tools/generate_moon_assets.py ile koddan üretilir (glTF 2.0, metre, +Y yukarı, ön −Z; kendi PBR
            // malzemeleriyle). Bir nesneyi yüzeye oturtmak için konum yüzey yüksekliğinde, dönüş yüzey normaline göre.
            const std::string Models = "model:Assets/Models/AyGorevi/";
            // Arazi noktası: Rs küresinin noktası (x, y_küre, z) + (h(u) − h₀) u (u merkezden birim yön; topoğrafya ve
            // kraterler dahil).
            auto groundPoint = [&](double x, double z) {
                const double y = surfaceY(x, z);
                const double u[3] = { x / Rs, (Rs + y) / Rs, z / Rs };
                const double h = Nebula::CraterTerrain::Height(relief, u) - siteHeight;
                return std::array<double, 3>{ x + h * u[0], y + h * u[1], z + h * u[2] };
            };
            auto placed = [&](const std::string& name, const std::string& file, double x, double z, float yawDeg, float scale, float lift = 0.0f) -> Nebula::Entity& {
                const auto g = groundPoint(x, z);
                Nebula::Entity& e = meshEntity(name, "", { float(g[0]), float(g[1]) + lift * scale, float(g[2]) }, { scale, scale, scale });
                e.meshRenderer->mesh = Models + file;
                Nebula::Geometry::Vec3 r = surfaceRotation(x, z);
                r.y = yawDeg;                          // Rz·Ry·Rx; yüzey eğimi ~10⁻⁴ rad: sıra etkisi ihmal edilebilir
                e.transform.rotationDeg = r;
                return e;
            };
            auto staticCollider = [](Nebula::Entity& e, float localRadius) {
                e.collider = Nebula::ColliderComponent{};
                e.collider->radius = localRadius;      // dünya yarıçapı = yerel × en büyük ölçek
            };
            // İniş pisti: sinterlenmiş regolit, ışıklı halka ve kenar lambaları; ileri yönde (−Z) 70 m
            {
                Nebula::Entity& pad = placed("İniş pisti", "inis_pisti.glb", PadX, PadZ, 0.0f, 1.0f);
                pad.meshRenderer->castShadows = false;
                pad.marker = Nebula::MarkerComponent{};
                pad.marker->label = "Pist";
                pad.marker->color[0] = 0.35f; pad.marker->color[1] = 1.0f; pad.marker->color[2] = 0.55f;
                for (double dx : { -8.5, 8.5 })
                {
                    Nebula::Entity& l = scene.CreateEntity("Pist ışığı");
                    l.transform.position = { float(PadX + dx), float(groundPoint(PadX + dx, PadZ)[1]) + 1.5f, float(PadZ) };
                    l.light = Nebula::LightComponent{};
                    l.light->color[0] = 0.3f; l.light->color[1] = 1.0f; l.light->color[2] = 0.5f;
                    l.light->intensity = 40.0f;
                    l.light->range = 25.0f;
                }
                // Yaklaşma yolu işaret direkleri (başlangıçtan piste)
                for (int i = 1; i <= 4; ++i)
                    for (double side : { -11.0, 11.0 })
                        placed("İşaret direği", "isaret_diregi.glb", PadX + side, PadZ + 12.0 * i + 6.0, 0.0f, 1.0f);
            }

            // Yüzey üssü: pistin 40 m doğusunda (yaşam modülü, güneş panelleri, anten, gezgin, kargo)
            {
                const double bx = BaseX, bz = BaseZ;
                staticCollider(placed("Yaşam modülü", "yasam_modulu.glb", bx, bz, -15.0f, 1.0f), 4.6f);
                Nebula::Entity& light = scene.CreateEntity("Üs ışığı");
                light.transform.position = { float(bx - 2.0), float(groundPoint(bx - 2.0, bz - 5.0)[1]) + 3.0f, float(bz - 5.0) };
                light.light = Nebula::LightComponent{};
                light.light->color[0] = 1.0f; light.light->color[1] = 0.8f; light.light->color[2] = 0.55f;
                light.light->intensity = 30.0f;
                light.light->range = 18.0f;
                // Paneller Güneş'e döner: kanat normali −Z'den yukarı (14°) eğik; yaw = Güneş azimutu − 180°.
                for (int i = 0; i < 3; ++i)
                    staticCollider(placed("Güneş paneli", "gunes_paneli.glb", bx + 14.0 + 7.0 * i, bz + 10.0 - 3.0 * i, engineAzimuth(SunAzimuth) - 180.0f, 1.0f), 3.6f);
                staticCollider(placed("Haberleşme anteni", "anten.glb", bx - 10.0, bz + 9.0, engineAzimuth(EarthAzimuth) - 180.0f, 1.0f), 2.6f);
                staticCollider(placed("Gezgin", "gezgin.glb", bx - 7.0, bz - 9.0, 35.0f, 1.0f), 1.6f);
                const double crates[][3] = { { 6.0, -6.0, 10.0 }, { 7.4, -5.6, 40.0 }, { 6.6, -7.4, -20.0 }, { -5.0, 7.0, 5.0 } };
                for (const auto& c : crates) staticCollider(placed("Kargo", "kargo.glb", bx + c[0], bz + c[1], float(c[2]), 1.0f), 0.9f);
            }

            // Regolit malzemesi (Ay yüzeyiyle aynı): kraterler ve kayalar zeminle aynı albedo ve dokuyu taşır. Modellerde UV
            // yok: doku yerel (ölçeksiz) uzayda üç düzlemli eşlenir; uvScale = metre başına tekrar için yerel birimin boyu / 6.
            auto regolith = [&](Nebula::Entity& e, float localUnitMeters, float r, float g, float b) {
                e.meshRenderer->useModelMaterials = false;
                material(e, r, g, b, 0.97f, 0.0f);
                e.meshRenderer->material.baseColorMap = "builtin:noise";
                e.meshRenderer->material.uvScale = localUnitMeters / 6.0f;
            };

            // Kayalar: 6 biçimli kaya modelinden 48 tane; pist ve üs çevresi boş bırakılır. Büyükler (> 1,2 m) durağan küre
            // çarpıştırıcılıdır (çarpmak kaza demektir); küçükler görsel.
            int rockCount = 0;
            for (int attempt = 0; attempt < 400 && rockCount < 48; ++attempt)
            {
                const double x = random(-120.0, 120.0), z = random(-180.0, 60.0);
                const double size = std::pow(random(0.0, 1.0), 2.2) * 3.2 + 0.25;
                const double dPad = std::hypot(x - PadX, z - PadZ), dBase = std::hypot(x - (PadX + 40.0), z - (PadZ - 12.0));
                if (dPad < 14.0 || dBase < 26.0 || std::hypot(x, z) < 8.0) continue;
                const int variant = 1 + rockCount % 6;
                Nebula::Entity& rock = placed("Kaya", "kaya_" + std::to_string(variant) + ".glb", x, z, float(random(0.0, 360.0)), float(size), 0.2f);
                regolith(rock, float(size), 0.40f, 0.39f, 0.37f);
                if (size > 1.2) staticCollider(rock, 0.7f);
                ++rockCount;
            }

            // İniş modülü (rijit cisim + küre çarpıştırıcı + betik): üretilmiş model; burun +Y, ön −Z; ayak tabanları
            // gövde merkezinin 1,5 m altında (çarpıştırıcı yarıçapı). Alev ayrı görsel nesne: betik itkiyle boyunu ayarlar.
            constexpr float BodyRadius = 1.5f, StartHeight = 150.0f;
            {
                Nebula::Entity& body = meshEntity("Ay modülü", "", { 0.0f, StartHeight, 0.0f }, { 1.0f, 1.0f, 1.0f });
                body.meshRenderer->mesh = Models + "ay_modulu.glb";
                body.rigidBody = Nebula::RigidBodyComponent{};
                body.rigidBody->mass = 2550.0;                    // betik kuru kütle + yakıt olarak yeniden yazar
                body.rigidBody->useGravity = false;
                body.rigidBody->mutualGravity = true;
                body.collider = Nebula::ColliderComponent{};
                body.collider->radius = BodyRadius;
                // İz yok: geçmiş yol yerine yörünge çizgisi (gelecek) ve hedef yörünge tüneli gösterilir.
                body.orbitLine = Nebula::OrbitLineComponent{};
                body.orbitLine->color[0] = 0.4f; body.orbitLine->color[1] = 1.0f; body.orbitLine->color[2] = 0.6f; body.orbitLine->color[3] = 0.55f;
                // Kokpit: ön pencerelerin (y 0,55–0,85, ön yüz −Z) hemen önünde; bakış öne ve 15° aşağı (iniş görüşü).
                body.cockpit = Nebula::CockpitComponent{};
                body.cockpit->eye[0] = 0.0f; body.cockpit->eye[1] = 0.72f; body.cockpit->eye[2] = -0.72f;
                body.cockpit->forward[0] = 0.0f; body.cockpit->forward[1] = -0.259f; body.cockpit->forward[2] = -0.966f;
                body.cockpit->fovDeg = 75.0f;
                switch (scenario)
                {
                case ScenePreset::MoonAscentToOrion:
                {
                    // Pistin üzerinde duruyor (çarpıştırıcı küresi yüzeye değer).
                    const auto g = groundPoint(PadX, PadZ);
                    body.transform.position = Nebula::Geometry::DVec3{ g[0], g[1] + BodyRadius + 0.05, g[2] };
                    body.script = Nebula::ScriptComponent{ "AydanOrion", true };
                    break;
                }
                case ScenePreset::OrionRendezvous:
                    orbitState(orionPhase - 5000.0 / (R + OrbitAltitude), body.transform.position, body.rigidBody->velocity);
                    body.script = Nebula::ScriptComponent{ "OrionBulusma", true };
                    break;
                case ScenePreset::OrionToMoon:
                    orbitState(orionPhase - 60.0 / (R + OrbitAltitude), body.transform.position, body.rigidBody->velocity);
                    body.script = Nebula::ScriptComponent{ "OriondanAy", true };
                    break;
                default:
                    body.rigidBody->velocity[1] = -6.0;           // m/s
                    body.rigidBody->velocity[2] = -4.0;           // pistin yönünde
                    body.script = Nebula::ScriptComponent{ "AyModulu", true };
                    break;
                }
            }
            {
                Nebula::Entity& flame = meshEntity("Ay modülü/alev", "Cone", { 0.0f, StartHeight - 2.0f, 0.0f }, { 0.42f, 1.0f, 0.42f });
                flame.transform.rotationDeg = { 180.0f, 0.0f, 0.0f };   // tepe aşağıda
                material(flame, 1.0f, 0.6f, 0.2f, 1.0f, 0.0f);
                flame.meshRenderer->material.emissive[0] = 1.0f;
                flame.meshRenderer->material.emissive[1] = 0.55f;
                flame.meshRenderer->material.emissive[2] = 0.15f;
                flame.meshRenderer->material.emissiveStrength = 6.0f;
                flame.meshRenderer->castShadows = false;
                flame.meshRenderer->visible = false;
                // Ana motor: ağız gövdenin 1,22 m altında; boy gazla 0,8 → 3,6 m (Engine/Vehicle/Thrusters, grup 1).
                flame.thruster = Nebula::ThrusterComponent{};
                flame.thruster->vehicle = "Ay modülü";
                flame.thruster->mount[1] = -1.22f;
                flame.thruster->radius = 0.42f;
                flame.thruster->length = 3.6f;
                flame.thruster->minLength = 0.8f;
                flame.thruster->group = 1;
            }
            // RCS: çıkış katının köşegenlerindeki dört dörtlü (modelle aynı yerleşim, tools/generate_moon_assets.py):
            // dörtlü merkezi (0,9 cos a, 0,72, 0,9 sin a), a = 45° + k·90°; nozullar yukarı, aşağı ve iki teğet yönde,
            // ağız merkezden 0,20 m. Düzeyleri betiğin öteleme/dönme komutundan seçilir (grup 0).
            for (int k = 0; k < 4; ++k)
            {
                const double a = (45.0 + 90.0 * k) * 3.14159265358979323846 / 180.0;
                const float cx = float(0.9 * std::cos(a)), cz = float(0.9 * std::sin(a));
                const float tx = float(-std::sin(a)), tz = float(std::cos(a));
                const float dirs[4][3] = { { 0.0f, 1.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, { tx, 0.0f, tz }, { -tx, 0.0f, -tz } };
                for (const auto& d : dirs)
                {
                    Nebula::Entity& jet = meshEntity("Ay modülü/RCS", "Cone", { 0.0f, StartHeight, 0.0f }, { 0.05f, 0.3f, 0.05f });
                    material(jet, 1.0f, 0.9f, 0.75f, 1.0f, 0.0f);
                    jet.meshRenderer->material.emissive[0] = 1.0f;
                    jet.meshRenderer->material.emissive[1] = 0.85f;
                    jet.meshRenderer->material.emissive[2] = 0.6f;
                    jet.meshRenderer->material.emissiveStrength = 4.0f;
                    jet.meshRenderer->castShadows = false;
                    jet.meshRenderer->visible = false;
                    jet.thruster = Nebula::ThrusterComponent{};
                    jet.thruster->vehicle = "Ay modülü";
                    jet.thruster->mount[0] = cx + 0.2f * d[0];
                    jet.thruster->mount[1] = 0.72f + 0.2f * d[1];
                    jet.thruster->mount[2] = cz + 0.2f * d[2];
                    for (int i = 0; i < 3; ++i) jet.thruster->direction[i] = d[i];
                    // Tork referansı dörtlülerin düzlemi (0, 0,72, 0): betiğin dinamiği ötelemeyi torksuz uygular (itki
                    // çizgisi kütle merkezinden geçer); dağıtım da aynı varsayımla öteleme için yalnız o eksendeki
                    // nozulları yakar, yunuslama dengeleyen dikey jetler gerekmez.
                    jet.thruster->pivot[1] = 0.72f;
                    jet.thruster->radius = 0.06f;
                    jet.thruster->length = 0.7f;
                    jet.thruster->minLength = 0.2f;
                }
            }
            break;
        }

        case ScenePreset::IssToMoon:
        case ScenePreset::MoonToIss:
            BuildEarthMoonTransfer(scene, preset);
            break;

        case ScenePreset::ArtemisTli:
            BuildArtemisScene(scene, ArtemisSection::Tli);
            break;
        case ScenePreset::ArtemisFlyby:
            BuildArtemisScene(scene, ArtemisSection::Flyby);
            break;
        case ScenePreset::ArtemisLaunch:
            BuildArtemisScene(scene, ArtemisSection::Launch);
            break;
        case ScenePreset::ArtemisOrbit:
            BuildArtemisScene(scene, ArtemisSection::Orbit);
            break;
        case ScenePreset::ArtemisReturn:
            BuildArtemisScene(scene, ArtemisSection::Return);
            break;
        case ScenePreset::IssDefense:
            BuildIssDefenseScene(scene);
            break;

        case ScenePreset::SolarSystem:
        {
            // Ana menü arka planı: Güneş merkezli, dönmeyen gök çerçevesi. Konumlar JPL ortalama elemanlarından (gerçek uzaklık
            // ve yön, Ephemeris.h); oynatıcı menüde tarihi bugüne alır. Yıldızlar BSC5 (özdevinimli, PSF), sönük yıldızlar ve
            // Samanyolu NASA SVS Deep Star Maps 2020 dokusu (J2000, StarField.h).
            // ŞEMATİK BOYUT (görselleştirme, fizik değil): gerçek boyutta gezegenler AU uzaklıktan piksel altında kalır;
            // gezegen yarıçapları ×1500, Güneş ×5 büyütülür. Ay, büyütülmüş Dünya'nın içinde kalacağından gösterilmez;
            // atmosfer (gerçek ölçekte, büyütülmüş gezegenin içinde kalır) kaldırılır.
            using Body = Nebula::Ephemeris::Body;
            constexpr double PlanetScale = 1500.0, SunScale = 5.0;
            constexpr double AstronomicalUnit = 1.495978707e11;   // m (IAU 2012 B2)
            Nebula::SceneEnvironment& env = scene.environment;
            env.mode = Nebula::SimulationMode::Physics;
            env.gravity[0] = env.gravity[1] = env.gravity[2] = 0.0;
            env.showGrid = false;
            const float black[3] = { 0.0f, 0.0f, 0.0f };
            std::copy(black, black + 3, env.background);
            std::copy(black, black + 3, env.skyColor);
            std::copy(black, black + 3, env.groundColor);
            env.ambientIntensity = 0.0f;
            env.shadows = false;
            env.sunIntensity = 4.0f;   // Güneş ışınımı 1 AU'da (sahne ışık birimi); yıldız kalibrasyonu da buna göre
            env.stars = true;
            // Yıldız pozlaması: gündüz (Güneş'e uyumlu) pozlamada yıldızlar ve Samanyolu fiziksel olarak görünmez; menüde
            // uzun pozlamalı gök fotoğrafı gibi belirgin olsunlar diye yalnız yıldız katmanı +20 EV pozlanır
            // (bkz. SceneEnvironment::starExposureEV).
            env.starExposureEV = 20.0f;
            env.starBackground = "Assets/Sky/milkyway_2020_4k.hdr";
            env.gravityFrame = "Güneş";
            env.celestialFrame = true;
            env.frameBody = static_cast<int>(Body::Sun);
            env.frameRotating = false;
            env.epochJd = 2461391.5;   // 17 Aralık 2026 (oynatıcı menüde bugüne alır)
            // Eksenler Güneş'in kuzey kutbunda (+Y = Güneş dönme ekseni, ekliptik normaline 7,25°).
            env.siteLatitudeDeg = 89.9;
            env.siteLongitudeDeg = 0.0;
            Nebula::CelestialBodies::AddSkyBodies(scene, Body::Count);
            for (Nebula::Entity& e : scene.Entities())
            {
                if (!e.celestial) continue;
                const auto body = static_cast<Body>(e.celestial->body);
                const double r = Nebula::Ephemeris::Info(body).radius * (body == Body::Sun ? SunScale : PlanetScale);
                e.transform.scale = { float(r), float(r * Nebula::Ephemeris::Info(body).polarRatio), float(r) };
                if (e.marker) e.marker->bodyRadius = r;
                e.collider.reset();
                e.atmosphere.reset();
                if (body == Body::Moon) e.active = false;
                if (body == Body::Sun)
                {
                    // Güneş nokta ışıktır: ters kare yasası, 1 AU'da ışınım = sunIntensity (PbrShaders.h nokta ışık).
                    // Yönlü güneş ışığı Güneş merkezli çerçevede kapalıdır (PbrSceneRenderer::LightingFrom).
                    e.light = Nebula::LightComponent{};
                    std::copy(env.sunColor, env.sunColor + 3, e.light->color);
                    e.light->intensity = float(env.sunIntensity * AstronomicalUnit * AstronomicalUnit);
                    e.light->range = float(100.0 * AstronomicalUnit);
                }
            }
            Nebula::CelestialFrame::Update(scene, env.epochJd);
            break;
        }

        default:
            break;
        }
    }
}
