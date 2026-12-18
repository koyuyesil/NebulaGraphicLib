#include "MissionPresets.h"

#include "../Engine/Math/CelestialMath.h"
#include "../Engine/Physics/CelestialBodies.h"
#include "../Engine/Physics/CelestialFrame.h"
#include "../Engine/Physics/Ephemeris.h"
#include "../Runtime/Project/MissionPackage.h"
#include "../Runtime/Scene/SceneRuntime.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    namespace
    {
        using Body = Nebula::Ephemeris::Body;
        namespace CF = Nebula::CelestialFrame;
        constexpr double Day = 86400.0;
        constexpr double EarthEquatorialRadius = 6378137.0;   // WGS 84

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

        // Dünya merkezli, dönmeyen gök çerçevesi (ScenePresets::BuildEarthMoonTransfer ile aynı ortam ve Dünya yüzeyi):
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
                // Gece ışıkları ve bulutlar: ScenePresets.cpp (BuildEarthMoonTransfer) açıklamasıyla aynı.
                Nebula::Entity& surface = scene.Entities()[earthIndex + 1];
                Nebula::SurfaceMaterial& m = surface.meshRenderer->material;
                m.emissiveMap = "Assets/Earth/dunya_gece_8k.jpg";
                m.emissive[0] = m.emissive[1] = m.emissive[2] = 1.0f;
                constexpr double NightPeakRadiance = 2.0e-3, SolarConstant = 1361.0;
                m.emissiveStrength = float(NightPeakRadiance * env.sunIntensity / SolarConstant);
                // Kademeli görüntü (Assets/Earth/Paftalar/KAYNAK.txt): bulutsuz Blue Marble Nisan 2004 taban düzeyleri
                // (z0–z5) + Kennedy Uzay Merkezi çevresinde USGS NAIP ortofotoları (z7–z12, ~10 m/piksel). Bulutlar ayrı katman.
                m.imagery = "Assets/Earth/Paftalar";
                env.autoExposure = true;
                // Merkez ağırlıklı ölçüm + yüzdelik penceresi (PostProcessChain): kovalama kamerasının merkezindeki araç
                // ölçülür; uzayın sönük arka planı ve Güneş diski/alev gibi aşırı parlak uçlar ölçümü ele geçirmez.
                env.exposureCenterWeighted = true;
                env.exposureCenterSigma = 0.2f;
                env.exposureLowPercent = 0.6f;
                env.exposureHighPercent = 0.98f;
                if (Nebula::Entity& earth = scene.Entities()[earthIndex]; earth.atmosphere)
                    earth.atmosphere->cloudMap = "Assets/Earth/dunya_bulut_2k.png";
            }
            Nebula::CelestialBodies::AddSkyBodies(scene, Body::Earth, { Body::Moon });
            return f;
        }

        // Orion (NASA Orion Reference Guide; ScenePresets Orion'uyla aynı değerler): kuru 17,9 t, ESM yakıtı (TLI öncesi,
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
            s.translateThrust = 1960.0; s.maxTorque = 4000.0; s.maxRate = 0.05;
            s.rcsThruster = 220.0; s.rcsIsp = 270.0;
            orion.script = Nebula::ScriptComponent{ script, true };
            orion.marker = Nebula::MarkerComponent{};
            orion.marker->label = "Orion";
            orion.marker->color[0] = 1.0f; orion.marker->color[1] = 0.8f; orion.marker->color[2] = 0.4f;
            orion.orbitLine = Nebula::OrbitLineComponent{};
            orion.orbitLine->color[0] = 1.0f; orion.orbitLine->color[1] = 0.8f; orion.orbitLine->color[2] = 0.4f; orion.orbitLine->color[3] = 0.55f;
            const Nebula::Geometry::DVec3 at = orion.transform.position;

            // İtici alevleri (Engine/Vehicle/Thrusters): grup 1 ESM ana motoru, grup 0 RCS (ESM üzerinde dört dörtlü).
            // Parlaklık (ışıma, sahne birimi; güneşli beyaz yüzey ≈ sunIntensity·0,9/π ≈ 1,15): boşluktaki MMH–NTO egzozu
            // gün ışığında neredeyse görünmez, gölgede sönük bir parıltıdır. Temsili değerler: ana motor 0,08, RCS 0,03.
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
            {
                Nebula::Entity& esm = flame(1.0f, 0.6f, 0.25f, 0.08f);
                esm.thruster->mount[1] = -5.6f;
                esm.thruster->radius = 0.55f;
                esm.thruster->length = 5.0f;
                esm.thruster->minLength = 1.0f;
                esm.thruster->group = 1;
            }
            for (int k = 0; k < 4; ++k)
            {
                const double a = (45.0 + 90.0 * k) * 3.14159265358979323846 / 180.0;
                const float cx = float(2.15 * std::cos(a)), cz = float(2.15 * std::sin(a));
                const float tx = float(-std::sin(a)), tz = float(std::cos(a));
                const float dirs[4][3] = { { 0.0f, 1.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, { tx, 0.0f, tz }, { -tx, 0.0f, -tz } };
                for (const auto& d : dirs)
                {
                    Nebula::Entity& jet = flame(1.0f, 0.9f, 0.75f, 0.03f);
                    jet.thruster->mount[0] = cx + 0.2f * d[0];
                    jet.thruster->mount[1] = -2.6f + 0.2f * d[1];
                    jet.thruster->mount[2] = cz + 0.2f * d[2];
                    for (int i = 0; i < 3; ++i) jet.thruster->direction[i] = d[i];
                    jet.thruster->radius = 0.07f;
                    jet.thruster->length = 0.9f;
                    jet.thruster->minLength = 0.25f;
                }
            }
        }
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
        const Nebula::Orbital::NBodyPropagator p(Body::Earth, { Body::Moon, Body::Sun });
        out.solution = Nebula::Orbital::SolveFreeReturn(p, out.target);
        const double mu = Nebula::Ephemeris::Info(Body::Earth).gm;
        const double rp = out.target.perigeeRadius, ra = EarthEquatorialRadius + 70000e3;
        out.heoPerigeeSpeed = std::sqrt(mu * (2.0 / rp - 2.0 / (rp + ra)));
        out.ok = out.solution.ok;
        return out;
    }

    namespace
    {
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
        //  - Denetim torku: itki yönlendirme (TVC) gövdeye saf tork olarak (YAKLAŞIK YÖNTEM: yanal itki bileşeni ihmal):
        //    SRB ±5° × 12 MN × ~40 m ≈ 4·10⁷ N·m her biri, RS-25'ler ≈ 5·10⁷ N·m.
        void BuildArtemisLaunch(Nebula::Scene& scene, double epoch)
        {
            constexpr double PadLatitude = 28.6272, PadLongitude = -80.6208;   // LC-39B
            // Sahne çerçevesi yönü jeosentrik enlemle verilir (yüzey haritaları ve paftalar birim yönden okunur): jeodezik
            // 28,6272° → jeosentrik ≈ 28,4529° (tan ψ = (b/a)² tan φ). Jeodezik değeri yön sanmak rampayı ~21 km kuzeye koyar.
            constexpr double WgsA = 6378137.0, WgsB = 6356752.314245, Rad = 3.14159265358979323846 / 180.0;
            const double padGeocentric = std::atan(WgsB * WgsB / (WgsA * WgsA) * std::tan(PadLatitude * Rad)) / Rad;
            const EarthFrame f = BuildEarthFrame(scene, epoch, true, padGeocentric, PadLongitude);
            scene.environment.fixedTimeStep = 1.0 / 120.0;
            // Rampa: WGS 84 elipsoidinin jeosentrik enlemdeki yarıçapı (+15 m rampa yüksekliği).
            constexpr double A = 6378137.0, B = 6356752.3, D = 3.14159265358979323846 / 180.0;
            const double gc = std::atan(B * B / (A * A) * std::tan(PadLatitude * D));
            const double s = std::sin(gc), c = std::cos(gc);
            const double ground = f.center.y + A * B / std::sqrt(B * B * c * c + A * A * s * s) + 15.0;

            // Yığın yükseklikleri (zeminden): çekirdek 0–64,6; ICPS 64,6–78,3; Orion (SM) 78,3–82,3; LAS 82,3–98,1 m.
            constexpr double OrionCenter = 80.3;
            // Görünüm: NASA SLS Block 1 baskı modeli (CSA "3D printing – model of the SLS rocket", Credit: NASA), parçalara
            // bölünüp metreye ölçeklenmiş (Assets/Models/Araclar/SLS/KAYNAK.txt). Her parçanın kökeni varlığın merkezidir.
            Nebula::Entity& orion = MeshEntity(scene, "Orion", "model:Assets/Models/Araclar/SLS/SLS_Orion.glb", 1.0);
            orion.transform.position = Nebula::Geometry::DVec3{ 0.0, ground + OrionCenter, 0.0 };
            orion.rigidBody = Nebula::RigidBodyComponent{};
            orion.rigidBody->useGravity = false;
            orion.rigidBody->mutualGravity = true;
            orion.vehicle = Nebula::VehicleComponent{};
            Nebula::VehicleSpec& v = orion.vehicle->spec;
            v.dryMass = 17900.0; v.fuel = 8600.0; v.thrust = 26700.0; v.isp = 316.0;
            v.radius = 4.2; v.height = 4.0;
            v.translateThrust = 1960.0; v.maxTorque = 4000.0; v.maxRate = 0.03;
            v.rcsThruster = 220.0; v.rcsIsp = 270.0;
            v.dragArea = 0.5 * 77.0;
            orion.script = Nebula::ScriptComponent{ "ArtemisLaunch", true };
            orion.marker = Nebula::MarkerComponent{};
            orion.marker->label = "Artemis II";
            orion.marker->color[0] = 1.0f; orion.marker->color[1] = 0.8f; orion.marker->color[2] = 0.4f;
            // Referans bir sonraki CreateEntity'ye dek geçerli: sonrasında kimlikle erişilir.
            const Nebula::EntityId orionId = orion.id;
            auto vehicleSpec = [&]() -> Nebula::VehicleComponent& { return *scene.Find(orionId)->vehicle; };

            auto part = [&](const char* name, const char* mesh, double radius, double halfHeight, double centerHeight, double sideX,
                            float r, float g, float b) -> Nebula::Entity& {
                Nebula::Entity& e = MeshEntity(scene, name, mesh, 1.0);
                e.transform.position = Nebula::Geometry::DVec3{ sideX, ground + centerHeight, 0.0 };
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
            model("Kaçış kulesi", "model:Assets/Models/Araclar/SLS/SLS_LAS.glb", 90.2, 0.0);
            model("Çekirdek kat", "model:Assets/Models/Araclar/SLS/SLS_cekirdek.glb", 32.3, 0.0);
            model("ICPS", "model:Assets/Models/Araclar/SLS/SLS_ICPS.glb", 71.45, 0.0);
            stage("SRB sol", 98000.0, 631000.0, srbVac, 269.0, 27.0, 0.0, srbSea, true, true, -SrbSide, 4.0e7);
            stage("SRB sağ", 98000.0, 631000.0, srbVac, 269.0, 27.0, 0.0, srbSea, true, false, SrbSide, 4.0e7);
            for (Nebula::StageSpec& st : vehicleSpec().spec.stages) if (st.entity.rfind("SRB", 0) == 0) st.thrustEnd = srbEnd;
            stage("Kaçış kulesi", 7500.0, 0.0, 0.0, 0.0, 90.2, 15.8, 0.0, true, false, 0.0, 0.0);
            stage("Çekirdek kat", 85000.0, 979000.0, 4 * 2279000.0, 452.3, 32.3, 64.6, 4 * 1859000.0, false, false, 0.0, 5.0e7);
            stage("ICPS", 3490.0, 28600.0, 110100.0, 465.5, 71.45, 13.7, 0.0, false, false, 0.0, 0.0);
            flame("SRB sol", -28.0, 1.9f, 60.0f);
            flame("SRB sağ", -28.0, 1.9f, 60.0f);
            flame("Çekirdek kat", -33.0, 3.4f, 45.0f);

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
            scene.name = "Artemis II · Kalkış ve kademe ayrılmaları";
            CF::Update(scene, epoch);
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
        const Nebula::Orbital::NBodyPropagator p(Body::Earth, { Body::Moon, Body::Sun });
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

    void BuildArtemisScene(Nebula::Scene& scene, ArtemisSection section)
    {
        if (section == ArtemisSection::Return)
        {
            const ArtemisReturnState ret = SolveArtemisReturn();
            if (!ret.ok) return;
            scene.name = "Artemis II · Dönüş ve servis modülü ayrılması";
            const EarthFrame f = BuildEarthFrame(scene, ret.jdStart);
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
                cm.marker->label = "Orion";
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
            BuildArtemisLaunch(scene, liftoff->jd);
            return;
        }
        if (section == ArtemisSection::Orbit)
        {
            const ArtemisInsertion ins = SimulateArtemisLaunch();
            if (!ins.ok) return;
            scene.name = "Artemis II · Yörünge ve sistem kontrolleri";
            const EarthFrame f = BuildEarthFrame(scene, ins.jd);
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
                e.thruster->mount[1] = -7.2f;
                e.thruster->radius = 0.9f;
                e.thruster->length = 9.0f;
                e.thruster->minLength = 3.0f;
                e.thruster->group = 1;
            }
            Nebula::VehicleComponent& v = *scene.Find(orionId)->vehicle;
            // ICPS: RL10B-2 110,1 kN, Isp 465,5 s, kuru 3,49 t (yaklaşık); denetim torku RCS + RL10 yönlendirmesi ≈ 5·10⁴ N·m.
            Nebula::StageSpec st;
            st.entity = "ICPS"; st.dryMass = 3490.0; st.fuel = ins.icpsFuel; st.thrust = 110100.0; st.isp = 465.5;
            st.offset = IcpsOffset; st.length = 13.7; st.controlTorque = 5.0e4;
            v.spec.stages.push_back(st);
            Nebula::ManeuverProgram m;
            m.burns.push_back({ true, ArtemisHeoPerigee });    // yerötede: yerberiyi 185 km'ye
            m.burns.push_back({ false, ArtemisHeoApogee });    // yerberide: yeröteyi 70 000 km'ye
            m.separateAtEnd = true;
            m.separationDelay = 300.0;                         // tasarım değeri (Orion–ICPS ayrılma anı kaynakta yok)
            v.maneuvers = m;
            CF::Update(scene, ins.jd);
            return;
        }
        const ArtemisTrajectory traj = SolveArtemisTrajectory();
        if (!traj.ok) return;
        const Nebula::Orbital::NBodyPropagator p(Body::Earth, { Body::Moon, Body::Sun });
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
        AddOrion(scene, f, start.r, start.v, script, fuel);
        CF::Update(scene, epoch);
    }
}
