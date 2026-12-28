#include "MissionScenes.h"

#include "Engine/Math/CelestialMath.h"
#include "Engine/Math/Geodesy.h"
#include "Engine/Physics/CelestialBodies.h"
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Orbital/Kepler.h"
#include "Engine/Physics/Ephemeris.h"
#include "Engine/Vehicle/Appendages.h"
#include "Engine/Vehicle/Thrusters.h"
#include "Runtime/Project/MissionPackage.h"
#include "Runtime/Scene/SceneRuntime.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    namespace
    {
        using Body = Nebula::Ephemeris::Body;
        namespace CF = Nebula::CelestialFrame;
        constexpr double Day = 86400.0;
        constexpr double DegRad = 3.14159265358979323846 / 180.0;
        constexpr double EarthEquatorialRadius = Nebula::Geodesy::Wgs84A;

        double Norm(const double a[3]) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }
        void Cross(const double a[3], const double b[3], double o[3])
        {
            o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
        }

        Nebula::Entity& MeshEntity(Nebula::Scene& scene, const std::string& name, const std::string& mesh, double radius)
        {
            Nebula::Entity& e = scene.CreateEntity(name);
            e.meshRenderer = Nebula::MeshRendererComponent{};
            e.meshRenderer->mesh = mesh;
            e.meshRenderer->castShadows = false;
            e.transform.scale = { float(radius), float(radius), float(radius) };
            return e;
        }

        // Dünya merkezli, dönmeyen gök çerçevesi (ortam ve Dünya yüzeyi):
        // WGS 84 + kara yüksekliği, Blue Marble renk, gece ışıkları, bulut; Ay çarpıştırıcılı, Güneş ve gezegenler. Dönüş:
        // Dünya merkezinin sahnedeki konumu ve J2000 → sahne dönüşümü.
        struct EarthFrame { Nebula::Geometry::DVec3 center; CF::Site site; };

        EarthFrame BuildEarthFrame(Nebula::Scene& scene, double epoch, bool rotating = false, double SiteLatitude = 28.5,
            double SiteLongitude = -80.6)   // varsayılan eksen yönü: Kennedy Uzay Merkezi
        {
            const double Re = Nebula::Ephemeris::Info(Body::Earth).radius;
            Nebula::SceneEnvironment& env = scene.environment;
            env.mode = Nebula::SimulationMode::Physics;
            env.gravity[0] = env.gravity[1] = env.gravity[2] = 0.0;
            env.mutualGravity = true;
            env.restitution = 0.1;
            env.fixedTimeStep = 1.0 / 60.0;
            env.showGrid = false;
            const float black[3] = { 0.0f, 0.0f, 0.0f };
            std::copy(black, black + 3, env.background);
            env.sunIntensity = 4.0f;
            // Atmosfer dışı Güneş aydınlığı (güneş aydınlık sabiti, Darula, Kittler & Gueymard 2005): fiziksel pozlama ölçeği.
            env.sunIlluminanceLux = 133800.0f;
            const float sky[3] = { 0.02f, 0.02f, 0.03f }, ground[3] = { 0.05f, 0.06f, 0.08f };
            std::copy(sky, sky + 3, env.skyColor);
            std::copy(ground, ground + 3, env.groundColor);
            env.ambientIntensity = 0.0f;
            env.shadows = false;
            env.stars = true;
            env.starExposureEV = 0.0f;
            env.starBackground = "Assets/Sky/milkyway_2020_4k.hdr";
            env.gravityFrame = "Dünya";
            env.celestialFrame = true;
            env.frameBody = static_cast<int>(Body::Earth);
            env.frameRotating = rotating;
            env.epochJd = epoch;
            env.siteLatitudeDeg = SiteLatitude;
            env.siteLongitudeDeg = SiteLongitude;
            EarthFrame f{ { 0.0, -Re, 0.0 }, CF::FrameSite(env, epoch) };
            {
                Nebula::ColliderComponent earthCollider;
                earthCollider.radius = float(Re);
                earthCollider.reliefMap = "Assets/Earth/dunya_yukseklik_8k.png";
                earthCollider.reliefBase = 6352000.0;
                earthCollider.reliefScale = 0.5;
                Nebula::CelestialBodies::ModelToBodyFrame(earthCollider.reliefFrame);
                const size_t earthIndex = Nebula::CelestialBodies::AddCenterBody(scene, Body::Earth, earthCollider, f.center,
                    "Assets/Earth/dunya_renk_8k.jpg", 0.6f, true);
                // Gece ışıkları ve bulutlar: eski Dünya–Ay sahnesinin açıklamasıyla aynı.
                Nebula::Entity& surface = scene.Entities()[earthIndex + 1];
                Nebula::SurfaceMaterial& m = surface.meshRenderer->material;
                m.emissiveMap = "Assets/Earth/dunya_gece_8k.jpg";
                m.emissive[0] = m.emissive[1] = m.emissive[2] = 1.0f;
                constexpr double NightPeakRadiance = 2.0e-3, SolarConstant = 1361.0;
                m.emissiveStrength = float(NightPeakRadiance * env.sunIntensity / SolarConstant);
                // Kademeli görüntü (Assets/Earth/Paftalar/KAYNAK.txt): bulutsuz Blue Marble Nisan 2004 taban düzeyleri
                // (z0–z5) + Kennedy Uzay Merkezi çevresinde USGS NAIP ortofotoları (z7–z12, ~10 m/piksel). Bulutlar ayrı katman.
                m.imagery = "Assets/Earth/Paftalar";
                // Gece ışıkları ayrıntısı (Assets/Earth/Paftalar_gece/KAYNAK.txt): Black Marble 2016, küresel 3 km (z0–z3) ve
                // saha çevresinde 500 m (z4–z7). Ton emissiveMap'ten, parlaklık bu piramitten (Brovey birleştirmesi).
                m.nightImagery = "Assets/Earth/Paftalar_gece";
                env.autoExposure = true;
                // Merkez ağırlıklı ölçüm + yüzdelik penceresi (PostProcessChain): kovalama kamerasının merkezindeki araç
                // ölçülür; uzayın sönük arka planı ve Güneş diski/alev gibi aşırı parlak uçlar ölçümü ele geçirmez.
                env.exposureCenterWeighted = true;
                env.exposureCenterSigma = 0.2f;
                env.exposureLowPercent = 0.6f;
                env.exposureHighPercent = 0.98f;
                if (Nebula::Entity& earth = scene.Entities()[earthIndex]; earth.atmosphere)
                    earth.atmosphere->cloudMap = "Assets/Earth/dunya_bulut.jpg";
            }
            Nebula::CelestialBodies::AddSkyBodies(scene, Body::Earth, { Body::Moon });
            return f;
        }

        // Orion kokpiti (araç içi görünüm, V): komutanın penceresi. Mürettebat modülü NASA baskı modelinden (tools/
        // orion_launch_parts.py): iki pencere koninin üst yarısında, gövdede 225° ve 315° azimutta (−Z, yerel düşey dışa yüzü),
        // y ≈ 1,26 m, dış yüzey yarıçapı ≈ 1,78 m. Bakış pencere normali (0,84 radyal, 0,54 eksen) ile boylam ekseni arasında
        // (normalden 24°). Göz camın 3 cm dışında: model kabuğu kapalı olmadığından iki yüzlü çizilir ve kabin içi modeli yoktur;
        // içeriden bakış kabuğun iç yüzünü gösterir.
        void AddOrionCockpit(Nebula::Entity& orion, float yOffset)
        {
            const float ang = 315.0f * 3.14159265f / 180.0f, cr = std::cos(ang), sr = std::sin(ang);
            Nebula::CockpitComponent c;
            c.eye[0] = 1.80f * cr; c.eye[1] = 1.28f + yOffset; c.eye[2] = 1.80f * sr;
            c.forward[0] = 0.55f * cr; c.forward[1] = 0.835f; c.forward[2] = 0.55f * sr;
            c.up[0] = -0.835f * cr; c.up[1] = 0.55f; c.up[2] = -0.835f * sr;
            c.fovDeg = 70.0f;
            orion.cockpit = c;
        }

        // Orion'un itici düzeni (alevler, RCS eyleyicileri): ana motor, 24 RCS, 8 yardımcı itici. Konumlar orion_artemis.glb
        // ekseninde (kabin tabanı y ≈ −0,2); yOffset modelin bu eksene göre kayması (kalkıştaki SLS_Orion_ESM.glb: +2,0 m,
        // iki modelin üst ucu 3,12 / 5,12). Kalkış ve yörünge bölümleri aynı düzeni kullanır: tek sahnede devir aynı aracı sürer.
        // Egzoz görünümü (Effects/RocketPlume): MMH–NTO iki yakıtlı motorlar; boşlukta egzoz saydam, sönük turuncu
        // (τ = 0,02; ışıklılık 2·10³ cd/m²: H₂/O₂ alevinden biraz parlak, yakın değer). Mach diski yok (boşluk).
        void AddOrionThrusters(Nebula::Scene& scene, const Nebula::Geometry::DVec3 at, float yOffset)
        {
            // Jet görünümü (RocketPlume, SLS motorlarıyla aynı model): yanma odası basıncı p₀ ve alan oranı ε'dan çıkış durumu;
            // boşlukta genleşen saydam gaz. Açıkken koni yerine PlumeRenderer çizer (Thrusters).
            auto Plume = [](Nebula::ThrusterComponent& t, float pc, float eps) {
                Nebula::ThrusterComponent::Plume& p = t.plume;
                p.enabled = true; p.chamberPressure = pc; p.areaRatio = eps; p.gamma = 1.25f; p.luminance = 2.0e3f;
                p.color[0] = 1.4f; p.color[1] = 0.95f; p.color[2] = 0.6f; p.opticalDepth = 0.02f; p.diamonds = 0.0f;
            };
            auto flame = [&](float cr, float cg, float cb, float strength) -> Nebula::Entity& {
                Nebula::Entity& e = MeshEntity(scene, "Orion/alev", "Cone", 1.0);
                e.transform.position = at;
                e.meshRenderer->useColor = true;
                e.meshRenderer->color[0] = cr; e.meshRenderer->color[1] = cg; e.meshRenderer->color[2] = cb;
                e.meshRenderer->material.emissive[0] = cr;
                e.meshRenderer->material.emissive[1] = cg;
                e.meshRenderer->material.emissive[2] = cb;
                e.meshRenderer->material.emissiveStrength = strength;
                e.meshRenderer->visible = false;
                e.thruster = Nebula::ThrusterComponent{};
                e.thruster->vehicle = "Orion";
                return e;
            };
            // Grup 1: ESM ana motoru OMS-E (Aerojet AJ10-190; Space Shuttle OMS): p₀ = 125 psia = 0,86 MPa, ε = 55.
            {
                Nebula::Entity& esm = flame(1.0f, 0.6f, 0.25f, 0.08f);
                esm.thruster->mount[1] = -5.6f + yOffset;
                esm.thruster->radius = 0.55f;
                esm.thruster->length = 5.0f;
                esm.thruster->minLength = 1.0f;
                esm.thruster->group = 1;
                Plume(*esm.thruster, 0.86e6f, 55.0f);
            }
            // Grup 0: ESM tepki denetim iticileri (NASA NTRS 20170009574, 20180004488; NASA "Orion by the Numbers"): 24 × 220 N,
            // altı kümede (pod) dörder. Kümede iki egzoz yönü, her yönde A/B yedek dizilerinden yan yana iki nozul (Şekil 6).
            //  - Üst sıra (CMA altı) iki yuvarlanma kümesi Y, 0° ve 180°: egzoz ±teğet.
            //  - Alt sıra dört küme P, 0°/90°/180°/270° (güneş kanatlarının arası): egzoz ileri+dışa ve geri+dışa, 45°.
            // Açısal yerler ve 45° eğim görüntülerden (kullanıcı doğrulaması, 2026-12-20); yayımlanmış çizim yok.
            // Tork referansı: yaklaşık kütle merkezi y = −1,1 m (CM 10,4 t, y ≈ 1,1; dolu SM 15,6 t, y ≈ −2,6).
            // Jet: ArianeGroup 220 N iki yakıtlı itici, p₀ ≈ 1,0 MPa, ε ≈ 150, ağız yarıçapı ~3 cm (yakın değerler).
            constexpr double Pi = 3.14159265358979323846, Cant = 45.0 * Pi / 180.0, SmRadius = 2.15;
            const float PivotY = -1.1f + yOffset;
            auto rcs = [&](const double m[3], const double d[3]) {
                Nebula::Entity& jet = flame(1.0f, 0.9f, 0.75f, 0.03f);
                for (int i = 0; i < 3; ++i) { jet.thruster->mount[i] = float(m[i]); jet.thruster->direction[i] = float(d[i]); }
                jet.thruster->mount[1] += yOffset;
                jet.thruster->pivot[1] = PivotY;
                jet.thruster->thrust = 220.0f;
                jet.thruster->radius = 0.03f;
                jet.thruster->length = 0.8f;
                jet.thruster->minLength = 0.2f;
                Plume(*jet.thruster, 1.0e6f, 150.0f);
            };
            for (int k = 0; k < 4; ++k)
            {
                const double a = 90.0 * k * Pi / 180.0;
                const double u[3] = { std::cos(a), 0.0, std::sin(a) }, t[3] = { -std::sin(a), 0.0, std::cos(a) };
                for (const double axial : { 1.0, -1.0 })
                {
                    const double d[3] = { std::cos(Cant) * u[0], axial * std::sin(Cant), std::cos(Cant) * u[2] };
                    for (const double side : { -0.12, 0.12 })
                    {
                        const double m[3] = { SmRadius * u[0] + side * t[0], -1.9 + 0.1 * axial, SmRadius * u[2] + side * t[2] };
                        rcs(m, d);
                    }
                }
            }
            for (int k = 0; k < 2; ++k)
            {
                const double a = 180.0 * k * Pi / 180.0;
                const double u[3] = { std::cos(a), 0.0, std::sin(a) }, t[3] = { -std::sin(a), 0.0, std::cos(a) };
                for (const double sense : { 1.0, -1.0 })
                {
                    const double d[3] = { sense * t[0], 0.0, sense * t[2] };
                    for (const double up : { -0.1, 0.1 })
                    {
                        const double m[3] = { SmRadius * u[0] + 0.1 * d[0], -1.15 + up, SmRadius * u[2] + 0.1 * d[2] };
                        rcs(m, d);
                    }
                }
            }
            // Grup 3: sekiz yardımcı itici (AUX, Aerojet R-4D-11, 490 N): alt yüzde 45° arayla, egzoz −Y (yedek, ileride ana
            // motor yerine; grup 2 bağlı katın motorudur). Veri sayfası: p₀ = 101 psia = 0,70 MPa, ε = 300, çıkış çapı ~0,28 m.
            for (int k = 0; k < 8; ++k)
            {
                const double a = 45.0 * k * Pi / 180.0;
                Nebula::Entity& aux = flame(1.0f, 0.75f, 0.45f, 0.05f);
                aux.thruster->mount[0] = float(1.35 * std::cos(a));
                aux.thruster->mount[1] = -4.7f + yOffset;
                aux.thruster->mount[2] = float(1.35 * std::sin(a));
                aux.thruster->radius = 0.14f;
                aux.thruster->length = 1.6f;
                aux.thruster->minLength = 0.4f;
                aux.thruster->group = 3;
                aux.thruster->thrust = 490.0f;
                Plume(*aux.thruster, 0.70e6f, 300.0f);
            }
        }

        // Orion (NASA Orion Reference Guide; bütün Orion sahnelerinde aynı değerler): kuru 17,9 t, ESM yakıtı (TLI öncesi,
        // yerberi yükseltmeden sonra) 8,2 t, OMS-E 26,7 kN, Isp 316 s; öteleme 4 × 490 N; dönme eksen başına 4 kN·m,
        // en çok 0,05 rad/s; RCS 220 N, Isp 270 s (ESM tepki denetim iticileri). Motor aracı (VehicleController).
        void AddOrion(Nebula::Scene& scene, const EarthFrame& f, const double r[3], const double v[3], const char* script, double fuel)
        {
            double rl[3], vl[3];
            Nebula::CelestialMath::Apply(f.site.toLocal, r, rl);
            Nebula::CelestialMath::Apply(f.site.toLocal, v, vl);
            Nebula::Entity& orion = MeshEntity(scene, "Orion", "model:Assets/Models/Araclar/orion_artemis.glb", 1.0);
            orion.transform.position = Nebula::Geometry::DVec3{ f.center.x + rl[0], f.center.y + rl[1], f.center.z + rl[2] };
            // Modelin pencere camı yayıcısı 0,15 birim (güneşli beyaz yüzeyin %13'ü). Aydınlık kabin içi ~100 cd/m², güneşli
            // beyaz yüzey ~3·10⁴ cd/m² (oran ≈ 0,003): gölgede göz uyumunda cam dev bir lekeye dönüşmesin diye ölçeklenir.
            orion.meshRenderer->emissiveScale = 0.02f;
            // Burun (+Y) hız yönünde (ileri yönelim), −Z yerel düşey (dışa), X = Y × Z.
            {
                const double vn = Norm(vl), rn = Norm(rl);
                double y[3] = { vl[0] / vn, vl[1] / vn, vl[2] / vn };
                const double up[3] = { rl[0] / rn, rl[1] / rn, rl[2] / rn };
                const double d = y[0] * up[0] + y[1] * up[1] + y[2] * up[2];
                double z[3] = { -(up[0] - d * y[0]), -(up[1] - d * y[1]), -(up[2] - d * y[2]) };
                const double zn = Norm(z);
                for (double& c : z) c /= zn;
                const double x[3] = { y[1] * z[2] - y[2] * z[1], y[2] * z[0] - y[0] * z[2], y[0] * z[1] - y[1] * z[0] };
                orion.transform.rotationDeg = CF::EulerFromColumns(x, y, z);
            }
            orion.rigidBody = Nebula::RigidBodyComponent{};
            for (int k = 0; k < 3; ++k) orion.rigidBody->velocity[k] = vl[k];
            orion.rigidBody->mass = 17900.0 + fuel;
            orion.rigidBody->useGravity = false;
            orion.rigidBody->mutualGravity = true;
            orion.collider = Nebula::ColliderComponent{};
            orion.collider->radius = 3.0f;
            orion.vehicle = Nebula::VehicleComponent{};
            Nebula::VehicleSpec& s = orion.vehicle->spec;
            s.dryMass = 17900.0; s.fuel = fuel; s.thrust = 26700.0; s.isp = 316.0;
            s.radius = 2.5; s.height = 8.7;
            // Yönelim (Richardson vd., "Artemis I Orion Orbit Control System Performance", AAS 2024): yönelim manevraları
            // 0,5°/s komut hızıyla; yanmalar arası süzülüş "kuyruk Güneş'e" (ısıl denge ve güç); tutuş ölü bandı yaklaşık
            // yuvarlanma 6°, yunuslama 2°, sapma 4° (Orion X boylam = burada Y; yunuslama X, sapma Z). Bant içi hız eşiği
            // yayımlanmamış: 0,01°/s yakın değer.
            s.translateThrust = 1960.0; s.maxTorque = 4000.0; s.maxRate = 0.5 * DegRad;
            s.rcsThruster = 220.0; s.rcsIsp = 270.0;
            s.coastSunTail = true;
            s.holdDeadband[0] = 2.0 * DegRad; s.holdDeadband[1] = 6.0 * DegRad; s.holdDeadband[2] = 4.0 * DegRad;
            s.holdRateDeadband = 0.01 * DegRad;
            orion.script = Nebula::ScriptComponent{ script, true };
            orion.marker = Nebula::MarkerComponent{};
            orion.marker->label = "Artemis II · Orion + Servis modülü";
            orion.marker->color[0] = 1.0f; orion.marker->color[1] = 0.8f; orion.marker->color[2] = 0.4f;
            orion.orbitLine = Nebula::OrbitLineComponent{};
            orion.orbitLine->color[0] = 1.0f; orion.orbitLine->color[1] = 0.8f; orion.orbitLine->color[2] = 0.4f; orion.orbitLine->color[3] = 0.55f;
            AddOrionCockpit(orion, 0.0f);
            // Takip kamerası: burun (+Y) ileri, −Z (yerel düşey, dışa) yukarı; arkadan 20° yukarıdan, 35° yandan (uzun yığında eksen boyunca bakış aracı gizler).
            orion.vehicle->chaseAxes = true;
            orion.vehicle->chaseForward[0] = 0.0f; orion.vehicle->chaseForward[1] = 1.0f; orion.vehicle->chaseForward[2] = 0.0f;
            orion.vehicle->chaseUp[0] = 0.0f; orion.vehicle->chaseUp[1] = 0.0f; orion.vehicle->chaseUp[2] = -1.0f;
            orion.vehicle->chasePitchDeg = 20.0f;
            orion.vehicle->chaseSideDeg = 35.0f;
            AddOrionThrusters(scene, orion.transform.position, 0.0f);
        }

        // ICPS motorunun (RL10B-2) alevi. mountY, radius: lüle ağzı, kat merkezine göre (m).
        void AddIcpsFlame(Nebula::Scene& scene, float mountY, float radius)
        {
            Nebula::Entity& e = MeshEntity(scene, "ICPS/alev", "Cone", 1.0);
            e.meshRenderer->useColor = true;
            e.meshRenderer->color[0] = 0.75f; e.meshRenderer->color[1] = 0.8f; e.meshRenderer->color[2] = 1.0f;
            e.meshRenderer->material.emissive[0] = 0.6f;
            e.meshRenderer->material.emissive[1] = 0.7f;
            e.meshRenderer->material.emissive[2] = 1.0f;
            e.meshRenderer->material.emissiveStrength = 0.05f;   // LH₂–LOX egzozu boşlukta neredeyse görünmez (temsili)
            e.meshRenderer->visible = false;
            e.thruster = Nebula::ThrusterComponent{};
            e.thruster->vehicle = "ICPS";
            e.thruster->mount[1] = mountY;
            e.thruster->radius = radius;
            e.thruster->length = 9.0f;
            e.thruster->minLength = 3.0f;
            e.thruster->group = 1;
        }

        // Güneş paneli kanatlarının açılmaya başladığı görev saati (s): NASA kalkış günü akışı, T+18 dk.
        constexpr double ArtemisWingDeployTime = 18.0 * 60.0;

        // yOffset: Orion modelinin eksen kayması (AddOrionThrusters ile aynı: kalkış yığınında +2 m). deployStart: sahne saati.
        void AddOrionWings(Nebula::Scene& scene, float yOffset, double deployStart)
        {
        // Güneş paneli kanatları (Vehicle/Appendages; parçalar Tools/orion_launch_parts.py). NASA Artemis II kalkış günü
        // akışı: açılma T+18 dk'da başlar, dört kanat T+24 dk'da tamamen açık (18:59 EDT, kalkış 18:35 EDT). Kök menteşesi
        // 180 s'de katlıdan (−90°) açığa, ardından paneller 180 s'de Z katlamadan açılır (toplam 6 dk NASA penceresine
        // eşit; iki adımın payı varsayım). Açılınca her kanat uzun ekseni çevresinde Güneş'i izler (döndürme hızı yayımlanmamış: 0,5°/s varsayım).
        constexpr double RootSwing = 180.0, Unfold = 180.0;
        constexpr double Rad = 3.14159265358979323846 / 180.0;
        constexpr double WingRootR = 2.10, WingRootY = -1.0, Link1Hinge = 0.7 + 2.2 + 0.025, Link2Hinge = 0.025 + 2.2 + 0.025, Fold = 0.025;
        for (int k = 0; k < 4; ++k)
        {
            const double az = 45.0 + 90.0 * k;
            const std::string root = "Kanat " + std::to_string(k + 1) + " kök";
            const std::string p2 = "Kanat " + std::to_string(k + 1) + " panel 2";
            const std::string p3 = "Kanat " + std::to_string(k + 1) + " panel 3";
            auto wing = [&](const std::string& name, const char* mesh, const std::string& parent, float px, float py, float pz,
                            float mountYaw, float stowed, double start, double duration) -> Nebula::AppendageComponent& {
                Nebula::Entity& e = MeshEntity(scene, name, mesh, 1.0);
                e.appendage = Nebula::AppendageComponent{};
                Nebula::AppendageComponent& a = *e.appendage;
                a.parent = parent;
                a.pivot[0] = px; a.pivot[1] = py; a.pivot[2] = pz;
                a.mountDeg[1] = mountYaw;
                a.stowedDeg = stowed; a.deployedDeg = 0.0f;
                a.deployStart = start; a.deployDuration = duration;
                return a;
            };
            Nebula::AppendageComponent& a = wing(root, "model:Assets/Models/Araclar/orion_kanat_kok.glb", "Orion",
                float(WingRootR * std::cos(az * Rad)), float(WingRootY) + yOffset, float(WingRootR * std::sin(az * Rad)), float(-az), -90.0f,
                deployStart, RootSwing);
            a.trackSun = true;
            a.trackAxis[0] = 1.0f; a.trackAxis[1] = 0.0f; a.trackAxis[2] = 0.0f;
            a.normal[0] = 0.0f; a.normal[1] = 1.0f; a.normal[2] = 0.0f;
            a.trackRateDeg = 0.5f;
            // Kütle (varsayım; kanat başına 100 kg, Dönüş bölümüyle aynı): kök kolu 10 kg (0,7 m çubuk) + panel 30 kg,
            // paneller 30'ar kg. Panel ince levha 2,2 × 0,03 × 2,0 m: I = m/12 (t² + W², L² + W², L² + t²); kökte çubuk ve
            // panel ortak kütle merkezine paralel eksen teoremiyle taşınır (x_c = 1,4375 m).
            a.mass = 40.0; a.com[0] = 1.4375f;
            a.inertia[0] = 10.0f; a.inertia[1] = 38.3f; a.inertia[2] = 28.3f;
            for (int i = 0; i < 2; ++i)
            {
                Nebula::AppendageComponent& pa = i == 0
                    ? wing(p2, "model:Assets/Models/Araclar/orion_kanat_panel.glb", root, float(Link1Hinge), float(Fold), 0.0f, 0.0f, 180.0f,
                        deployStart + RootSwing, Unfold)
                    : wing(p3, "model:Assets/Models/Araclar/orion_kanat_panel.glb", p2, float(Link2Hinge), float(-Fold), 0.0f, 0.0f, -180.0f,
                        deployStart + RootSwing, Unfold);
                pa.mass = 30.0; pa.com[0] = 1.125f;
                pa.inertia[0] = 10.0f; pa.inertia[1] = 22.1f; pa.inertia[2] = 12.1f;
            }
        }
        }

        // Şaka konuğu: kırık panelli Soyuz "PITIPITIPIW PIW PIW" (Tools/soyuz_pitipiw.py). Verilen durumdaki aracın 250 m yanında
        // (yörünge düzlemine dik), 40 m üstünde, 0,15 m/s yavaş: aynı yörüngeye çok yakın, yavaşça geride kalır.
        void GuestBeside(const double r[3], const double v[3], double rg[3], double vg[3])
        {
            double h[3], rh[3], nh[3], th[3];
            Cross(r, v, h);
            const double hn = Norm(h), rn = Norm(r);
            for (int k = 0; k < 3; ++k) { nh[k] = h[k] / hn; rh[k] = r[k] / rn; }
            Cross(nh, rh, th);
            for (int k = 0; k < 3; ++k)
            {
                rg[k] = r[k] + 250.0 * nh[k] + 40.0 * rh[k];
                vg[k] = v[k] - 0.15 * th[k];
            }
        }

        // Karşılaşma: verilen durumdaki aracın 120 m altından (Dünya fonda) 5 m/s göreli hızla geçiş; 600 m'den yakın kalma ~4 dk. Hız
        // farkı yörünge yönünde 4 m/s (tur başına ~80 km uzaklaşır, bir daha görünmez) ve düzleme dik 3 m/s.
        void GuestCrossing(const double r[3], const double v[3], double rg[3], double vg[3])
        {
            double h[3], rh[3], nh[3], th[3];
            Cross(r, v, h);
            const double hn = Norm(h), rn = Norm(r);
            for (int k = 0; k < 3; ++k) { nh[k] = h[k] / hn; rh[k] = r[k] / rn; }
            Cross(nh, rh, th);
            for (int k = 0; k < 3; ++k)
            {
                rg[k] = r[k] - 120.0 * rh[k];
                vg[k] = v[k] + 4.0 * th[k] + 3.0 * nh[k];
            }
        }

        // Konuğu sahnenin başlangıç anındaki eylemsiz durumla ekler (dönen çerçevede hız yer eksenine çevrilir).
        void AddGuest(Nebula::Scene& scene, const EarthFrame& f, const double r[3], const double v[3])
        {
            double rl[3], vl[3];
            CF::InertialToLocal(CF::FrameAt(scene.environment, scene.environment.epochJd), r, v, rl, vl);
            Nebula::Entity& g = MeshEntity(scene, "PITIPITIPIW PIW PIW", "model:Assets/Models/Araclar/soyuz_kirik.glb", 1.0);
            g.transform.position = Nebula::Geometry::DVec3{ f.center.x + rl[0], f.center.y + rl[1], f.center.z + rl[2] };
            g.transform.rotationDeg = { 24.0f, 61.0f, -78.0f };   // başıboş, yan yatmış
            g.rigidBody = Nebula::RigidBodyComponent{};
            g.rigidBody->mass = 7080.0;   // Soyuz MS (RSC Energia)
            for (int k = 0; k < 3; ++k) g.rigidBody->velocity[k] = vl[k];
            g.rigidBody->useGravity = false;
            g.rigidBody->mutualGravity = true;
            // İşareti yoktur: sürpriz konuk; hedef listesine (Tab), etiketlere ve yörünge çizgilerine girmez.
            // Yanıp sönen ışıklar (Effects/BlinkingLights; motor yok, serbest dolanır): sağlam kanat ucunda kırmızı,
            // kırık kanadın kökünde yeşil (1 s'de bir 0,15 s), yörünge modülü tepesinde beyaz çift flaş (2 s'de bir).
            // Model ekseninde konumlar (Tools/soyuz_pitipiw.py): kanat düzlemi y = −0,7 m, tepe y ≈ 4,84 m.
            // Işık şiddeti (cd): küçük araç seyir fenerleri, COLREG 1972 Ek I §8: 1 deniz mili görünürlük 0,9 cd
            // (kırmızı/yeşil borda), 2 deniz mili 4,3 cd (beyaz). Uzay aracı fenerlerinin yayımlanmış değeri yok
            // (yakın değer); uçak flaşı (400 cd) karanlığa uyumlu gözde bütün gökyüzünü parlatıyordu.
            // Sahne birimi: cd / LuminanceScale (lx başına sahne birimi).
            struct Lamp { const char* name; float x, y, z, r, gr, b, period, on, phase, candela; };
            const Lamp lamps[] = {
                { "PITIPITIPIW ışık kırmızı", 5.75f, -0.7f, 0.0f, 1.0f, 0.12f, 0.08f, 1.0f, 0.15f, 0.0f, 0.9f },
                { "PITIPITIPIW ışık yeşil", -1.55f, -0.7f, 0.0f, 0.1f, 1.0f, 0.25f, 1.0f, 0.15f, 0.5f, 0.9f },
                { "PITIPITIPIW flaş 1", 0.0f, 4.9f, 0.0f, 1.0f, 1.0f, 1.0f, 2.0f, 0.06f, 0.0f, 4.3f },
                { "PITIPITIPIW flaş 2", 0.0f, 4.9f, 0.0f, 1.0f, 1.0f, 1.0f, 2.0f, 0.06f, -0.25f, 4.3f },
            };
            const double sceneUnit = 1.0 / scene.environment.LuminanceScale();   // sahne birimi / (cd/m² ya da lx)
            for (const Lamp& L : lamps)
            {
                Nebula::Entity& lamp = MeshEntity(scene, L.name, "Sphere", 1.0);
                lamp.transform.scale = { 0.06f, 0.06f, 0.06f };
                lamp.meshRenderer->useColor = true;
                lamp.meshRenderer->color[0] = L.r; lamp.meshRenderer->color[1] = L.gr; lamp.meshRenderer->color[2] = L.b;
                lamp.meshRenderer->material.emissive[0] = L.r;
                lamp.meshRenderer->material.emissive[1] = L.gr;
                lamp.meshRenderer->material.emissive[2] = L.b;
                // Lamba küresinin ışıklılığı L = I / (π r²) (r = 0,06 m, kürenin görünen diski): kırmızı/yeşil
                // ~80, beyaz ~380 cd/m². Işık şiddeti aynı: nokta ışık E = I / d² (PbrShaders).
                constexpr double LampRadius = 0.06;
                lamp.meshRenderer->material.emissiveStrength =
                    float(L.candela / (3.14159265358979323846 * LampRadius * LampRadius) * sceneUnit);
                lamp.meshRenderer->castShadows = false;
                lamp.light = Nebula::LightComponent{};
                lamp.light->color[0] = L.r; lamp.light->color[1] = L.gr; lamp.light->color[2] = L.b;
                lamp.light->intensity = float(L.candela * sceneUnit);
                lamp.light->range = 2.0f;
                lamp.light->blinkPeriod = L.period; lamp.light->blinkOn = L.on; lamp.light->blinkPhase = L.phase;
                lamp.appendage = Nebula::AppendageComponent{};   // Soyuz'a bağlı, kütlesiz, açılmaz
                lamp.appendage->parent = "PITIPITIPIW PIW PIW";
                lamp.appendage->pivot[0] = L.x; lamp.appendage->pivot[1] = L.y; lamp.appendage->pivot[2] = L.z;
            }
        }

        // Ay: üs sahneleriyle (Scenes/Test/OrionBulusma) aynı yüzey. LRO LOLA küresel topoğrafyası + üssün çevresinde 118 m/piksel bölge,
        // aynı renk haritası, regolit ayrıntısı ve kaya alanı. Uzakta altı öbek; yakın geçişte LOD ile ayrıntılanır.
        void AddLunarTerrain(Nebula::Scene& scene)
        {
            Nebula::ColliderComponent c;
            c.radius = float(Nebula::Ephemeris::Info(Body::Moon).radius);
            c.reliefMap = "Assets/Moon/ay_yukseklik_16ppd.png";
            c.reliefBase = 1727400.0;
            c.reliefScale = 0.5;
            Nebula::CelestialBodies::ModelToBodyFrame(c.reliefFrame);
            c.reliefPatch = "Assets/Moon/ay_yukseklik_us_256ppd.png";
            const double window[4] = { -50.75, -69.5, -38.25, -64.5 };
            std::copy(window, window + 4, c.reliefPatchWindow);
            c.reliefPatchBlend = 0.4;
            Nebula::Entity* s = Nebula::CelestialBodies::AddTerrainSurface(scene, "Ay", c, "Assets/Moon/ay_renk_8k.jpg", 0.97f);
            if (!s) return;
            s->meshRenderer->material.detailMap = "builtin:regolith";
            s->meshRenderer->material.detailTile = 3.0f;
            s->meshRenderer->material.detailStrength = 1.0f;
            Nebula::RockFieldComponent rocks;
            rocks.seed = 17;
            rocks.coverage = 0.02; rocks.minDiameter = 0.05; rocks.maxDiameter = 0.5;
            for (int i = 1; i <= 6; ++i) rocks.meshes.push_back("model:Assets/Models/AyGorevi/tas_" + std::to_string(i) + ".glb");
            s->rockField = rocks;
        }
    }

    Nebula::Orbital::NBodyPropagator ArtemisPropagator()
    {
        Nebula::Ephemeris::Use(ArtemisEphemeris);
        Nebula::Orbital::NBodyPropagator p(Body::Earth, { Body::Moon, Body::Sun });
        p.SetOblateness(true);
        return p;
    }

    void ApplyArtemisModel(Nebula::Scene& scene)
    {
        scene.environment.ephemeris = ArtemisEphemeris;
        scene.environment.oblateness = true;
        Nebula::Ephemeris::Use(ArtemisEphemeris);
    }

    ArtemisTrajectory SolveArtemisTrajectory(const std::string& missionPath)
    {
        ArtemisTrajectory out;
        MissionPackage package;
        if (!package.Load(missionPath)) return out;
        const MissionEvent* tli = package.FindEvent("TLI yanması");
        const MissionEvent* peri = package.FindEvent("Pericynthion");
        if (!tli || !peri) return out;
        // TLI: 5 dk 49 s yanma (NASA Flight Day 2); impulsif eşdeğeri yanmanın ortasında, yerberide. Yerberi 185 km
        // (yüksek Dünya yörüngesi 185 × 70 000 km, 23,5 saat; NASA SLS Reference Guide). Ay'a en yakın: yüzeyden 6 544 km.
        out.target.jdPerigee = tli->jd + 174.5 / Day;
        out.target.perigeeRadius = EarthEquatorialRadius + 185e3;
        out.target.jdClosest = peri->jd;
        out.target.closestRadius = Nebula::Ephemeris::Info(Body::Moon).radius + 6544e3;
        const Nebula::Orbital::NBodyPropagator p = ArtemisPropagator();
        out.solution = Nebula::Orbital::SolveFreeReturn(p, out.target);
        const double mu = Nebula::Ephemeris::Info(Body::Earth).gm;
        const double rp = out.target.perigeeRadius, ra = EarthEquatorialRadius + 70000e3;
        out.heoPerigeeSpeed = std::sqrt(mu * (2.0 / rp - 2.0 / (rp + ra)));
        out.ok = out.solution.ok;
        return out;
    }

    namespace
    {
        Nebula::ManeuverProgram ArtemisOrbitProgram()
        {
            Nebula::ManeuverProgram m;
            m.burns.push_back({ true, ArtemisHeoPerigee });    // yerötede: yerberiyi 185 km'ye
            m.burns.push_back({ false, ArtemisHeoApogee });    // yerberide: yeröteyi 70 000 km'ye
            m.separateAtEnd = true;
            m.separationDelay = 300.0;                         // tasarım değeri (Orion–ICPS ayrılma anı kaynakta yok)
            m.leadTime = 420.0;                                // 0,5°/s ile 180° dönüş 360 s + hızlanma payı
            return m;
        }

        // SLS Block 1 + Orion (Artemis II), LC-39B rampasında. Değerler: NASA SLS Reference Guide (2022/2025) ve Orion
        // Reference Guide; kesin değeri yayımlanmamış kütleler "yaklaşık" işaretli.
        //  - SRB (5 segmentli RSRMV, her biri): itici 631 t, kuru ~98 t, yanma ~126 s, Isp_vak 269 s. Kalkış itkisi: SLS
        //    kalkışta 8,8 Mlbf (39,1 MN) − 4 RS-25 deniz seviyesi (4 × 1 859 kN) → SRB başına 15,85 MN (deniz seviyesi).
        //    İtki yanan kütleyle doğrusal azalır (YAKLAŞIK YÖNTEM: gerçek itki eğrisi yok); son değer 126 s yanma süresini
        //    verecek biçimde çözülür (VehicleDynamics.h, thrustEnd). Lüle çıkış çapı 3,87 m → A_e = 11,8 m².
        //  - Çekirdek kat: 4 × RS-25 (%109): boşlukta 4 × 2 279 kN, deniz seviyesinde 4 × 1 859 kN, Isp_vak 452,3 s; itici
        //    979 t (kullanılabilir), kuru ~85 t. Boy 64,6 m, çap 8,4 m.
        //  - ICPS: RL10B-2 110,1 kN, Isp 465,5 s; itici ~28,6 t, kuru 3,49 t (yaklaşık). Boy 13,7 m, çap 5 m.
        //  - Fırlatma kaçış sistemi ve kaplamalar: ~7,5 t (yaklaşık), T+3:13'te atılır (NASA kalkış günlüğü).
        //  - Orion: kuru 17,9 t, ESM yakıtı 8,6 t.
        //  - Sürükleme: sabit C_D = 0,5 (Curtis Örnek 11.3 varsayımı; Mach'a bağlı C_D yok: YAKLAŞIK YÖNTEM), başvuru alanı
        //    çekirdek + iki SRB kesiti 77 m² → C_D·A = 38,5 m².
        //  - İtki yönlendirme (TVC): her RS-25 ve her SRB lülesi iki eksende döner (Physics/Actuators yalpa dağıtımı; kuvvet ve
        //    tork tam yönle). SLS çekirdek katı Orbiter TVC eyleyicilerini ve yalpa
        //    bloğu/yatağını aynen kullanır (NASA SLS raporu NTRS 20230001017, Artemis I); bu yüzden Orbiter sınırları
        //    (NASA TM, NTRS 19810002597; NAS-04-015): RS-25 ±10,5° yunuslama (SRB'lerden geçen X ekseni çevresinde),
        //    ±8,5° sapma; SRB lülesi ±5° her eksende, 5°/s. RS-25 yalpa hızı kaynakta okunamadı: sınırsız. Kaynaklar:
        //    extras/docs/Kaynaklar/Kaynaklar.md.
        // Kalkış ve yörünge tek sahnedir: kanatlar katlı hâlde ve konuk araç kendi yörüngesinde baştan sahnededir.
        void BuildArtemisLaunch(Nebula::Scene& scene, double epoch, const Nebula::Orbital::CartesianState* guest = nullptr)
        {
            ApplyArtemisModel(scene);
            constexpr double PadLatitude = 28.6272, PadLongitude = -80.6208;   // LC-39B
            // Sahne çerçevesi yönü jeosentrik enlemle verilir (yüzey haritaları ve paftalar birim yönden okunur): jeodezik
            // 28,6272° → jeosentrik ≈ 28,4656° (tan ψ = (b/a)² tan φ). Jeodezik değeri yön sanmak rampayı ~21 km kuzeye koyar.
            constexpr double WgsA = Nebula::Geodesy::Wgs84A, WgsB = Nebula::Geodesy::Wgs84B, Rad = 3.14159265358979323846 / 180.0;
            const double padGeocentric = Nebula::Geodesy::GeocentricFromGeodetic(PadLatitude * Rad, WgsA, WgsB) / Rad;
            const EarthFrame f = BuildEarthFrame(scene, epoch, true, padGeocentric, PadLongitude);
            AddLunarTerrain(scene);
            scene.environment.fixedTimeStep = 1.0 / 120.0;
            // Rampa: WGS 84 elipsoidinin jeosentrik enlemdeki yarıçapı + 15 m (jeodezik yükseklik ≈ 15 m: yarıçap ile normal
            // arasındaki açının yüksekliğe etkisi h·δ²/2 ≈ 0,1 mm).
            const double ground = f.center.y + Nebula::Geodesy::RadiusAtGeocentric(padGeocentric * Rad, WgsA, WgsB) + 15.0;
            // Yığın yerel düşeyde (elipsoit normali, çekül doğrultusu) durur, jeosentrik radyalde değil. Sahne çerçevesi +Y
            // radyal, +X doğu, −Z kuzey; normal kuzeye δ = φ − ψ ≈ 0,16° eğiktir: n = (0, cos δ, −sin δ). Yığın rampa noktası
            // çevresinde doğu ekseninde −δ döndürülür (Rx(−δ)·ŷ = n).
            const double padTilt = PadLatitude - padGeocentric;   // derece
            auto onPad = [&](double sideX, double height) {
                return Nebula::Geometry::DVec3{ sideX, ground + height * std::cos(padTilt * Rad), -height * std::sin(padTilt * Rad) };
            };

            // Yığın yükseklikleri (zeminden): çekirdek 0–64,6; ICPS 64,6–78,3; Orion (SM) 78,3–82,3; LAS 82,3–98,1 m.
            constexpr double OrionCenter = 80.3;
            // Görünüm: NASA SLS Block 1 baskı modeli (CSA "3D printing – model of the SLS rocket", Credit: NASA), parçalara
            // bölünüp metreye ölçeklenmiş (Assets/Models/Araclar/SLS/KAYNAK.txt). Her parçanın kökeni varlığın merkezidir.
            Nebula::Entity& orion = MeshEntity(scene, "Orion", "model:Assets/Models/Araclar/SLS/SLS_Orion_ESM.glb", 1.0);
            // Pencere camı yayıcısı: yörünge bölümleriyle aynı ölçek (AddOrion; kabin içi ~100 cd/m², güneşli yüzeyin ~0,003'ü).
            // Bölümler tek sahnede sürdüğü için kalkıştaki Orion yörüngede de kullanılır.
            orion.meshRenderer->emissiveScale = 0.02f;
            orion.transform.position = onPad(0.0, OrionCenter);
            orion.transform.rotationDeg.x = float(-padTilt);
            orion.rigidBody = Nebula::RigidBodyComponent{};
            orion.rigidBody->useGravity = false;
            orion.rigidBody->mutualGravity = true;
            orion.vehicle = Nebula::VehicleComponent{};
            Nebula::VehicleSpec& v = orion.vehicle->spec;
            v.dryMass = 17900.0; v.fuel = 8600.0; v.thrust = 26700.0; v.isp = 316.0;
            // Kalkışta eylemsizlik silindiri yığının çekirdek yarıçapı (4,2 m) ve dönme sınırı 0,03 rad/s; yörünge bölümüne devirde
            // Orion'un kendi değerleri (AddOrion: 2,5 m × 8,7 m, 0,05 rad/s) sonraki bölümden alınır (SceneHandoff).
            v.radius = 4.2; v.height = 4.0;
            v.translateThrust = 1960.0; v.maxTorque = 4000.0; v.maxRate = 0.03;
            v.rcsThruster = 220.0; v.rcsIsp = 270.0;
            v.dragArea = 0.5 * 77.0;
            orion.script = Nebula::ScriptComponent{ "ArtemisLaunch", true };
            orion.marker = Nebula::MarkerComponent{};
            orion.marker->label = "Artemis II · Orion + Servis modülü";
            AddOrionCockpit(orion, 2.0f);
            orion.marker->color[0] = 1.0f; orion.marker->color[1] = 0.8f; orion.marker->color[2] = 0.4f;
            // Referans bir sonraki CreateEntity'ye dek geçerli: sonrasında kimlikle erişilir.
            const Nebula::EntityId orionId = orion.id;
            auto vehicleSpec = [&]() -> Nebula::VehicleComponent& { return *scene.Find(orionId)->vehicle; };
            // İtici düzeni (alevler, RCS): SLS_Orion_ESM.glb ekseni orion_artemis.glb'ninkinden 2,0 m yukarıda. Varlık ekler:
            // bundan sonra orion / v başvuruları geçersiz.
            AddOrionThrusters(scene, scene.Find(orionId)->transform.position, 2.0f);

            auto part = [&](const char* name, const char* mesh, double radius, double halfHeight, double centerHeight, double sideX,
                            float r, float g, float b) -> Nebula::Entity& {
                Nebula::Entity& e = MeshEntity(scene, name, mesh, 1.0);
                e.transform.position = onPad(sideX, centerHeight);
                e.transform.rotationDeg.x = float(-padTilt);
                e.transform.scale = { float(radius), float(halfHeight), float(radius) };
                e.meshRenderer->useColor = true;
                e.meshRenderer->color[0] = r; e.meshRenderer->color[1] = g; e.meshRenderer->color[2] = b;
                e.rigidBody = Nebula::RigidBodyComponent{};
                e.rigidBody->useGravity = false;
                e.rigidBody->mutualGravity = true;
                return e;
            };
            auto stage = [&](const char* name, double dry, double fuel, double thrust, double isp, double centerHeight, double length,
                             double seaLevel, bool parallel, bool withNext, double sideX, double torque) {
                Nebula::StageSpec st;
                st.entity = name; st.dryMass = dry; st.fuel = fuel; st.thrust = thrust; st.isp = isp;
                st.offset = OrionCenter - centerHeight; st.length = length;
                st.seaLevelThrust = seaLevel; st.parallel = parallel; st.withNext = withNext;
                st.side[0] = sideX; st.controlTorque = torque;
                vehicleSpec().spec.stages.push_back(st);
            };
            auto flame = [&](const char* owner, double mountY, float radius, float length) {
                Nebula::Entity& e = MeshEntity(scene, std::string(owner) + "/alev", "Cone", 1.0);
                e.meshRenderer->useColor = true;
                e.meshRenderer->color[0] = 1.0f; e.meshRenderer->color[1] = 0.75f; e.meshRenderer->color[2] = 0.4f;
                e.meshRenderer->material.emissive[0] = 1.0f;
                e.meshRenderer->material.emissive[1] = 0.7f;
                e.meshRenderer->material.emissive[2] = 0.35f;
                e.meshRenderer->material.emissiveStrength = 0.6f;
                e.meshRenderer->visible = false;
                e.thruster = Nebula::ThrusterComponent{};
                e.thruster->vehicle = owner;
                e.thruster->mount[1] = float(mountY);
                e.thruster->radius = radius;
                e.thruster->length = length;
                e.thruster->minLength = length * 0.3f;
                e.thruster->group = 1;
            };

            constexpr double SrbSide = 4.2 + 1.855 + 0.35, G0 = 9.80665;
            // SRB: kalkış boşluk itkisi F₀ = 15,85 MN + p₀ A_e; son itki F₁, t_b = Isp g₀ m_p ln(F₀/F₁) / (F₀ − F₁) = 126 s (ikiye bölme).
            const double srbExit = 101325.0 * 11.76, srbVac = 15.85e6 + srbExit, srbSea = 15.85e6, srbImpulse = 269.0 * G0 * 631000.0;
            double lo = 1e6, hi = srbVac * 0.999;
            for (int i = 0; i < 80; ++i)
            {
                const double mid = 0.5 * (lo + hi);
                const double tb = srbImpulse * std::log(srbVac / mid) / (srbVac - mid);
                (tb > 126.0 ? lo : hi) = mid;
            }
            const double srbEnd = 0.5 * (lo + hi);
            // Parçaların renkleri: çekirdek turuncu (yalıtım köpüğü), SRB ve üst katlar beyaz.
            auto model = [&](const char* name, const char* file, double centerHeight, double sideX) {
                Nebula::Entity& e = part(name, file, 1.0, 1.0, centerHeight, sideX, 1.0f, 1.0f, 1.0f);
                e.meshRenderer->useColor = false;   // modelin kendi malzemeleri (köpük turuncu, boya beyaz, lüle koyu)
            };
            model("SRB sol", "model:Assets/Models/Araclar/SLS/SLS_SRB_sol.glb", 27.0, -SrbSide);
            model("SRB sağ", "model:Assets/Models/Araclar/SLS/SLS_SRB_sag.glb", 27.0, SrbSide);
            // Servis modülü kaplamaları (SAJ): ESM'yi saran üç 120°'lik silindir kabuk (Tools/orion_launch_parts.py). Dış yarıçap
            // 2,80 m, iç 2,74 m, boy 4,58 m (77,72–82,30 m); merkezleri 90°, 210°, 330° (gövde X'ten Z'ye). Kütle merkezi kabuk
            // yayının ağırlık merkezinde: d = R sin α / α (R orta yarıçap, α yarı açı), yükseklik 80,01 m.
            constexpr double SajR = 0.5 * (2.80 + 2.74), SajHalf = 59.8 * Rad, SajH = 4.58, SajCenter = 80.01, SajMass = 454.0 / 3.0;
            const double sajD = SajR * std::sin(SajHalf) / SajHalf;
            const double sajAz[3] = { 90.0 * Rad, 210.0 * Rad, 330.0 * Rad };
            const char* sajName[3] = { "Kaplama 1", "Kaplama 2", "Kaplama 3" };
            const char* sajMesh[3] = { "model:Assets/Models/Araclar/SLS/SLS_SAJ_1.glb", "model:Assets/Models/Araclar/SLS/SLS_SAJ_2.glb",
                                       "model:Assets/Models/Araclar/SLS/SLS_SAJ_3.glb" };
            for (int i = 0; i < 3; ++i)
                model(sajName[i], sajMesh[i], SajCenter, 0.0);
            model("Kaçış kulesi", "model:Assets/Models/Araclar/SLS/SLS_LAS.glb", 90.2, 0.0);
            model("Çekirdek kat", "model:Assets/Models/Araclar/SLS/SLS_cekirdek.glb", 32.3, 0.0);
            model("ICPS", "model:Assets/Models/Araclar/SLS/SLS_ICPS.glb", 71.45, 0.0);
            // LVSA (fırlatma aracı kat bağdaştırıcısı; Tools/sls_icps_lvsa.py): çekirdek katın tepesine bağlı konik kabuk, ICPS'in
            // alt kısmını ve RL10B-2 lülesini sarar; çekirdek katla birlikte atılır (NASA SLS Reference Guide). Çekirdek kata
            // menteşesiz eklenti olarak bağlanır (kütlesi çekirdek katın kuru kütlesine dahil sayılır): modelin kökeni ICPS'in
            // merkezi, çekirdek merkezine göre 71,45 − 32,3 = 39,15 m yukarıda.
            {
                Nebula::Entity& e = MeshEntity(scene, "LVSA", "model:Assets/Models/Araclar/SLS/SLS_LVSA.glb", 1.0);
                e.meshRenderer->useColor = false;
                e.appendage = Nebula::AppendageComponent{};
                e.appendage->parent = "Çekirdek kat";
                e.appendage->pivot[1] = float(71.45 - 32.3);
            }
            stage("SRB sol", 98000.0, 631000.0, srbVac, 269.0, 27.0, 0.0, srbSea, true, true, -SrbSide, 4.0e7);
            stage("SRB sağ", 98000.0, 631000.0, srbVac, 269.0, 27.0, 0.0, srbSea, true, false, SrbSide, 4.0e7);
            for (Nebula::StageSpec& st : vehicleSpec().spec.stages) if (st.entity.rfind("SRB", 0) == 0) st.thrustEnd = srbEnd;
            // LAS kütlesi 7 711 kg (17 000 lb, NASA "Orion by the Numbers" 2026): kalkıştaki; olağan uçuşta yalnız atma
            // motorunun 159 kg yakıtı yanar (kütle sabit alınır, %2).
            // Kaplamalar: 454 kg (üçü; NASA Artemis II kalkış akışı), T+3:13'te atılır; kaçış kulesi T+3:30.
            // Eylemsizlik: ince silindir kabuk parçası (kütle yüzeye düzgün yayılı, kalınlık ihmal), panel ekseninde
            // (u dışa, Y, t teğet) asal: I_u = m(H²/12 + R²⟨sin²θ⟩), I_t = m(H²/12 + R²⟨cos²θ⟩ − d²), I_Y = m(R² − d²);
            // ⟨sin²θ⟩, ⟨cos²θ⟩ = ½ ∓ sin 2α / (4α). Gövde eksenine Ry dönüşüyle (I_xz çarpım terimi kalır).
            for (int i = 0; i < 3; ++i)
            {
                const double c = std::cos(sajAz[i]), s = std::sin(sajAz[i]);
                stage(sajName[i], SajMass, 0.0, 0.0, 0.0, SajCenter, 0.0, 0.0, true, i < 2, sajD * c, 0.0);
                Nebula::StageSpec& st = vehicleSpec().spec.stages.back();
                st.side[1] = sajD * s;
                st.jettisonTime = 193.0;
                const double sin2 = 0.5 - std::sin(2.0 * SajHalf) / (4.0 * SajHalf), cos2 = 0.5 + std::sin(2.0 * SajHalf) / (4.0 * SajHalf);
                const double Iu = SajMass * (SajH * SajH / 12.0 + SajR * SajR * sin2);
                const double It = SajMass * (SajH * SajH / 12.0 + SajR * SajR * cos2 - sajD * sajD);
                st.inertia[0] = Iu * c * c + It * s * s;
                st.inertia[1] = SajMass * (SajR * SajR - sajD * sajD);
                st.inertia[2] = Iu * s * s + It * c * c;
                st.inertia[4] = (Iu - It) * s * c;
                // Ayırma: piroteknik kesme + yay itmesi, dışa. İtki değeri yayımlanmamış (varsayım): 0,1 s'de 5 kN → Δv ≈ 3,3 m/s;
                // iki küme kütle merkezinin 2,0 m üstünde ve 1,0 m altında → üst kenar önce açılır (ω ≈ 0,9 rad/s), alt kenar da
                // dışa gider (≈ 1,3 m/s), ICPS bağdaştırıcısına değmez.
                st.sepThrust = 5000.0; st.sepDuration = 0.1; st.sepPoint = 0.5; st.sepArm = 1.5;
                st.sepSpring = true;   // piroteknik ayırma ve yay: alev yok
                // Çarpışma: kabuk yayı boyunca beş ince kapsül (panel kütle merkezine göre).
                for (int k = -2; k <= 2; ++k)
                {
                    const double a = sajAz[i] + k * 24.0 * Rad;
                    st.hull.push_back({ -0.5 * SajH, 0.5 * SajH, 0.12, SajR * std::cos(a) - sajD * c, SajR * std::sin(a) - sajD * s });
                }
                for (Nebula::Entity& e : scene.Entities())
                    if (e.name == sajName[i])
                    {
                        e.transform.position = onPad(sajD * c, SajCenter);
                        e.transform.position.z += sajD * s;
                    }
            }
            stage("Kaçış kulesi", 7711.0, 0.0, 0.0, 0.0, 90.2, 15.8, 0.0, true, false, 0.0, 0.0);
            vehicleSpec().spec.stages.back().label = "LAS";
            vehicleSpec().spec.stages.back().jettisonTime = 210.0;
            stage("Çekirdek kat", 85000.0, 979000.0, 4 * 2279000.0, 452.3, 32.3, 64.6, 4 * 1859000.0, false, false, 0.0, 5.0e7);
            stage("ICPS", 3490.0, 28600.0, 110100.0, 465.5, 71.45, 13.7, 0.0, false, false, 0.0, 0.0);
            // Aracın görünen adı bağlı katlara göre: çekirdek kat bağlıyken "Artemis II · Orion + Servis modülü + ICPS + SLS", ICPS ile "Artemis II · Orion + Servis modülü + ICPS",
            // sonra yalnız "Orion" (işaret adı).
            for (Nebula::StageSpec& st : vehicleSpec().spec.stages)
            {
                if (st.entity == "Çekirdek kat") st.stackLabel = "Artemis II · Orion + Servis modülü + ICPS + SLS";
                else if (st.entity == "ICPS") st.stackLabel = "Artemis II · Orion + Servis modülü + ICPS";
            }
            // Ayrılma (fiziksel): SRB başına 8 ayırma motoru (BSM; 4'ü ön konide, 4'ü arka etekte; SLS Shuttle tasarımını
            // devraldı), her biri 20 000 lbf, 0,8 s (NASA NTRS 20120001534); gövde 54 m × 3,71 m. LAS atma motoru
            // 40 000 lbf, ~1,5 s (NASA, Launch Abort System); dört lülesinden biri küçük olduğu için kuleyi yana iter
            // (eğim açısı yayımlanmamış: 5° varsayım).
            for (Nebula::StageSpec& st : vehicleSpec().spec.stages)
            {
                if (st.entity.rfind("SRB", 0) == 0)
                {
                    st.sepThrust = 8 * 20000.0 * 4.4482216; st.sepDuration = 0.8; st.sepPoint = -1.5; st.sepArm = 23.5;
                    st.bodyLength = 54.0; st.bodyDiameter = 3.71; st.noseLength = 7.0;
                }
                else if (st.entity == "Kaçış kulesi")
                {
                    st.sepThrust = 40000.0 * 4.4482216; st.sepDuration = 1.5; st.sepTilt = 5.0 * 3.14159265358979323846 / 180.0;
                    st.sepPoint = 4.0;
                    st.bodyLength = 15.8; st.bodyDiameter = 2.0; st.noseLength = 3.0;
                }
            }
            // Çarpışma gövdeleri (kapsül; yaklaşık çarpışma geometrisi: dış kabuğu saran en küçük kapsüller). Yükseklikler
            // katın merkezine göre, çaplar NASA SLS Reference Guide: çekirdek 8,4 m, ICPS 5,1 m, Orion SM 5,2 m.
            for (Nebula::StageSpec& st : vehicleSpec().spec.stages)
            {
                if (st.entity == "Çekirdek kat") st.hull = { { -32.3, 32.3, 4.2 } };
                else if (st.entity == "ICPS") st.hull = { { -6.85, -2.0, 3.6 }, { -2.0, 6.85, 2.6 } };   // LVSA konisi + ICPS
                else if (st.entity == "Kaçış kulesi") st.hull = { { -7.9, -1.2, 2.6 }, { -1.2, 7.9, 0.55 } };   // ogive kabuk + kule
            }
            vehicleSpec().spec.hull = { { -2.0, 5.3, 2.6 } };   // Orion: SM (78,3–82,3 m) + CM (82,3–85,6 m)
            // Motor yerleri modelden (NASA SLS baskı modeli): RS-25 lüleleri kare düzende (±2,05, ±2,05) m, çıkış yarıçapı
            // 1,2 m, çıkış y = −32,0 (çekirdek merkezine göre); yalpa noktası çıkıştan 3,2 m yukarıda (yaklaşık: baskı modelinde
            // motor kısaltılmış). SRB lülesi eksende, çıkış y = −27,0, esnek yatak çıkıştan ~2,5 m yukarıda (yaklaşık).
            constexpr double Deg = 3.14159265358979323846 / 180.0;
            for (Nebula::StageSpec& st : vehicleSpec().spec.stages)
            {
                if (st.entity.rfind("SRB", 0) == 0)
                {
                    Nebula::EngineMount m;
                    m.position[1] = -24.5;
                    m.maxAngle[0] = m.maxAngle[1] = 5.0 * Deg;
                    m.maxRate = 5.0 * Deg;
                    m.exitDistance = 2.5;
                    st.engines = { m };
                }
                else if (st.entity == "Çekirdek kat")
                {
                    st.engines.clear();
                    for (const double sx : { -2.05, 2.05 })
                        for (const double sz : { -2.05, 2.05 })
                        {
                            Nebula::EngineMount m;
                            m.position[0] = sx; m.position[1] = -28.8; m.position[2] = sz;
                            m.maxAngle[0] = 10.5 * Deg; m.maxAngle[1] = 8.5 * Deg;
                            m.exitDistance = 3.2;
                            st.engines.push_back(m);
                        }
                }
            }
            flame("SRB sol", -27.0, 1.9f, 60.0f);
            flame("SRB sağ", -27.0, 1.9f, 60.0f);
            // Egzoz jeti görünümü (Effects/RocketPlume, Pbr/PlumeRenderer).
            //  SRB: RSRM lülesi ε = 7,72 (NASA Shuttle SRB Overview §4.4); p₀ ≈ 6 MPa (en yüksek beklenen 1016 psia = 7,0 MPa'nın
            //  altında ortalama, varsayım); γ = 1,14. Al₂O₃ bulutu optik olarak kalın (τ = 4). Işıklılık: 2500 K kara cisim
            //  5,65·10⁶ cd/m² (Planck × CIE V(λ)), parçacık salım oranı ~0,25 ile 1,5·10⁶ cd/m² (YAKLAŞIK YÖNTEM).
            //  RS-25 (SLS'teki geniş boğazlı SSME): ε = 69,5, %109 güçte p₀ = 3010 psia = 20,75 MPa (NTRS 19860012108); γ = 1,2.
            //  H₂/O₂ alevi görünürde sönük ve saydam (τ = 0,02, 3·10³ cd/m²); Mach diskleri sıcak ve parlak (çarpan 30).
            auto plume = [](Nebula::ThrusterComponent& t, float pc, float eps, float gamma, float lum, float r, float g, float b,
                            float tau, float diamonds) {
                Nebula::ThrusterComponent::Plume& p = t.plume;
                p.enabled = true; p.chamberPressure = pc; p.areaRatio = eps; p.gamma = gamma; p.luminance = lum;
                p.color[0] = r; p.color[1] = g; p.color[2] = b; p.opticalDepth = tau; p.diamonds = diamonds;
                p.diamondColor[0] = 1.4f; p.diamondColor[1] = 0.95f; p.diamondColor[2] = 0.55f;
            };
            for (Nebula::Entity& e : scene.Entities())
                if (e.thruster && e.thruster->vehicle.rfind("SRB", 0) == 0)
                {
                    e.thruster->smoke = 0.3f;   // egzozda Al₂O₃ kütle oranı (%16 Al → ~%30 Al₂O₃)
                    plume(*e.thruster, 6.0e6f, 7.72f, 1.14f, 1.5e6f, 1.55f, 0.90f, 0.40f, 4.0f, 0.0f);
                }
            // Dört RS-25 alevi (egzoz LH₂/LOX: su buharı, duman yok); her biri kendi motorunun açısıyla döner (VehicleController).
            for (const double sx : { -2.05, 2.05 })
                for (const double sz : { -2.05, 2.05 })
                {
                    flame("Çekirdek kat", -32.0, 1.15f, 30.0f);
                    Nebula::Entity& e = scene.Entities().back();
                    e.thruster->mount[0] = float(sx);
                    e.thruster->mount[2] = float(sz);
                    plume(*e.thruster, 20.75e6f, 69.5f, 1.2f, 3.0e3f, 0.8f, 1.0f, 1.6f, 0.02f, 30.0f);
                }

            // Kaçış kulesi atma motoru (jettison motor) alevi: normal uçuşta kuleyi atan tek motor (NASA, Launch Abort System:
            // 40 000 lbf, ~1,5 s; abort ve yönelim denetim motorları yalnız iptalde). Dört lüle, kulenin üst kısmında, egzoz
            // geriye ve dışa. Lüle geometrisi yayımlanmamış; yakın değerler (varsayım): dışa eğim 35°, ağız yarıçapı 0,08 m
            // (lüle başına 44,5 kN, p₀ = 6 MPa, C_F ≈ 1,5 → A* = 4,9 cm², ε = 4). Katı yakıt: ışıklılık ve renk SRB ile aynı.
            // Yalnız alev; duman yok (kullanıcı kararı; ExhaustEffects).
            for (int i = 0; i < 4; ++i)
            {
                constexpr double Cant = 35.0 * 3.14159265358979323846 / 180.0;
                const double az = (45.0 + 90.0 * i) * 3.14159265358979323846 / 180.0;
                flame("Kaçış kulesi", 4.0, 0.08f, 3.0f);
                Nebula::Entity& e = scene.Entities().back();
                e.name = "Kaçış kulesi/atma motoru";
                e.thruster->group = Nebula::Thrusters::SeparationMotorGroup;
                e.thruster->mount[0] = float(0.55 * std::cos(az));
                e.thruster->mount[2] = float(0.55 * std::sin(az));
                e.thruster->direction[0] = float(std::sin(Cant) * std::cos(az));
                e.thruster->direction[1] = float(-std::cos(Cant));
                e.thruster->direction[2] = float(std::sin(Cant) * std::sin(az));
                plume(*e.thruster, 6.0e6f, 4.0f, 1.14f, 1.5e6f, 1.55f, 0.90f, 0.40f, 4.0f, 0.0f);
            }

            Nebula::AscentProgram a;
            a.perigeeAltitude = ArtemisInsertionPerigee;
            a.apogeeAltitude = ArtemisInsertionApogee;
            a.cutoffAltitude = ArtemisCutoffAltitude;
            a.azimuthDeg = 90.0;
            a.verticalTime = 7.0;
            a.pitchKickDeg = 4.0;
            a.pitchKickDuration = 10.0;
            a.jettisonTime = 193.0;
            a.separationDelay = 6.0;
            vehicleSpec().ascent = a;
            vehicleSpec().maneuvers = ArtemisOrbitProgram();   // tırmanış bitince ICPS yanmaları (SceneRuntime sırayla açar)
            // Çekirdek kat ayrılınca kalan araç Orion + ICPS: Orion'un kendi eylemsizlik silindiri, dönme sınırı, süzülüş tutuşu ve
            // takip kamerası (AddOrion değerleri).
            for (Nebula::StageSpec& st : vehicleSpec().spec.stages)
                if (st.entity == "Çekirdek kat")
                {
                    Nebula::VehicleConfiguration c;
                    c.radius = 2.5; c.height = 8.7; c.maxRate = 0.5 * DegRad;
                    c.coastSunTail = true;
                    c.holdDeadband[0] = 2.0 * DegRad; c.holdDeadband[1] = 6.0 * DegRad; c.holdDeadband[2] = 4.0 * DegRad;
                    c.holdRateDeadband = 0.01 * DegRad;
                    c.chasePitchDeg = 20.0; c.chaseSideDeg = 35.0;
                    st.after = c;
                }
            AddIcpsFlame(scene, -6.75f, 1.075f);   // SLS_ICPS.glb uzatılmış lülesinin ağzı
            AddOrionWings(scene, 2.0f, ArtemisWingDeployTime);
            if (guest) AddGuest(scene, f, guest->r, guest->v);
            scene.name = "Artemis II · Kalkış ve yörünge";
            CF::Update(scene, epoch);
            Nebula::Appendages::Update(scene, 0.0, 0.0);
        }
    }

    ArtemisInsertion SimulateArtemisLaunch()
    {
        ArtemisInsertion out;
        MissionPackage package;
        if (!package.Load("Missions/ArtemisII/mission.json")) return out;
        const MissionEvent* liftoff = package.FindEvent("kalkışı");
        if (!liftoff) return out;
        Nebula::Scene s;
        BuildArtemisLaunch(s, liftoff->jd);
        Nebula::EntityId orion = Nebula::InvalidEntity;
        for (const Nebula::Entity& e : s.Entities()) if (e.name == "Orion") orion = e.id;
        if (orion == Nebula::InvalidEntity) return out;
        SceneRuntime rt;
        rt.Reset();
        rt.pilot.vehicle = orion;
        FrameInput input;
        constexpr float Dt = 1.0f / 60.0f;
        for (int frame = 0; frame < int(700.0f / Dt); ++frame)
        {
            rt.Update(s, input, Dt, nullptr);
            const Nebula::AscentPhase p = rt.ascent.Status().phase;
            if (p == Nebula::AscentPhase::Done || p == Nebula::AscentPhase::Failed) break;
        }
        if (rt.ascent.Status().phase != Nebula::AscentPhase::Done) return out;
        const Nebula::Entity& o = *s.Find(orion);
        const double t = rt.physics.GetDiagnostics().time;
        out.jd = CF::JulianDate(s.environment, t);
        out.missionTime = t;
        double r[3], v[3];
        if (!CF::LocalState(s, o, out.jd, r, v)) return out;
        CF::LocalToInertial(CF::FrameAt(s.environment, out.jd), r, v, out.state.r, out.state.v);
        out.orionFuel = o.vehicle->state.fuel;
        out.icpsFuel = o.vehicle->state.stageFuel.back();
        out.ok = true;
        return out;
    }

    namespace
    {
        // Yerel yatay yönde Δv ile iki cisim öngörüsündeki EI açısını hedefe getirir (ikiye bölme; ileri yatay itki γ'yı
        // tekdüze sığlaştırır, giriş olmayan yol "en sığ" sayılır).
        bool CorrectToFpa(Nebula::Orbital::CartesianState& s, double mu, double rEI, double targetDeg)
        {
            double h[3], u[3], hu[3], ru[3];
            Cross(s.r, s.v, h);
            const double hn = Norm(h), rn = Norm(s.r);
            for (int k = 0; k < 3; ++k) { hu[k] = h[k] / hn; ru[k] = s.r[k] / rn; }
            Cross(hu, ru, u);
            auto f = [&](double dv) {
                double v[3];
                for (int k = 0; k < 3; ++k) v[k] = s.v[k] + dv * u[k];
                const Nebula::EntryPrediction p = Nebula::EntryTargeting::Predict(s.r, v, mu, rEI);
                return p.entry ? p.fpaDeg - targetDeg : 90.0;
            };
            double lo = -200.0, hi = 200.0;
            if (f(lo) > 0.0 || f(hi) < 0.0) return false;
            for (int i = 0; i < 80; ++i)
            {
                const double mid = 0.5 * (lo + hi);
                (f(mid) < 0.0 ? lo : hi) = mid;
            }
            const double dv = 0.5 * (lo + hi);
            for (int k = 0; k < 3; ++k) s.v[k] += dv * u[k];
            return true;
        }
    }

    ArtemisReturnState SolveArtemisReturn()
    {
        ArtemisReturnState out;
        const ArtemisTrajectory traj = SolveArtemisTrajectory();
        if (!traj.ok) return out;
        const Nebula::Orbital::NBodyPropagator p = ArtemisPropagator();
        const double mu = Nebula::Ephemeris::Info(Body::Earth).gm;
        const double rEI = EarthEquatorialRadius + 121920.0;
        // RTC-1/RTC-2 sonrası yol: serbest dönüş, EI'den ~6 saat önce hedef açıya düzeltilmiş (dürtüsel).
        Nebula::Orbital::CartesianState s = traj.solution.postBurn;
        const double jdA = traj.solution.returnPerigeeJd - 6.0 / 24.0;
        if (!p.Propagate(traj.target.jdPerigee, s, jdA)) return out;
        const Nebula::Orbital::CartesianState free = s;
        if (!CorrectToFpa(s, mu, rEI, ArtemisEntryFpaDeg)) return out;
        // N-cisim yayılımıyla EI anı: adımlar arasında ikiye bölme.
        double jdPrev = jdA, jdHit = 0.0;
        Nebula::Orbital::CartesianState prev = s;
        p.Propagate(jdA, s, jdA + 0.5, [&](double jd, const Nebula::Orbital::CartesianState& x) {
            if (Norm(x.r) <= rEI) { jdHit = jd; return false; }
            jdPrev = jd; prev = x;
            return true;
        });
        if (jdHit <= 0.0) return out;
        double lo = jdPrev, hi = jdHit;
        for (int i = 0; i < 40; ++i)
        {
            const double mid = 0.5 * (lo + hi);
            Nebula::Orbital::CartesianState x = prev;
            p.Propagate(jdPrev, x, mid);
            (Norm(x.r) > rEI ? lo : hi) = mid;
        }
        out.jdInterface = 0.5 * (lo + hi);
        out.jdStart = out.jdInterface - (5.0 * 3600.0 + 600.0) / Day;
        // Bölüm başı: aynı yol, kalan sapmayla (öngörülen açı ArtemisReturnStartFpaDeg): RTC-3 bunu düzeltir.
        out.start = free;
        if (!p.Propagate(jdA, out.start, out.jdStart)) return out;
        if (!CorrectToFpa(out.start, mu, rEI, ArtemisReturnStartFpaDeg)) return out;
        out.ok = true;
        return out;
    }

    namespace
    {
        // Konuğun kalkış anındaki durumu. Kalkış sahnesi oyun fiziğiyle (tırmanış + yerberi yükseltme) uçurulur;
        // uçuş ikinci yanmaya dek sürer; bu süzülüşte Güneş'in en yüksek olduğu (gündüz) anda konuk Orion'la karşılaşır ve sahnenin kuvvet modeliyle (N-cisim + J2) T+0'a geri yayılır. Yerberi yükseltmeden önceki
        // yörünge kullanılamaz: yerberisi 28 km'dir, geriye yayılınca atmosferin içinden geçer.
        bool SolveGuestAtLaunch(double epoch, Nebula::Orbital::CartesianState& out)
        {
            Nebula::Scene s;
            BuildArtemisLaunch(s, epoch);
            Nebula::EntityId orion = Nebula::InvalidEntity;
            for (const Nebula::Entity& e : s.Entities()) if (e.name == "Orion") orion = e.id;
            if (orion == Nebula::InvalidEntity) return false;
            SceneRuntime rt;
            rt.Reset();
            rt.pilot.vehicle = orion;
            FrameInput input;
            constexpr float Dt = 1.0f / 60.0f;
            const auto center = [&]() { for (const Nebula::Entity& e : s.Entities()) if (e.name == "Dünya") return e.transform.position; return Nebula::Geometry::DVec3{}; };
            double noon = -2.0, meet = -1.0, ri[3] = {}, vi[3] = {}, firstBurnEnd = -1.0;
            for (int frame = 0; frame < 60 * 3600 && rt.maneuver.Status().completedBurns < 2; ++frame)
            {
                const Nebula::ManeuverStatus& st = rt.maneuver.Status();
                if (st.phase == Nebula::ManeuverPhase::Failed || rt.ascent.Status().phase == Nebula::AscentPhase::Failed) return false;
                if (st.phase == Nebula::ManeuverPhase::Coast && rt.timeWarp.Rate() < 10.0 && st.timeToBurn > 600.0) rt.timeWarp.Increase(s, rt.physics);
                rt.Update(s, input, Dt, nullptr);
                const Nebula::ManeuverStatus& now = rt.maneuver.Status();
                if (now.completedBurns != 1 || now.phase != Nebula::ManeuverPhase::Coast) continue;
                const double t = rt.physics.GetDiagnostics().time;
                if (firstBurnEnd < 0.0) firstBurnEnd = t;
                if (t < firstBurnEnd + 300.0 || now.timeToBurn < 600.0) continue;   // yanmalara ve dönüşlere karışmasın
                const Nebula::Geometry::DVec3 p = s.Find(orion)->transform.position, c = center();
                const double az = s.environment.sunAzimuthDeg * 3.14159265358979323846 / 180.0, el = s.environment.sunElevationDeg * 3.14159265358979323846 / 180.0;
                const double d[3] = { p.x - c.x, p.y - c.y, p.z - c.z };
                const double height = (d[0] * std::cos(el) * std::sin(az) + d[1] * std::sin(el) + d[2] * std::cos(el) * std::cos(az)) / Norm(d);
                if (height <= noon) continue;
                double r[3], v[3];
                const double jd = CF::JulianDate(s.environment, t);
                if (!CF::LocalState(s, *s.Find(orion), jd, r, v)) return false;
                CF::LocalToInertial(CF::FrameAt(s.environment, jd), r, v, ri, vi);
                noon = height;
                meet = t;
            }
            if (meet < 0.0 || noon < 0.2) return false;   // Güneş yerel ufkun en az ~12° üstünde
            GuestCrossing(ri, vi, out.r, out.v);
            return ArtemisPropagator().PropagateSeconds(CF::JulianDate(s.environment, meet), out, -meet);
        }
    }

    void BuildSkyValidationScene(Nebula::Scene& scene)
    {
        constexpr double Epoch = 2461395.25;                 // 2026-12-20 18:00 UTC (Meeus böl. 7)
        constexpr double Latitude = 39.93, Longitude = 32.85; // Ankara (jeodezik)
        constexpr double WgsA = Nebula::Geodesy::Wgs84A, WgsB = Nebula::Geodesy::Wgs84B, Rad = 3.14159265358979323846 / 180.0;
        const double geocentric = Nebula::Geodesy::GeocentricFromGeodetic(Latitude * Rad, WgsA, WgsB) / Rad;
        BuildEarthFrame(scene, Epoch, true, geocentric, Longitude);
        scene.name = "Gökyüzü doğrulama";
    }

    void BuildArtemisScene(Nebula::Scene& scene, ArtemisSection section)
    {
        ApplyArtemisModel(scene);
        if (section == ArtemisSection::Return)
        {
            const ArtemisReturnState ret = SolveArtemisReturn();
            if (!ret.ok) return;
            scene.name = "Artemis II · Dönüş ve servis modülü ayrılması";
            const EarthFrame f = BuildEarthFrame(scene, ret.jdStart);
            AddLunarTerrain(scene);
            double rl[3], vl[3];
            Nebula::CelestialMath::Apply(f.site.toLocal, ret.start.r, rl);
            Nebula::CelestialMath::Apply(f.site.toLocal, ret.start.v, vl);
            const Nebula::Geometry::DVec3 at{ f.center.x + rl[0], f.center.y + rl[1], f.center.z + rl[2] };
            // Kapsül (CM): taban çapı 5,02 m, yükseklik 3,3 m (Orion Reference Guide). Burun (+Y) hız yönünde.
            Nebula::EntityId orionId = Nebula::InvalidEntity;
            {
                Nebula::Entity& cm = MeshEntity(scene, "Orion", "Cone", 1.0);
                cm.transform.position = at;
                cm.transform.scale = { 2.51f, 1.65f, 2.51f };
                cm.meshRenderer->useColor = true;
                cm.meshRenderer->color[0] = 0.85f; cm.meshRenderer->color[1] = 0.86f; cm.meshRenderer->color[2] = 0.88f;
                const double vn = Norm(vl), rn = Norm(rl);
                double y[3] = { vl[0] / vn, vl[1] / vn, vl[2] / vn };
                const double up[3] = { rl[0] / rn, rl[1] / rn, rl[2] / rn };
                const double d = y[0] * up[0] + y[1] * up[1] + y[2] * up[2];
                double z[3] = { -(up[0] - d * y[0]), -(up[1] - d * y[1]), -(up[2] - d * y[2]) };
                const double zn = Norm(z);
                for (double& c : z) c /= zn;
                const double x[3] = { y[1] * z[2] - y[2] * z[1], y[2] * z[0] - y[0] * z[2], y[0] * z[1] - y[1] * z[0] };
                cm.transform.rotationDeg = CF::EulerFromColumns(x, y, z);
                cm.rigidBody = Nebula::RigidBodyComponent{};
                for (int k = 0; k < 3; ++k) cm.rigidBody->velocity[k] = vl[k];
                cm.rigidBody->useGravity = false;
                cm.rigidBody->mutualGravity = true;
                cm.collider = Nebula::ColliderComponent{};
                cm.collider->radius = 2.6f;
                cm.vehicle = Nebula::VehicleComponent{};
                // CM: ~10,4 t (yaklaşık), 12 × MR-104G hidrazin itici 712 N, Isp ~229 s (yaklaşık); eksen başına iki itici
                // öteleme. Ana motoru yok: kalan itki servis modülündedir.
                Nebula::VehicleSpec& sp = cm.vehicle->spec;
                sp.dryMass = 10400.0; sp.fuel = 160.0; sp.thrust = 0.0; sp.isp = 229.0;
                sp.radius = 2.51; sp.height = 3.3;
                sp.translateThrust = 1424.0; sp.maxTorque = 3000.0; sp.maxRate = 0.05;
                sp.rcsThruster = 712.0; sp.rcsIsp = 229.0;
                cm.script = Nebula::ScriptComponent{ "ArtemisReturn", true };
                cm.marker = Nebula::MarkerComponent{};
                cm.marker->label = "Artemis II · Orion";
                cm.marker->color[0] = 1.0f; cm.marker->color[1] = 0.8f; cm.marker->color[2] = 0.4f;
                cm.orbitLine = Nebula::OrbitLineComponent{};
                cm.orbitLine->color[0] = 1.0f; cm.orbitLine->color[1] = 0.8f; cm.orbitLine->color[2] = 0.4f; cm.orbitLine->color[3] = 0.55f;
                orionId = cm.id;
            }
            auto part = [&](const std::string& name, const char* mesh, float sx, float sy, float sz, float r, float g, float b) {
                Nebula::Entity& e = MeshEntity(scene, name, mesh, 1.0);
                e.transform.position = at;
                e.transform.scale = { sx, sy, sz };
                e.meshRenderer->useColor = true;
                e.meshRenderer->color[0] = r; e.meshRenderer->color[1] = g; e.meshRenderer->color[2] = b;
                e.rigidBody = Nebula::RigidBodyComponent{};
                e.rigidBody->useGravity = false;
                e.rigidBody->mutualGravity = true;
            };
            // ESM: çap ~4,1 m, boy ~4,8 m; dört güneş paneli kanadı (~7 m). Kanatlar ESM ile birlikte ayrılır.
            constexpr double SmOffset = 1.65 + 2.4, WingReach = 2.05 + 3.5;
            const char* wings[4] = { "Kanat +X", "Kanat −X", "Kanat +Z", "Kanat −Z" };
            for (int i = 0; i < 4; ++i)
                part(wings[i], "Cube", i < 2 ? 3.5f : 0.03f, 1.0f, i < 2 ? 0.03f : 3.5f, 0.15f, 0.2f, 0.45f);
            part("Servis modülü", "Cylinder", 2.05f, 2.4f, 2.05f, 0.9f, 0.9f, 0.88f);
            {
                Nebula::Entity& e = MeshEntity(scene, "Servis modülü/alev", "Cone", 1.0);
                e.meshRenderer->useColor = true;
                e.meshRenderer->color[0] = 1.0f; e.meshRenderer->color[1] = 0.6f; e.meshRenderer->color[2] = 0.25f;
                e.meshRenderer->material.emissive[0] = 1.0f; e.meshRenderer->material.emissive[1] = 0.6f; e.meshRenderer->material.emissive[2] = 0.25f;
                e.meshRenderer->material.emissiveStrength = 0.08f;
                e.meshRenderer->visible = false;
                e.thruster = Nebula::ThrusterComponent{};
                e.thruster->vehicle = "Servis modülü";
                e.thruster->mount[1] = -2.9f;
                e.thruster->radius = 0.55f;
                e.thruster->length = 5.0f;
                e.thruster->minLength = 1.0f;
                e.thruster->group = 1;
            }
            Nebula::VehicleComponent& v = *scene.Find(orionId)->vehicle;
            for (int i = 0; i < 4; ++i)
            {
                Nebula::StageSpec st;
                st.entity = wings[i]; st.dryMass = 100.0; st.offset = SmOffset; st.length = 0.0;
                st.parallel = true; st.withNext = true;
                st.side[0] = i == 0 ? WingReach : i == 1 ? -WingReach : 0.0;
                st.side[1] = i == 2 ? WingReach : i == 3 ? -WingReach : 0.0;
                v.spec.stages.push_back(st);
            }
            // ESM: kuru ~7,1 t (yaklaşık; kanatlar ayrı), kalan yakıt ~4,5 t (TLI ve dönüş düzeltmelerinden sonra), OMS-E
            // 26,7 kN, Isp 316 s; ESM tepki iticileriyle denetim torku 4 kN·m.
            Nebula::StageSpec sm;
            sm.stackLabel = "Artemis II · Orion + Servis modülü";
            sm.entity = "Servis modülü"; sm.dryMass = 7100.0; sm.fuel = 4500.0; sm.thrust = 26700.0; sm.isp = 316.0;
            sm.offset = SmOffset; sm.length = 4.8; sm.controlTorque = 4000.0;
            v.spec.stages.push_back(sm);
            Nebula::EntryProgram ep;
            ep.targetFpaDeg = ArtemisEntryFpaDeg;
            ep.correctionTime = 600.0;     // RTC-3: EI − 5 sa (NASA Flight Day 10)
            ep.separationLead = 1200.0;    // SM ayrılması: EI − 20 dk (23:33 / 23:53 UTC)
            ep.raiseLead = 960.0;          // CM "raise burn": EI − 16 dk (23:37 UTC)
            v.entry = ep;
            CF::Update(scene, ret.jdStart);
            return;
        }
        if (section == ArtemisSection::Launch)
        {
            MissionPackage package;
            if (!package.Load("Missions/ArtemisII/mission.json")) return;
            const MissionEvent* liftoff = package.FindEvent("kalkışı");
            if (!liftoff) return;
            Nebula::Orbital::CartesianState guest;
            if (!SolveGuestAtLaunch(liftoff->jd, guest)) return;
            BuildArtemisLaunch(scene, liftoff->jd, &guest);
            return;
        }
        if (section == ArtemisSection::Orbit)
        {
            const ArtemisInsertion ins = SimulateArtemisLaunch();
            if (!ins.ok) return;
            scene.name = "Artemis II · Yörünge ve sistem kontrolleri";
            const EarthFrame f = BuildEarthFrame(scene, ins.jd);
            AddLunarTerrain(scene);
            AddOrion(scene, f, ins.state.r, ins.state.v, "ArtemisOrbit", ins.orionFuel);
            Nebula::EntityId orionId = Nebula::InvalidEntity;
            for (const Nebula::Entity& e : scene.Entities()) if (e.name == "Orion") orionId = e.id;
            const Nebula::Geometry::DVec3 at = scene.Find(orionId)->transform.position;
            // ICPS (Orion'un altında; ESM lülesi gövde −5,6 m'de, Orion kat bağdaştırıcısıyla ICPS merkezi −13,5 m).
            constexpr double IcpsOffset = 13.5;
            {
                Nebula::Entity& icps = MeshEntity(scene, "ICPS", "Cylinder", 1.0);
                icps.transform.position = at;
                icps.transform.scale = { 2.5f, 6.85f, 2.5f };
                icps.meshRenderer->useColor = true;
                icps.meshRenderer->color[0] = 0.9f; icps.meshRenderer->color[1] = 0.9f; icps.meshRenderer->color[2] = 0.88f;
                icps.rigidBody = Nebula::RigidBodyComponent{};
                icps.rigidBody->useGravity = false;
                icps.rigidBody->mutualGravity = true;
            }
            AddIcpsFlame(scene, -7.2f, 0.9f);
            Nebula::VehicleComponent& v = *scene.Find(orionId)->vehicle;
            // ICPS: RL10B-2 110,1 kN, Isp 465,5 s, kuru 3,49 t (yaklaşık); denetim torku RCS + RL10 yönlendirmesi ≈ 5·10⁴ N·m.
            Nebula::StageSpec st;
            st.entity = "ICPS"; st.dryMass = 3490.0; st.fuel = ins.icpsFuel; st.thrust = 110100.0; st.isp = 465.5;
            st.offset = IcpsOffset; st.length = 13.7; st.controlTorque = 5.0e4;
            st.stackLabel = "Artemis II · Orion + Servis modülü + ICPS";
            v.spec.stages.push_back(st);
            v.maneuvers = ArtemisOrbitProgram();

            scene.Find(orionId)->meshRenderer->mesh = "model:Assets/Models/Araclar/orion_govde.glb";
            const double deployStart = ArtemisWingDeployTime - ins.missionTime;
            AddOrionWings(scene, 0.0f, deployStart);
            // Konuk: kanatların kök menteşesi açılınca Orion'un yanında; iki cisimle (Kepler, Curtis Alg. 3.4) bölüm başına geri yayılır.
            {
                const double mu = Nebula::Ephemeris::Info(Body::Earth).gm, tMeet = deployStart + 180.0;
                Nebula::Kepler::State s0, sd, guest, back;
                for (int k = 0; k < 3; ++k) { s0.r[k] = ins.state.r[k]; s0.v[k] = ins.state.v[k]; }
                if (Nebula::Kepler::Propagate(mu, s0, tMeet, sd))
                {
                    GuestBeside(sd.r, sd.v, guest.r, guest.v);
                    if (Nebula::Kepler::Propagate(mu, guest, -tMeet, back)) AddGuest(scene, f, back.r, back.v);
                }
            }
            CF::Update(scene, ins.jd);
            Nebula::Appendages::Update(scene, 0.0, 0.0);
            return;
        }
        const ArtemisTrajectory traj = SolveArtemisTrajectory();
        if (!traj.ok) return;
        const Nebula::Orbital::NBodyPropagator p = ArtemisPropagator();
        const Nebula::Orbital::FreeReturnSolution& s = traj.solution;
        double vhat[3];
        const double speed = Norm(s.postBurn.v);
        for (int k = 0; k < 3; ++k) vhat[k] = s.postBurn.v[k] / speed;

        Nebula::Orbital::CartesianState start;
        double epoch = 0.0;
        const char* script = "";
        double fuel = 8200.0;
        if (section == ArtemisSection::Tli)
        {
            // Yüksek Dünya yörüngesi: TLI'dan önceki yerberide hız = YDY yerberi hızı (itki ileri yönde). Bölüm yanmanın
            // başlamasından 15 dakika önce başlar (yerberiye 17,9 dk).
            start = s.postBurn;
            for (int k = 0; k < 3; ++k) start.v[k] = vhat[k] * traj.heoPerigeeSpeed;
            epoch = traj.target.jdPerigee - (15.0 * 60.0 + 174.5) / Day;
            p.Propagate(traj.target.jdPerigee, start, epoch);
            script = "ArtemisTli";
        }
        else
        {
            // TLI eksik yanmış (ArtemisFlybyDispersion), Ay'a 10 saat kala. Yakıt: TLI'da ~3,1 t harcandı.
            start = s.postBurn;
            for (int k = 0; k < 3; ++k) start.v[k] -= vhat[k] * ArtemisFlybyDispersion;
            epoch = traj.target.jdClosest - ArtemisFlybyLeadHours / 24.0;
            p.Propagate(traj.target.jdPerigee, start, epoch);
            script = "ArtemisFlyby";
            fuel = 5100.0;
        }
        scene.name = section == ArtemisSection::Tli ? "Artemis II · Ay'a geçiş (TLI)" : "Artemis II · Ay yakın geçişi";
        const EarthFrame f = BuildEarthFrame(scene, epoch);
        AddLunarTerrain(scene);
        AddOrion(scene, f, start.r, start.v, script, fuel);
        if (section == ArtemisSection::Tli)
        {
            // Otonom Ay'a geçiş yanması: yerberide, Ay'ın önünden 6 544 km'den geçen serbest dönüş yolu (ApsisManeuver, yakın geçiş).
            Nebula::ManeuverProgram m;
            Nebula::ApsisBurn b;
            b.atApoapsis = false;
            b.flybyBody = static_cast<int>(Body::Moon);
            b.targetAltitude = 6544e3;
            m.burns.push_back(b);
            m.leadTime = 420.0;
            for (Nebula::Entity& e : scene.Entities()) if (e.vehicle && e.name == "Orion") e.vehicle->maneuvers = m;
        }
        else
        {
            Nebula::ManeuverProgram m;
            Nebula::ApsisBurn b;
            b.atTime = 600.0;
            b.flybyBody = static_cast<int>(Body::Moon);
            b.targetAltitude = 6544e3;
            b.returnPeriapsisAltitude = 46e3;   // giriş arayüzünde −6° (ArtemisEntryFpaDeg)
            m.burns.push_back(b);
            m.leadTime = 420.0;
            for (Nebula::Entity& e : scene.Entities()) if (e.vehicle && e.name == "Orion") e.vehicle->maneuvers = m;
        }
        CF::Update(scene, epoch);
    }

    // ---------------------------------------------------------------------------------------------------------------------
    // ISS savunması (kurgu oyun bölümü). Araçlar ve silahlar kurgudur; fizik gerçektir (Engine/Combat): mermi ve enkaz Dünya'nın
    // çekim alanında yayılır, geri tepme ve isabet momentumu korunur, parçalanma NASA standart parçalanma modeliyle.
    // Modeller: Tools/combat_vehicles.py (Assets/Models/Araclar/Savas/); ağızlar ve isabet kutuları o ölçülerle.
    // ---------------------------------------------------------------------------------------------------------------------
    namespace
    {
        Nebula::HitBox Box(float cx, float cy, float cz, float hx, float hy, float hz)
        {
            Nebula::HitBox b;
            b.center[0] = cx; b.center[1] = cy; b.center[2] = cz;
            b.half[0] = hx; b.half[1] = hy; b.half[2] = hz;
            return b;
        }
        Nebula::WeaponSpec Weapon(Nebula::WeaponKind kind, const char* name, float mx, float my, float mz)
        {
            Nebula::WeaponSpec w;
            w.kind = kind;
            w.name = name;
            w.mount[0] = mx; w.mount[1] = my; w.mount[2] = mz;
            return w;
        }
        // Burun (+Y) verilen yöne, −Z yerel düşeye (dışa) bakan yönelim.
        Nebula::Geometry::Vec3 NoseAlong(const double dir[3], const double up[3])
        {
            double y[3] = { dir[0], dir[1], dir[2] };
            const double yn = Norm(y);
            for (double& c : y) c /= yn;
            const double d = y[0] * up[0] + y[1] * up[1] + y[2] * up[2];
            double z[3] = { -(up[0] - d * y[0]), -(up[1] - d * y[1]), -(up[2] - d * y[2]) };
            const double zn = Norm(z);
            for (double& c : z) c /= zn;
            const double x[3] = { y[1] * z[2] - y[2] * z[1], y[2] * z[0] - y[0] * z[2], y[0] * z[1] - y[1] * z[0] };
            return CF::EulerFromColumns(x, y, z);
        }
    }

    void BuildIssDefenseScene(Nebula::Scene& scene, DefenseSection section)
    {
        constexpr double Epoch = 2461770.25;        // 2027-12-21 18:00 UTC (temsilî)
        const double gm = Nebula::Ephemeris::Info(Body::Earth).gm;
        scene.name = section == DefenseSection::Defense ? "ISS savunması (kurgu)" : section == DefenseSection::Patrol ? "Yörünge devriyesi (kurgu)" : "Sonsuz nöbet (kurgu)";
        const EarthFrame f = BuildEarthFrame(scene, Epoch);
        scene.environment.encounter = section == DefenseSection::Defense ? "Missions/IssSavunma/dalgalar.json"
            : section == DefenseSection::Patrol ? "Missions/IssSavunma/devriye.json" : "Missions/IssSavunma/sonsuz.json";
        scene.environment.exposureCompensationEV = 1.0f;   // güneşli beyaz gövde ekran beyazına yaklaşsın (Scene.h)
        scene.environment.planetshine = 0.30f;   // Dünya Bond yansıtabilirliği ~0,3 (NASA Earth Fact Sheet)

        // ISS yörüngesi: 420 km dairesel, 51,6° (NASA ISS Facts). Faz: Güneş altı noktasına 60° kala (önünde ~2/3 tur gündüz;
        // gölge girişi Güneş altından ~110° sonra).
        Nebula::Kepler::Elements el;
        el.a = EarthEquatorialRadius + 420e3;
        el.inclinationDeg = 51.6;
        el.raanDeg = 120.0;
        {
            double sun[3];
            Nebula::Ephemeris::Centric(Body::Earth, Body::Sun, Epoch, sun);
            const double sn = Norm(sun);
            double best = -2.0, bestM = 0.0;
            for (int i = 0; i < 360; ++i)
            {
                el.meanAnomalyDeg = i;
                const Nebula::Kepler::State s = Nebula::Kepler::FromElements(gm, el);
                const double c = (s.r[0] * sun[0] + s.r[1] * sun[1] + s.r[2] * sun[2]) / (Norm(s.r) * sn);
                if (c > best) { best = c; bestM = i; }
            }
            el.meanAnomalyDeg = bestM - 60.0;
        }
        auto local = [&](const double eq[3], double out[3]) { Nebula::CelestialMath::Apply(f.site.toLocal, eq, out); };

        // ISS: kinematik (Kepler, CelestialFrame her karede konur; hız merkezi farkla). Korunan cisim (takım 0).
        // Dayanım 20 MJ (oyun kuralı). İsabet hacmi kaba kutular (model ekseninde; ölçek 1,445): kiriş, basınçlı modüller,
        // dört güneş paneli kanat grubu.
        {
            Nebula::Entity& iss = MeshEntity(scene, "ISS", "model:Assets/Models/Araclar/ISS.glb", 1.445);
            iss.celestial = Nebula::CelestialBodyComponent{};
            iss.celestial->body = -1;
            iss.celestial->parent = static_cast<int>(Body::Earth);
            iss.celestial->semiMajorAxis = el.a;
            iss.celestial->inclinationDeg = el.inclinationDeg;
            iss.celestial->raanDeg = el.raanDeg;
            iss.celestial->meanAnomalyDeg = el.meanAnomalyDeg;
            iss.rigidBody = Nebula::RigidBodyComponent{};
            iss.rigidBody->kinematic = true;
            iss.rigidBody->mass = 420000.0;
            iss.rigidBody->useGravity = false;
            iss.rigidBody->mutualGravity = false;
            iss.marker = Nebula::MarkerComponent{};
            iss.marker->label = "ISS";
            iss.marker->color[0] = 0.55f; iss.marker->color[1] = 0.95f; iss.marker->color[2] = 0.6f;
            Nebula::CombatComponent c;
            c.team = 0;
            c.hullMax = 2.0e7;
            c.absorptivity = 0.3;
            c.hitboxes = { Box(0, 0, 0, 1.8f, 1.8f, 37.5f), Box(0, -2.0f, 0, 15.5f, 2.6f, 3.2f),
                Box(0, -3.0f, 26.0f, 3.0f, 12.5f, 11.5f), Box(0, -3.0f, -26.0f, 3.0f, 12.5f, 11.5f) };
            iss.combat = c;
        }

        // Öteki istasyonlar ve uydular. Yerleri KURGUDUR: gerçek Tiangong 41,5° eğimli ayrı bir yörüngededir; burada aynı bölümde
        // uçulabilsin diye ISS'nin yakınına konur. Hepsi kendi Kepler yörüngesinde raydadır: aynı yarı büyük eksende faz farkı sabit
        // uzaklık, eğim ve düğüm farkı yörünge düzlemine dik salınım, farklı yarı büyük eksen yavaş kayma verir (Vallado, §6.6).
        {
            struct Station { const char* name; const char* model; double along, da, dInc; double mass, hull; float color[3]; std::vector<Nebula::HitBox> boxes; };
            const Station stations[] = {
                { "Tiangong", "tiangong", 5200.0, 0.0, 0.006, 97000.0, 1.2e7, { 1.0f, 0.75f, 0.35f }, { Box(0, 0, 0, 20.0f, 2.1f, 2.1f), Box(0, -8.0f, 0, 2.1f, 13.5f, 2.1f), Box(19.6f, 0, 0, 2.3f, 0.3f, 23.0f), Box(-19.6f, 0, 0, 2.3f, 0.3f, 23.0f) } },
                { "Rus İstasyonu (konsept)", "rus_istasyonu", -5600.0, 0.0, -0.008, 110000.0, 1.2e7, { 0.55f, 0.75f, 1.0f }, { Box(0, 1.0f, 0, 2.1f, 14.0f, 2.3f), Box(0, 0, 0, 10.0f, 1.8f, 1.8f), Box(0, 0, -10.0f, 1.0f, 1.0f, 9.0f), Box(0, 0, -14.0f, 17.6f, 2.2f, 5.5f) } },
                { "İletişim uydusu", "uydu_iletisim", 2300.0, 0.0, 0.03, 4200.0, 2.0e6, { 0.4f, 0.95f, 1.0f }, { Box(0, 0.5f, 0, 3.4f, 2.6f, 1.3f), Box(0, -0.6f, 0, 1.3f, 0.2f, 12.2f) } },
                { "Gözlem uydusu", "uydu_gozlem", -2600.0, -900.0, 0.018, 9000.0, 2.0e6, { 0.4f, 0.95f, 1.0f }, { Box(0, 0.9f, 0, 1.5f, 3.5f, 1.5f), Box(0, -1.0f, 0, 9.0f, 0.2f, 1.5f) } },
                { "Enerji uydusu", "uydu_enerji", 900.0, 1100.0, -0.02, 14000.0, 2.5e6, { 1.0f, 0.85f, 0.35f }, { Box(0, 0, 0, 1.6f, 2.0f, 1.6f), Box(0, 0, 0, 14.6f, 2.5f, 14.6f) } },
            };
            for (const Station& t : stations)
            {
                Nebula::Entity& e = MeshEntity(scene, t.name, std::string("model:Assets/Models/Araclar/Istasyonlar/") + t.model + ".glb", 1.0);
                e.celestial = Nebula::CelestialBodyComponent{};
                e.celestial->body = -1;
                e.celestial->parent = static_cast<int>(Body::Earth);
                e.celestial->semiMajorAxis = el.a + t.da;
                e.celestial->inclinationDeg = el.inclinationDeg + t.dInc;
                e.celestial->raanDeg = el.raanDeg;
                e.celestial->meanAnomalyDeg = el.meanAnomalyDeg + t.along / el.a * 180.0 / 3.14159265358979323846;
                e.rigidBody = Nebula::RigidBodyComponent{};
                e.rigidBody->kinematic = true;
                e.rigidBody->mass = t.mass;
                e.rigidBody->useGravity = false;
                e.rigidBody->mutualGravity = false;
                e.marker = Nebula::MarkerComponent{};
                e.marker->label = t.name;
                for (int k = 0; k < 3; ++k) e.marker->color[k] = t.color[k];
                Nebula::CombatComponent c;
                c.team = 0;
                c.hullMax = t.hull;
                c.hitboxes = t.boxes;
                e.combat = c;
            }
        }

        // Oyuncu: "Muhafız" devriye aracı, ISS'nin 400 m gerisinde aynı yörüngede, burnu ISS'ye (gidiş yönü).
        el.meanAnomalyDeg -= 400.0 / el.a * 180.0 / 3.14159265358979323846;
        const Nebula::Kepler::State ps = Nebula::Kepler::FromElements(gm, el);
        double rl[3], vl[3];
        local(ps.r, rl);
        local(ps.v, vl);
        const double rn = Norm(rl);
        const double up[3] = { rl[0] / rn, rl[1] / rn, rl[2] / rn };
        {
            Nebula::Entity& p = MeshEntity(scene, "Muhafız", "model:Assets/Models/Araclar/Savas/muhafiz.glb", 1.0);
            p.transform.position = Nebula::Geometry::DVec3{ f.center.x + rl[0], f.center.y + rl[1], f.center.z + rl[2] };
            p.transform.rotationDeg = NoseAlong(vl, up);
            p.rigidBody = Nebula::RigidBodyComponent{};
            for (int k = 0; k < 3; ++k) p.rigidBody->velocity[k] = vl[k];
            p.rigidBody->mass = 4000.0;
            p.rigidBody->useGravity = false;
            p.rigidBody->mutualGravity = true;
            p.vehicle = Nebula::VehicleComponent{};
            Nebula::VehicleSpec& s = p.vehicle->spec;
            // KURGU sürücü (oyun kuralı): 110 kN (~28 m/s²), öteleme 36 kN (~9 m/s²), dönme 30 kN·m, en çok 60°/s. Özgül itki
            // kimyasal motorların çok üstündedir; hareket denklemi yine Newton, yakıt akışı yine F / (Isp g₀).
            s.dryMass = 2500.0; s.fuel = 1500.0; s.thrust = 110000.0; s.isp = 20000.0;
            s.radius = 1.05; s.height = 7.5;
            s.translateThrust = 36000.0; s.maxTorque = 30000.0; s.maxRate = 1.05;
            s.rcsThruster = 9000.0; s.rcsIsp = 20000.0;
            // Dönme: burun ve sapma 30 kN·m, yatış 4 kN·m (açısal ivme ~1,5 ve ~1,8 rad/s²).
            s.rcsTorqueLimit[0] = s.rcsTorqueLimit[2] = 3.0e4; s.rcsTorqueLimit[1] = 4.0e3;
            p.marker = Nebula::MarkerComponent{};
            p.marker->label = "Muhafız";
            p.marker->color[0] = 1.0f; p.marker->color[1] = 0.65f; p.marker->color[2] = 0.2f;
            // Kokpit: camlı burunda kaptan koltuğu. Kabin (koltuklar, ışıklar) Tools/cabin_fittings.py ile eklenir.
            Nebula::CockpitComponent ck;
            ck.eye[0] = 0.0f; ck.eye[1] = 3.2f; ck.eye[2] = -0.25f;
            ck.forward[0] = 0.0f; ck.forward[1] = 1.0f; ck.forward[2] = 0.0f;
            ck.up[0] = 0.0f; ck.up[1] = 0.0f; ck.up[2] = -1.0f;
            ck.fovDeg = 64.0f;
            p.cockpit = ck;
            p.vehicle->chaseAxes = true;
            p.vehicle->chaseForward[0] = 0.0f; p.vehicle->chaseForward[1] = 1.0f; p.vehicle->chaseForward[2] = 0.0f;
            p.vehicle->chaseUp[0] = 0.0f; p.vehicle->chaseUp[1] = 0.0f; p.vehicle->chaseUp[2] = -1.0f;
            p.vehicle->chasePitchDeg = 8.0f;   // araç kadrajın altında, burnun önü açık (SceneRuntime::FollowCamera)

            Nebula::CombatComponent c;
            c.team = 1;
            c.hullMax = 1.5e6;
            c.absorptivity = 0.4;
            // Kalkan, enerji ve savunma (kurgu oyun kuralı; Engine/Combat/CombatTypes.h)
            c.shieldMax = 6.0e5; c.shieldRegen = 4.5e4; c.shieldDelay = 4.0;
            c.energyMax = 100.0; c.energyRegen = 7.0;
            auto ability = [&](Nebula::AbilityKind kind, double cost, double cooldown, double duration, double radius, double strength) {
                Nebula::AbilitySpec& a = c.abilities[static_cast<int>(kind)];
                a.available = true; a.energyCost = cost; a.cooldown = cooldown; a.duration = duration; a.radius = radius; a.strength = strength;
            };
            ability(Nebula::AbilityKind::Absorber, 25.0, 20.0, 6.0, 70.0, 0.75);
            ability(Nebula::AbilityKind::Flare, 10.0, 8.0, 4.0, 900.0, 1.0);
            ability(Nebula::AbilityKind::Smoke, 20.0, 22.0, 9.0, 130.0, 1.0);
            ability(Nebula::AbilityKind::Jammer, 35.0, 28.0, 8.0, 1800.0, 7.0);
            c.hitboxes = { Box(0, 1.25f, 0, 1.6f, 3.75f, 1.6f), Box(0, -2.35f, 0, 1.6f, 0.85f, 1.1f), Box(3.05f, 0.1f, 0, 1.5f, 0.8f, 0.05f), Box(-3.05f, 0.1f, 0, 1.5f, 0.8f, 0.05f),
                Box(1.95f, 2.4f, 0, 0.35f, 2.4f, 0.95f), Box(-1.95f, 2.4f, 0, 0.35f, 2.4f, 0.95f) };
            // Kinetik top: 100 g izli mermi, 1 km/s, 10 atış/s, 400 atım (geri tepme her atışta 0,025 m/s).
            Nebula::WeaponSpec gun = Weapon(Nebula::WeaponKind::Kinetic, "Kinetik top", 1.95f, 4.95f, 0.55f);
            gun.ammo = 400; gun.interval = 0.1; gun.range = 3000.0; gun.projectileMass = 0.1; gun.muzzleSpeed = 1000.0; gun.projectileLife = 12.0;
            gun.gimbalDeg = 3.0;   // taret: ±3° (atış denetimi namluyu nişan yönüne çevirir)
            // Lazer: 100 kW iterbiyum fiber (λ 1,07 µm), çıkış bel yarıçapı 10 cm, M² 1,5; verim %35, ısı deposu 20 kJ/K,
            // radyatör 2 × (3 × 1,6 m) × 2 yüz ≈ 19 m², ε 0,85; 400 K'de kesilir.
            Nebula::WeaponSpec laser = Weapon(Nebula::WeaponKind::Laser, "Lazer", 0.0f, 4.75f, 1.4f);
            laser.laserPower = 100e3; laser.wavelength = 1.07e-6; laser.beamWaist = 0.1; laser.beamQuality = 1.5; laser.efficiency = 0.35;
            laser.heatCapacity = 2.0e4; laser.radiatorArea = 19.2; laser.emissivity = 0.85; laser.temperatureLimit = 400.0; laser.range = 5000.0;
            laser.gimbalDeg = 2.0;   // hızlı yönlendirme aynası
            laser.energyCost = 9.0;  // EN/s
            // Güdümlü önleyici: 15 kg, 450 N (30 m/s²), Δv 600 m/s, N = 4, istenen yaklaşma 150 m/s; 4 adet.
            Nebula::WeaponSpec missile = Weapon(Nebula::WeaponKind::Interceptor, "Güdümlü önleyici", 1.95f, 1.95f, -0.55f);
            missile.ammo = 4; missile.interval = 1.0; missile.range = 8000.0; missile.projectileMass = 15.0; missile.muzzleSpeed = 5.0;
            missile.projectileLife = 90.0; missile.thrust = 450.0; missile.deltaV = 600.0; missile.navigationGain = 4.0; missile.closingSpeed = 150.0;
            // Ağ: 10 kg kapsül, 30 m/s; ağız 8 m (1,5 s'de açılır), 20 m/s üstü göreli hızda yırtılır. Yakalananı 200 N kit,
            // Δv 150 m/s ile yörüngeden indirir (RemoveDEBRIS ağ deneyi ölçeğinde, kurgu kit).
            Nebula::WeaponSpec net = Weapon(Nebula::WeaponKind::Net, "Ağ", -0.75f, 2.95f, 1.72f);
            net.ammo = 3; net.interval = 2.0; net.range = 600.0; net.projectileMass = 10.0; net.muzzleSpeed = 30.0; net.projectileLife = 60.0;
            net.netRadius = 4.0; net.netDeployTime = 1.5; net.netMaxSpeed = 20.0; net.deorbitThrust = 200.0; net.deorbitDeltaV = 150.0;
            net.gimbalDeg = 5.0;
            // KURGU enerji silahları: isabet zararı ve enerji bedeli oyun dengesidir (EN: enerji birimi).
            Nebula::WeaponSpec plasma = Weapon(Nebula::WeaponKind::Plasma, "Plazma topu", -1.95f, 4.78f, 0.55f);
            plasma.ammo = -1; plasma.interval = 0.28; plasma.range = 2500.0; plasma.projectileMass = 0.02; plasma.muzzleSpeed = 900.0; plasma.projectileLife = 4.0;
            plasma.gimbalDeg = 4.0; plasma.energyCost = 3.5; plasma.blastRadius = 7.0; plasma.blastEnergy = 6.0e4;
            Nebula::WeaponSpec rail = Weapon(Nebula::WeaponKind::Railgun, "Railgun", 0.0f, 4.75f, -1.8f);
            rail.ammo = -1; rail.interval = 2.2; rail.range = 6000.0; rail.projectileMass = 0.3; rail.muzzleSpeed = 6000.0; rail.projectileLife = 3.0;
            rail.gimbalDeg = 1.5; rail.energyCost = 28.0; rail.blastEnergy = 5.5e5;
            Nebula::WeaponSpec swarm = Weapon(Nebula::WeaponKind::Swarm, "Enerji roketleri", -1.95f, 1.95f, -0.55f);
            swarm.ammo = -1; swarm.interval = 6.0; swarm.range = 4000.0; swarm.projectileMass = 4.0; swarm.muzzleSpeed = 25.0; swarm.projectileLife = 25.0;
            swarm.thrust = 480.0; swarm.deltaV = 1100.0; swarm.navigationGain = 4.0; swarm.closingSpeed = 260.0; swarm.energyCost = 32.0;
            swarm.salvo = 6; swarm.salvoDelay = 0.13; swarm.blastRadius = 14.0; swarm.blastEnergy = 1.1e5;
            Nebula::WeaponSpec emp = Weapon(Nebula::WeaponKind::Emp, "EMP darbesi", 0.0f, -2.2f, 0.0f);
            emp.ammo = -1; emp.interval = 14.0; emp.range = 900.0; emp.projectileMass = 0.0; emp.muzzleSpeed = 600.0; emp.energyCost = 45.0;
            emp.blastRadius = 900.0; emp.blastEnergy = 4.0e5; emp.stunTime = 6.0;
            Nebula::WeaponSpec nova = Weapon(Nebula::WeaponKind::Nova, "Nova", 0.0f, 3.65f, 1.85f);
            nova.ammo = -1; nova.interval = 16.0; nova.range = 3000.0; nova.projectileMass = 1.0; nova.muzzleSpeed = 450.0; nova.projectileLife = 8.0;
            nova.gimbalDeg = 3.0; nova.energyCost = 65.0; nova.blastRadius = 160.0; nova.blastEnergy = 9.0e5;
            c.weapons = { gun, laser, missile, net, plasma, rail, swarm, emp, nova };
            p.combat = c;
        }
        // Motor alevleri (Effects/RocketPlume; görünüm kurgu sürücüye göre mavi): ana motor ve iki yan yuva, gazla birlikte yanar.
        for (int i = 0; i < 3; ++i)
        {
            Nebula::Entity& t = scene.CreateEntity(i == 0 ? "Muhafız ana motor" : i == 1 ? "Muhafız sağ motor" : "Muhafız sol motor");
            t.meshRenderer = Nebula::MeshRendererComponent{};   // Thrusters::Update koni ağını araca göre yerleştirir; jet açıkken çizilmez
            t.meshRenderer->mesh = "Cone";
            t.meshRenderer->visible = false;
            t.thruster = Nebula::ThrusterComponent{};
            Nebula::ThrusterComponent& th = *t.thruster;
            th.vehicle = "Muhafız";
            th.mount[0] = i == 0 ? 0.0f : i == 1 ? 1.32f : -1.32f; th.mount[1] = i == 0 ? -3.95f : -3.5f; th.mount[2] = 0.0f;
            th.direction[0] = 0.0f; th.direction[1] = -1.0f; th.direction[2] = 0.0f;
            th.radius = i == 0 ? 0.5f : 0.25f; th.length = i == 0 ? 9.0f : 5.0f; th.minLength = 1.0f; th.group = 1;
            th.plume.enabled = true; th.plume.chamberPressure = 2.0e6f; th.plume.areaRatio = 25.0f; th.plume.gamma = 1.25f; th.plume.luminance = 4.0e4f;
            th.plume.color[0] = 0.55f; th.plume.color[1] = 1.0f; th.plume.color[2] = 2.1f; th.plume.opticalDepth = 0.06f;
        }

        // RCS (grup 0): modeldeki sekiz küme (muhafiz_model.py; y = 2,0 m'de r 1,62, −2,2 m'de r 1,10, 45° aralı), kümede beş nozul: ±Y, ±teğet,
        // dışa. 4500 N: burun yönünde 8 × 4500 = 36 kN (translateThrust ile aynı). Alevler ve dinamik aynı eyleyicilerdir (BindRcs).
        int jet = 0;
        for (const double y : { 2.0, -2.2 })
            for (int k = 0; k < 4; ++k)
            {
                const double a = (45.0 + 90.0 * k) * 3.14159265358979323846 / 180.0, ux = std::cos(a), uz = std::sin(a);
                const double dirs[5][3] = { { 0, 1, 0 }, { 0, -1, 0 }, { -uz, 0, ux }, { uz, 0, -ux }, { ux, 0, uz } };
                for (const double* d : dirs)
                {
                    Nebula::Entity& t = scene.CreateEntity("Muhafız RCS " + std::to_string(++jet));
                    t.meshRenderer = Nebula::MeshRendererComponent{};
                    t.meshRenderer->mesh = "Cone";
                    t.meshRenderer->visible = false;
                    t.thruster = Nebula::ThrusterComponent{};
                    Nebula::ThrusterComponent& th = *t.thruster;
                    th.vehicle = "Muhafız";
                    const double rr = y > 0.0 ? 1.62 : 1.10, c[3] = { rr * ux, y, rr * uz };
                    for (int i = 0; i < 3; ++i) { th.mount[i] = float(c[i] + 0.21 * d[i]); th.direction[i] = float(d[i]); }
                    th.radius = 0.05f; th.length = 2.2f; th.minLength = 0.4f; th.group = 0; th.thrust = 4500.0f;
                    th.plume.enabled = true; th.plume.chamberPressure = 1.0e6f; th.plume.areaRatio = 60.0f; th.plume.gamma = 1.25f; th.plume.luminance = 3.0e4f;
                    th.plume.color[0] = 0.75f; th.plume.color[1] = 1.0f; th.plume.color[2] = 1.45f; th.plume.opticalDepth = 0.04f;
                }
            }
        // Büyük enkaz parçalarının görünümü (Tools/debris_models.py; ~1 m, motor parçanın boyuyla ölçekler).
        for (const char* piece : { "panel", "kafes", "govde", "hucre", "motor" })
        {
            Nebula::Entity& e = MeshEntity(scene, std::string("Şablon enkaz ") + piece, std::string("model:Assets/Models/Araclar/Savas/enkaz_") + piece + ".glb", 1.0);
            e.active = false;
            scene.environment.debrisTemplates.push_back(e.name);
        }

        // Düşman şablonları (etkin değil): dalga yöneticisi çoğaltıp yerleştirir. ISS'den 20 km uzakta beklerler.
        double tl[3];
        {
            const Nebula::Kepler::State is = Nebula::Kepler::FromElements(gm, el);
            local(is.r, tl);
        }
        auto parked = [&](double dy) { return Nebula::Geometry::DVec3{ f.center.x + tl[0] * 1.003, f.center.y + tl[1] * 1.003 + dy, f.center.z + tl[2] * 1.003 }; };
        {
            Nebula::Entity& h = MeshEntity(scene, "Şablon Avcı", "model:Assets/Models/Araclar/Savas/avci_uydu.glb", 1.0);
            h.active = false;
            h.transform.position = parked(0.0);
            h.rigidBody = Nebula::RigidBodyComponent{};
            h.rigidBody->mass = 800.0;
            h.rigidBody->useGravity = false;
            h.rigidBody->mutualGravity = true;
            h.vehicle = Nebula::VehicleComponent{};
            Nebula::VehicleSpec& s = h.vehicle->spec;
            s.dryMass = 600.0; s.fuel = 200.0; s.thrust = 1000.0; s.isp = 300.0;
            s.radius = 0.9; s.height = 2.0;
            s.translateThrust = 300.0; s.maxTorque = 300.0; s.maxRate = 0.3;
            s.rcsThruster = 50.0; s.rcsIsp = 280.0;
            h.marker = Nebula::MarkerComponent{};
            h.marker->label = "Avcı";
            h.marker->color[0] = 1.0f; h.marker->color[1] = 0.25f; h.marker->color[2] = 0.2f;
            Nebula::CombatComponent c;
            c.team = 2;
            c.hullMax = 3.5e5;
            c.absorptivity = 0.5;
            c.hitboxes = { Box(0, 0, 0, 0.8f, 1.0f, 0.8f), Box(2.5f, -0.2f, 0, 1.2f, 0.03f, 0.6f), Box(-2.5f, -0.2f, 0, 1.2f, 0.03f, 0.6f) };
            Nebula::WeaponSpec gun = Weapon(Nebula::WeaponKind::Kinetic, "Top", 0.0f, 2.4f, 0.0f);
            gun.ammo = 300; gun.interval = 0.4; gun.range = 2500.0; gun.projectileMass = 0.05; gun.muzzleSpeed = 800.0; gun.projectileLife = 10.0;
            gun.gimbalDeg = 2.0;
            c.weapons = { gun };
            c.autonomy = Nebula::CombatAutonomy::Hunter;
            c.autonomyTarget = "ISS";
            c.standoff = 700.0;
            h.combat = c;
        }
        {
            Nebula::Entity& d = MeshEntity(scene, "Şablon Dron", "model:Assets/Models/Araclar/Savas/kamikaze_dron.glb", 1.0);
            d.active = false;
            d.transform.position = parked(30.0);
            d.rigidBody = Nebula::RigidBodyComponent{};
            d.rigidBody->mass = 150.0;
            d.rigidBody->useGravity = false;
            d.rigidBody->mutualGravity = true;
            d.vehicle = Nebula::VehicleComponent{};
            Nebula::VehicleSpec& s = d.vehicle->spec;
            s.dryMass = 120.0; s.fuel = 30.0; s.thrust = 600.0; s.isp = 290.0;
            s.radius = 0.35; s.height = 2.1;
            s.translateThrust = 150.0; s.maxTorque = 80.0; s.maxRate = 0.6;
            s.rcsThruster = 25.0; s.rcsIsp = 280.0;
            d.marker = Nebula::MarkerComponent{};
            d.marker->label = "Dron";
            d.marker->color[0] = 1.0f; d.marker->color[1] = 0.45f; d.marker->color[2] = 0.15f;
            Nebula::CombatComponent c;
            c.team = 2;
            c.hullMax = 8.0e4;
            c.absorptivity = 0.6;
            c.hitboxes = { Box(0, 0, 0, 0.36f, 1.05f, 0.36f) };
            c.autonomy = Nebula::CombatAutonomy::Drone;
            c.autonomyTarget = "ISS";
            d.combat = c;
        }
        // Kurgu düşman sınıfları ve dost refakatçi (hepsi şablon). Değerler oyun dengesidir.
        struct Class
        {
            const char* name; const char* label; const char* model;
            int team; Nebula::CombatAutonomy mode; const char* target;
            double dry, fuel, thrust, side, torque, rate, radius, height;
            double hull, shield, standoff, speed; int rank; double jam;
            Nebula::HitBox box;
            float color[3];
        };
        using Mode = Nebula::CombatAutonomy;
        const Class classes[] = {
            { "Şablon Akıncı", "Akıncı", "akinci", 2, Mode::Hunter, "Muhafız", 900.0, 300.0, 15000.0, 6000.0, 3000.0, 0.9, 0.8, 4.0,
                2.6e5, 0.0, 380.0, 60.0, 0, 0.0, Box(0, 0.2f, 0, 1.5f, 1.9f, 0.6f), { 1.0f, 0.35f, 0.15f } },
            { "Şablon Bombardıman", "Bombardıman", "bombardiman", 2, Mode::Hunter, "ISS", 4500.0, 900.0, 18000.0, 8000.0, 16000.0, 0.4, 1.9, 5.0,
                7.0e5, 2.5e5, 1100.0, 30.0, 1, 0.0, Box(0, 0, 0, 2.2f, 2.6f, 1.0f), { 1.0f, 0.2f, 0.4f } },
            { "Şablon Karıştırıcı", "Karıştırıcı", "karistirici", 2, Mode::Hunter, "Muhafız", 1500.0, 400.0, 9000.0, 4000.0, 5000.0, 0.5, 2.2, 3.4,
                3.5e5, 3.0e5, 1300.0, 40.0, 1, 1700.0, Box(0, 0, 0, 1.6f, 1.5f, 1.6f), { 0.7f, 0.35f, 1.0f } },
            { "Şablon Kruvazör", "Kruvazör", "kruvazor", 2, Mode::Hunter, "ISS", 60000.0, 8000.0, 160000.0, 80000.0, 1.6e6, 0.2, 5.0, 24.0,
                4.5e6, 1.6e6, 1300.0, 22.0, 2, 0.0, Box(0, 0, 0, 6.2f, 12.0f, 2.8f), { 1.0f, 0.1f, 0.1f } },
            { "Şablon Refakatçi", "Refakatçi", "refakatci", 1, Mode::Escort, "Muhafız", 220.0, 80.0, 9000.0, 4500.0, 700.0, 1.4, 0.5, 1.8,
                2.0e5, 1.2e5, 45.0, 90.0, 0, 0.0, Box(0, 0.1f, 0, 1.0f, 0.9f, 0.35f), { 0.35f, 0.7f, 1.0f } },
        };
        double offset = 60.0;
        for (const Class& k : classes)
        {
            Nebula::Entity& e = MeshEntity(scene, k.name, std::string("model:Assets/Models/Araclar/Savas/") + k.model + ".glb", 1.0);
            e.active = false;
            e.transform.position = parked(offset);
            offset += 60.0;
            e.rigidBody = Nebula::RigidBodyComponent{};
            e.rigidBody->mass = k.dry + k.fuel;
            e.rigidBody->useGravity = false;
            e.rigidBody->mutualGravity = true;
            e.vehicle = Nebula::VehicleComponent{};
            Nebula::VehicleSpec& s = e.vehicle->spec;
            s.dryMass = k.dry; s.fuel = k.fuel; s.thrust = k.thrust; s.isp = 8000.0;
            s.radius = k.radius; s.height = k.height;
            s.translateThrust = k.side; s.maxTorque = k.torque; s.maxRate = k.rate;
            s.rcsThruster = 0.25 * k.side; s.rcsIsp = 8000.0;
            e.marker = Nebula::MarkerComponent{};
            e.marker->label = k.label;
            for (int i = 0; i < 3; ++i) e.marker->color[i] = k.color[i];
            Nebula::CombatComponent c;
            c.team = k.team;
            c.hullMax = k.hull; c.shieldMax = k.shield; c.shieldRegen = 0.05 * k.shield; c.shieldDelay = 6.0;
            c.absorptivity = 0.5;
            c.hitboxes = { k.box };
            c.autonomy = k.mode; c.autonomyTarget = k.target; c.standoff = k.standoff; c.aiSpeed = k.speed; c.rank = k.rank; c.jamRadius = k.jam;
            Nebula::WeaponSpec gun = Weapon(Nebula::WeaponKind::Kinetic, "Top", 0.0f, float(0.5 * k.height + 0.3), 0.0f);
            gun.ammo = -1; gun.interval = 0.25; gun.range = 2000.0; gun.projectileMass = 0.04; gun.muzzleSpeed = 800.0; gun.projectileLife = 6.0; gun.gimbalDeg = 5.0;
            Nebula::WeaponSpec bolt = Weapon(Nebula::WeaponKind::Plasma, "Plazma", 0.0f, float(0.5 * k.height + 0.5), 0.0f);
            bolt.ammo = -1; bolt.interval = 1.4; bolt.range = 2400.0; bolt.projectileMass = 0.05; bolt.muzzleSpeed = 500.0; bolt.projectileLife = 8.0;
            bolt.gimbalDeg = 8.0; bolt.blastRadius = 8.0; bolt.blastEnergy = 1.1e5;
            Nebula::WeaponSpec rocket = Weapon(Nebula::WeaponKind::Swarm, "Roket", 0.0f, float(0.5 * k.height + 0.5), 0.0f);
            rocket.ammo = -1; rocket.interval = 11.0; rocket.range = 2400.0; rocket.projectileMass = 5.0; rocket.muzzleSpeed = 20.0; rocket.projectileLife = 25.0;
            rocket.thrust = 300.0; rocket.deltaV = 600.0; rocket.navigationGain = 3.5; rocket.closingSpeed = 130.0; rocket.salvo = 2; rocket.salvoDelay = 0.4;
            rocket.blastRadius = 10.0; rocket.blastEnergy = 1.3e5; rocket.gimbalDeg = 20.0;
            const std::string model = k.model;
            if (model == "akinci") c.weapons = { gun, rocket };
            else if (model == "bombardiman") c.weapons = { bolt };
            else if (model == "karistirici") { gun.interval = 0.6; c.weapons = { gun }; }
            else if (model == "kruvazor") { bolt.interval = 0.7; rocket.salvo = 4; c.weapons = { bolt, rocket }; }
            else { bolt.interval = 0.9; bolt.muzzleSpeed = 900.0; bolt.blastEnergy = 4.5e4; bolt.range = 1800.0; c.weapons = { bolt }; }
            e.combat = c;
        }
        CF::Update(scene, Epoch);
    }

    void BuildSolarSystemScene(Nebula::Scene& scene)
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
    }
}
