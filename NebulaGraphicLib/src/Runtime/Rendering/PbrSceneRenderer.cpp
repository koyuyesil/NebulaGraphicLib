#include "PbrSceneRenderer.h"
#include "IncidentMeter.h"

#include "../../Engine/Effects/RocketPlume.h"

#include <chrono>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace NebulaApp
{
    namespace
    {
        std::filesystem::path Utf8Path(const std::string& s)
        {
            return std::filesystem::u8path(s);
        }
    }

    void PbrSceneRenderer::Initialize(Nebula::Renderer& renderer)
    {
        m_renderer = &renderer;
        m_pbr.Initialize(renderer);
        m_planets.Initialize(renderer);
        m_rocks.Initialize(renderer);
        m_textures = std::make_unique<Nebula::Pbr::TextureLibrary>(renderer);
        if (m_root.empty()) m_root = std::filesystem::current_path();
    }

    void PbrSceneRenderer::Shutdown()
    {
        m_pbr.Shutdown();
        m_planets.Shutdown();
        m_rocks.Shutdown();
        m_textures.reset();
    }

    std::string PbrSceneRenderer::ResolvePath(const std::string& path) const
    {
        if (path.empty() || path.rfind("builtin:", 0) == 0 || path.rfind("display:", 0) == 0) return path;
        const std::filesystem::path p = Utf8Path(path);
        if (p.is_absolute()) return path;
        return (m_root / p).lexically_normal().u8string();
    }

    Nebula::Pbr::LightingSettings PbrSceneRenderer::LightingFrom(const Nebula::SceneEnvironment& env)
    {
        Nebula::Pbr::LightingSettings l;
        l.sunAzimuthDeg = env.sunAzimuthDeg;
        l.sunElevationDeg = env.sunElevationDeg;
        l.moonAzimuthDeg = env.moonAzimuthDeg;
        l.moonElevationDeg = env.moonElevationDeg;
        l.moonRatio = env.moonIlluminanceRatio;
        std::memcpy(l.sunColor, env.sunColor, sizeof(l.sunColor));
        l.sunIntensity = env.sunIntensity;
        // Güneş merkezli gök çerçevesi: Güneş sahnede nokta ışıktır (LightComponent, ters kare); yönlü ışık kapanır.
        if (env.celestialFrame && env.frameBody == 0) l.sunIntensity = 0.0f;
        std::memcpy(l.skyColor, env.skyColor, sizeof(l.skyColor));
        std::memcpy(l.groundColor, env.groundColor, sizeof(l.groundColor));
        l.ambientIntensity = env.ambientIntensity;
        l.shadows = env.shadows;
        l.shadowMapSize = env.shadowMapSize;
        l.shadowDistance = env.shadowDistance;
        l.fogDensity = env.fogDensity;
        std::memcpy(l.fogColor, env.fogColor, sizeof(l.fogColor));
        return l;
    }

    Nebula::Pbr::MaterialParams PbrSceneRenderer::ToParams(const Nebula::SurfaceMaterial& m, bool hasUVs)
    {
        using namespace Nebula::Pbr;
        MaterialParams p;
        for (int k = 0; k < 3; ++k) p.baseColor[k] = SrgbToLinear(m.baseColor[k]);
        p.baseColor[3] = m.baseColor[3];
        for (int k = 0; k < 3; ++k) p.emissive[k] = SrgbToLinear(m.emissive[k]) * m.emissiveStrength;
        p.metallic = m.metallic;
        p.roughness = m.roughness;
        p.occlusionStrength = m.occlusionStrength;
        p.normalScale = m.normalScale;
        p.uvScale = m.uvScale;
        p.alphaCutoff = m.alphaCutoff;
        p.triplanar = !hasUVs;
        p.blend = m.blend;
        p.detailTile = m.detailTile;
        p.detailStrength = m.detailStrength;
        if (m_textures)
        {
            p.textures[BaseColorSlot] = m_textures->Get(ResolvePath(m.baseColorMap), true);
            p.textures[MetalRoughSlot] = m_textures->Get(ResolvePath(m.metallicRoughnessMap), false);
            p.textures[NormalSlot] = m_textures->Get(ResolvePath(m.normalMap), false);
            p.textures[OcclusionSlot] = m_textures->Get(ResolvePath(m.occlusionMap), false);
            p.textures[EmissiveSlot] = m_textures->Get(ResolvePath(m.emissiveMap), true);
            p.detail = m_textures->Get(ResolvePath(m.detailMap), false);
        }
        return p;
    }

    namespace
    {
        // Görüş derinliği (kameranın bakış ekseni boyunca, z_görüş = −z): izdüşümün yakın/uzak düzlemleri bu derinlikte
        // kırpar. Kesit seçimi Öklid uzaklığıyla değil bununla yapılmalı: ekran kenarındaki bir noktanın derinliği
        // uzaklığından küçüktür; uzaklıkla seçilen bir öğe hiçbir kesitte çizilmeyebilir (kesit sınırında boşluk).
        float ViewDepth(const Mat4& view, const Vec3& p)
        {
            return -(view.m[2] * p.x + view.m[6] * p.y + view.m[10] * p.z + view.m[14]);
        }
    }

    const char* PbrSceneRenderer::ProfileLabel(const char* kind, const std::string& name)
    {
        if (!m_renderer || !m_renderer->IsGpuProfiling()) return nullptr;
        const size_t slash = name.find_last_of("/\\");
        return m_profileLabels.insert(std::string(kind) + "/" + (slash == std::string::npos ? name : name.substr(slash + 1))).first->c_str();
    }

    void PbrSceneRenderer::AddFarSlices(const FrameContext& frame, double farthest)
    {
        // Ana kesitin ötesi, uzak/yakın oranı SliceRatio olan kesitlerle kaplanır (Cozzi & Ring §6.4). Komşu kesitler
        // SliceOverlap kadar örtüşür (yakın kesit sonra çizildiği için örtüşmede o kazanır). Ölçüm (2026-12-13, 3,7 km'den
        // iniş, 30 kare): %0,1 örtüşmede kesit sınırı boyunca gök görünen tek piksellik delikler kaldı (316), %2'de 4.
        if (frame.orthographic || frame.farPlane <= 0.0f || farthest <= frame.farPlane) return;
        constexpr double SliceRatio = 1000.0;
        constexpr double SliceOverlap = 0.98;
        std::vector<Nebula::Pbr::FrustumSlice> slices;
        double nearPlane = frame.farPlane * SliceOverlap;
        while (nearPlane < farthest && slices.size() < 16)
        {
            const double farPlane = nearPlane * SliceRatio;
            Nebula::Pbr::FrustumSlice s;
            const Mat4 vp = Mat4::Perspective(frame.fovYRadians, frame.aspect, float(nearPlane), float(farPlane)) * frame.view;
            std::memcpy(s.viewProjection, vp.m, sizeof(s.viewProjection));
            s.nearPlane = float(nearPlane);
            s.farPlane = float(farPlane);
            slices.push_back(s);
            nearPlane = farPlane * SliceOverlap;
        }
        m_pbr.SetFarSlices(std::move(slices));
    }

    void PbrSceneRenderer::BeginWarmUp(const Nebula::Scene& scene, PrimitiveCache& primitives)
    {
        m_warm.clear();
        m_warmNext = 0;
        auto addTextures = [&](const Nebula::SurfaceMaterial& m) {
            if (!m_textures) return;
            // Her doku ayrı iş (büyük dokular tek başına onlarca–yüzlerce ms sürer). TextureLibrary::Get önbellekler.
            const std::pair<const std::string*, bool> maps[] = { { &m.baseColorMap, true }, { &m.metallicRoughnessMap, false },
                { &m.normalMap, false }, { &m.occlusionMap, false }, { &m.emissiveMap, true }, { &m.detailMap, false } };
            for (const auto& [path, srgb] : maps)
                if (!path->empty())
                {
                    const std::string resolved = ResolvePath(*path);
                    const bool isSrgb = srgb;
                    m_warm.push_back([this, resolved, isSrgb] { m_textures->Get(resolved, isSrgb); });
                }
        };
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (m_textures && e.active && e.atmosphere && !e.atmosphere->cloudMap.empty())
            {
                const std::string resolved = ResolvePath(e.atmosphere->cloudMap);
                m_warm.push_back([this, resolved] { m_textures->Get(resolved, false, true); });
            }
            // Etkin olmayan varlıklar da ısıtılır: düşman ve enkaz şablonları oyun sırasında çoğaltılır; ilk çizimde yüklenen model
            // ve dokular kareyi durdururdu.
            if (!e.meshRenderer || !e.meshRenderer->visible) continue;
            const Nebula::MeshRendererComponent& mr = *e.meshRenderer;
            if (PlanetRenderer::IsPlanetMesh(mr.mesh))
            {
                addTextures(mr.material);
                if (e.rockField)
                    for (const std::string& mesh : e.rockField->meshes)
                        for (int lod = 0; lod < 3; ++lod)
                            if (const int rock = primitives.Find(RockFieldRenderer::LodName(mesh, lod)); rock >= 0)
                                m_warm.push_back([&primitives, rock] { primitives.GetLit(static_cast<size_t>(rock)); });
                continue;
            }
            const int index = primitives.Find(mr.mesh);
            if (index < 0) continue;
            const size_t i = static_cast<size_t>(index);
            m_warm.push_back([&primitives, i] { primitives.GetLit(i); });
            addTextures(mr.material);
            if (mr.useModelMaterials)
                for (const Nebula::SurfaceMaterial& m : primitives.Materials(i)) addTextures(m);
        }
    }

    bool PbrSceneRenderer::WarmUp(double budgetSeconds)
    {
        const auto start = std::chrono::steady_clock::now();
        while (m_warmNext < m_warm.size())
        {
            m_warm[m_warmNext++]();
            if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() >= budgetSeconds) break;
        }
        return m_warmNext >= m_warm.size();
    }

    void PbrSceneRenderer::Prepare(const Nebula::Scene& scene, PrimitiveCache& primitives, const FrameContext& frame, const Vec3& focus)
    {
        Nebula::Pbr::FrameInput input;
        std::memcpy(input.viewProjection, frame.viewProjection.m, sizeof(input.viewProjection));
        input.cameraPosition[0] = frame.cameraPosition.x;
        input.cameraPosition[1] = frame.cameraPosition.y;
        input.cameraPosition[2] = frame.cameraPosition.z;
        input.focus[0] = focus.x; input.focus[1] = focus.y; input.focus[2] = focus.z;
        input.origin[0] = frame.origin.x; input.origin[1] = frame.origin.y; input.origin[2] = frame.origin.z;
        input.time = frame.time;
        input.lighting = LightingFrom(scene.environment);
        input.exposure = m_exposure;
        input.particles = &scene.particles;
        input.energyEffects = &scene.energyEffects;
        input.luminanceScale = scene.environment.LuminanceScale();
        // Egzoz jetleri: itici varlığının koni dönüşümünden (Thrusters::Update) çıkış ve eksen; gaz dinamiği dış basınçtan.
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.thruster || !e.thruster->plume.enabled || e.thruster->level <= 0.01f) continue;
            const Nebula::ThrusterComponent& t = *e.thruster;
            const Nebula::ThrusterComponent::Plume& pl = t.plume;
            double R[9];
            Nebula::RotationMatrix(e.transform, R);
            const double ax[3] = { R[1], R[4], R[7] };   // gövde +Y (egzoz yönü) dünyada
            const double half = e.transform.scale.y;     // koni yarı boyu
            Nebula::Pbr::PlumeInstance p;
            for (int k = 0; k < 3; ++k) p.axis[k] = float(ax[k]);
            p.exit[0] = float(e.transform.position.x - ax[0] * half - frame.origin.x);
            p.exit[1] = float(e.transform.position.y - ax[1] * half - frame.origin.y);
            p.exit[2] = float(e.transform.position.z - ax[2] * half - frame.origin.z);
            Nebula::RocketPlume::Nozzle n;
            n.chamberPressure = double(pl.chamberPressure) * std::max(t.level, 0.05f);   // kısma: p₀ itkiyle orantılı
            n.areaRatio = pl.areaRatio; n.gamma = pl.gamma; n.exitRadius = t.radius;
            const Nebula::RocketPlume::JetShape js = Nebula::RocketPlume::Compute(n, t.ambientPressure);
            p.exitRadius = t.radius;
            p.jetRadius = float(js.jetRadius);
            p.cellSpacing = float(js.cellSpacing);
            p.coreLength = float(2.0 * half);
            // Mach diskleri yoğun havada parlar: ışıma dış basınçla ölçeklenir (YAKLAŞIK YÖNTEM).
            p.diamonds = pl.diamonds * std::clamp(t.ambientPressure / 101325.0f, 0.0f, 1.0f);
            p.opticalDepth = pl.opticalDepth;
            // Işıklılık (cd/m²) → sahne birimi; eksen kirişi L = S (1 − e^{−τ}).
            const float scale = 1.0f / scene.environment.LuminanceScale();
            const float tau = std::max(pl.opticalDepth, 1e-4f);
            const float lum = pl.luminance * t.level * scale;
            const float sourceGain = lum / (1.0f - std::exp(-tau));
            const float emission = lum / (t.radius * 1.2533141f);   // eksen kirişinde birim elmas çarpanı başına
            for (int k = 0; k < 3; ++k)
            {
                p.source[k] = pl.color[k] * sourceGain;
                p.diamondEmission[k] = pl.diamondColor[k] * emission;
            }
            input.plumes.push_back(p);
        }
        input.viewportHeight = frame.viewportHeight;
        input.viewportWidth = std::max(1.0f, std::round(frame.viewportHeight * frame.aspect));
        input.cloudMode = m_cloudMode;
        input.orthographic = frame.orthographic;

        // Atmosfer (AtmosphereComponent): kameraya en yakın atmosferli cisim; kutup cismin +Y ekseni.
        {
            const DVec3 eye = frame.origin + DVec3{ frame.cameraPosition.x, frame.cameraPosition.y, frame.cameraPosition.z };
            double best = HUGE_VAL;
            for (const Nebula::Entity& e : scene.Entities())
            {
                if (!e.active || !e.atmosphere) continue;
                const Nebula::AtmosphereComponent& a = *e.atmosphere;
                const DVec3 rel = e.transform.position - eye;
                const double d = std::sqrt(rel.x * rel.x + rel.y * rel.y + rel.z * rel.z) - a.equatorialRadius;
                if (d >= best) continue;
                best = d;
                Nebula::Pbr::AtmosphereSettings& s = input.atmosphere;
                s.enabled = true;
                s.center[0] = e.transform.position.x; s.center[1] = e.transform.position.y; s.center[2] = e.transform.position.z;
                double R[9];
                Nebula::RotationMatrix(e.transform, R);
                for (int k = 0; k < 3; ++k) s.pole[k] = float(R[k * 3 + 1]);
                s.equatorialRadius = a.equatorialRadius;
                s.polarRadius = a.polarRadius;
                s.height = a.height;
                for (int k = 0; k < 3; ++k) s.rayleigh[k] = a.rayleigh[k];
                s.rayleighHeight = a.rayleighHeight;
                s.mieScattering = a.mieScattering;
                s.mieExtinction = a.mieExtinction;
                s.mieHeight = a.mieHeight;
                s.mieG = a.mieG;
                // Bulut haritası gövde çerçevesinde (yüzey renk haritasıyla aynı: PlanetRenderer boylam/enlemi).
                // Dünya yönü → gövde: reliefFrame · Rᵀ (R: model → dünya, reliefFrame: model → gövde).
                s.clouds = m_textures && !a.cloudMap.empty() ? m_textures->Get(ResolvePath(a.cloudMap), false, true) : nullptr;
                s.cloudAltitude = a.cloudAltitude;
                s.cloudAlbedo = a.cloudAlbedo;
                static const double Identity[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
                const double* rf = e.collider ? e.collider->reliefFrame : Identity;
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                        s.bodyFrame[i * 3 + j] = float(rf[i * 3 + 0] * R[j * 3 + 0] + rf[i * 3 + 1] * R[j * 3 + 1] + rf[i * 3 + 2] * R[j * 3 + 2]);
            }
        }

        // Nokta ışıklar: kameraya en yakın 8 tanesi (shader sınırı).
        struct Candidate { float distance2; Nebula::Pbr::PointLight light; };
        std::vector<Candidate> lights;
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.light || !e.light->enabled || !e.light->lit || e.light->intensity <= 0.0f) continue;
            Nebula::Pbr::PointLight l;
            const Vec3 rel = ToFloat(e.transform.position - frame.origin);   // çizim uzayı
            l.position[0] = rel.x; l.position[1] = rel.y; l.position[2] = rel.z;
            for (int k = 0; k < 3; ++k) l.color[k] = Nebula::Pbr::SrgbToLinear(e.light->color[k]);
            l.intensity = e.light->intensity;
            if (e.light->cyclePeriod > 0.0f) l.intensity *= float(LampDimming(scene, e.transform.position));   // kabin LED'i
            l.range = e.light->range;
            lights.push_back({ rel.x * rel.x + rel.y * rel.y + rel.z * rel.z, l });
        }
        // Gezegenden yansıyan ışık: Lambert diski, alttaki noktanın Güneş yüksekliğiyle E = A E_güneş (R / r)² cos β. YAKLAŞIK: disk
        // yerine cisim merkezi yönünde tek uzak nokta ışık (I = E d², d = 2000 km). Atmosferli cisimde ortam yoklaması
        // (EnvironmentProbe) aynı ışığı zaten taşır; iki kez sayılmasın.
        if (!input.atmosphere.enabled && scene.environment.planetshine > 0.0f && scene.environment.celestialFrame)
            for (const Nebula::Entity& e : scene.Entities())
            {
                if (!e.active || !e.marker || !e.celestial || e.celestial->body != scene.environment.frameBody || e.marker->bodyRadius <= 0.0) continue;
                const double d[3] = { e.transform.position.x - frame.origin.x, e.transform.position.y - frame.origin.y, e.transform.position.z - frame.origin.z };
                const double r = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                if (r < 1.0) break;
                const double az = scene.environment.sunAzimuthDeg * 0.017453292519943295, el = scene.environment.sunElevationDeg * 0.017453292519943295;
                const double cosBeta = -(d[0] * std::cos(el) * std::sin(az) + d[1] * std::sin(el) + d[2] * std::cos(el) * std::cos(az)) / r;
                if (cosBeta <= 0.0) break;
                const double ratio = std::min(1.0, e.marker->bodyRadius / r), far2 = 2.0e6;
                Nebula::Pbr::PointLight l;
                for (int k = 0; k < 3; ++k) l.position[k] = float(d[k] / r * far2);
                l.color[0] = 0.80f; l.color[1] = 0.92f; l.color[2] = 1.0f;
                l.intensity = float(scene.environment.planetshine * scene.environment.sunIntensity * cosBeta * ratio * ratio * far2 * far2);
                l.range = 1.0e9f;
                lights.push_back({ 0.0f, l });
                break;
            }
        // Patlama toplarının ışığı: ışıklılığı L olan kürenin ışık şiddeti I = L π r² (Lambert küre), yaşla söner.
        {
            const double now = scene.energyEffects.Now();
            for (const Nebula::EnergyEffect& fx : scene.energyEffects.Items())
            {
                if (fx.kind != Nebula::EnergyEffectKind::Fireball || now < fx.birth || now - fx.birth > fx.life) continue;
                const float age = float((now - fx.birth) / std::max(fx.life, 1e-3f)), r = fx.radius0 + (fx.radius1 - fx.radius0) * age;
                Nebula::Pbr::PointLight l;
                const double p[3] = { fx.position[0] + fx.velocity[0] * (now - fx.birth) - frame.origin.x,
                    fx.position[1] + fx.velocity[1] * (now - fx.birth) - frame.origin.y, fx.position[2] + fx.velocity[2] * (now - fx.birth) - frame.origin.z };
                for (int k = 0; k < 3; ++k) { l.position[k] = float(p[k]); l.color[k] = fx.color[k]; }
                l.intensity = fx.luminance / scene.environment.LuminanceScale() * 3.14159265f * r * r * (1.0f - age) * (1.0f - age);
                l.range = 40.0f * std::max(fx.radius1, 1.0f);
                lights.push_back({ float(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]), l });
            }
        }
        std::sort(lights.begin(), lights.end(), [](const Candidate& a, const Candidate& b) { return a.distance2 < b.distance2; });
        for (size_t i = 0; i < lights.size() && i < 8; ++i) input.pointLights.push_back(lights[i].light);
        m_pointLights = input.pointLights.size();

        // Yıldızlar (StarField.h): katalog içerik köküne göreli; yalnız dönme içeren görüş (sonsuz uzaklık).
        const Nebula::SceneEnvironment& env = scene.environment;
        if (env.stars && !frame.orthographic && !env.starCatalog.empty())
        {
            Nebula::Pbr::StarSettings& s = input.stars;
            s.enabled = true;
            s.catalogPath = ResolvePath(env.starCatalog);
            s.exposureEV = env.starExposureEV;
            s.poleRaDeg = env.starPoleRaDeg;
            s.poleDecDeg = env.starPoleDecDeg;
            s.latitudeDeg = env.starLatitudeDeg;
            s.localAngleDeg = env.starLocalAngleDeg;
            s.epochJd = env.celestialFrame ? env.epochJd : 2451545.0;
            s.viewportHeight = frame.viewportHeight;
            s.viewportWidth = frame.viewportHeight * frame.aspect;
            if (!env.starBackground.empty())
            {
                s.backgroundPath = ResolvePath(env.starBackground);
                s.backgroundNcpMag = env.starBackgroundNcpMag;
            }
            // Güneş ışınımının ışıklılığı (Rec. 709 / sRGB katsayıları).
            const float r = Nebula::Pbr::SrgbToLinear(env.sunColor[0]), g = Nebula::Pbr::SrgbToLinear(env.sunColor[1]), b = Nebula::Pbr::SrgbToLinear(env.sunColor[2]);
            s.sunIrradiance = (0.2126f * r + 0.7152f * g + 0.0722f * b) * env.sunIntensity;
            const float pixel = 2.0f * std::tan(frame.fovYRadians * 0.5f) / frame.viewportHeight;
            s.pixelSolidAngle = pixel * pixel;
            Mat4 rotation = frame.view;
            rotation.m[12] = rotation.m[13] = rotation.m[14] = 0.0f;
            const Mat4 vp = Mat4::Perspective(frame.fovYRadians, frame.aspect, 0.01f, 10.0f) * rotation;
            std::memcpy(s.viewProjection, vp.m, sizeof(s.viewProjection));
        }

        m_pbr.Begin(input);
        // Uzak kesitler: ana izdüşümün uzak düzleminin ötesine uzanan nesneler (arazi, gök cisimleri).
        double farthest = 0.0;
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.meshRenderer || !e.meshRenderer->visible || !Nebula::LampLit(e)) continue;
            if (PlanetRenderer::IsPlanetMesh(e.meshRenderer->mesh))
            {
                // Bütün küre yüzeyi (PlanetRenderer.h): görünen öbekler ayrı çizim öğeleri olur.
                const std::string source = PlanetRenderer::SourceOf(e.meshRenderer->mesh);
                const Nebula::Entity* body = nullptr;
                for (const Nebula::Entity& other : scene.Entities())
                    if (other.name == source && other.collider && other.collider->IsTerrain()) { body = &other; break; }
                if (!body) continue;
                m_chunks.clear();
                const std::string imagery = e.meshRenderer->material.imagery.empty() ? std::string() : ResolvePath(e.meshRenderer->material.imagery);
                const std::string night = e.meshRenderer->material.nightImagery.empty() ? std::string()
                    : ResolvePath(e.meshRenderer->material.nightImagery);
                m_planets.Select(e.meshRenderer->mesh, *body, frame, m_chunks, imagery, night);
                const Nebula::MeshRendererComponent& mr = *e.meshRenderer;
                Nebula::Pbr::DrawItem item;
                item.material = ToParams(mr.material, true);
                item.castShadows = mr.castShadows;
                item.receiveShadows = mr.receiveShadows;
                item.doubleSided = false;
                // Gölgelenme öbeğin kendi nesne uzayı normal haritasıyla (PlanetRenderer.h); malzemenin normal dokusu yerine.
                item.material.lodChunk = true;
                item.profileLabel = ProfileLabel("arazi", source);
                for (const PlanetRenderer::Chunk& c : m_chunks)
                {
                    const Vec3 t = ToFloat(c.center - frame.origin);
                    item.mesh = c.mesh;
                    item.material.textures[Nebula::Pbr::NormalSlot] = c.normalMap;
                    item.morph = float(c.morph);
                    item.parentNormalMap = c.parentNormalMap;
                    item.chunkColor = c.colorMap;
                    item.parentChunkColor = c.parentColorMap;
                    item.chunkNight = c.nightInAlpha;
                    item.parentQuadrant[0] = float(c.quadrant & 1);
                    item.parentQuadrant[1] = float(c.quadrant >> 1);
                    {
                        const double at[3] = { c.local.x, c.local.y, c.local.z };
                        for (int k = 0; k < 3; ++k) 
                            Nebula::Pbr::SplitDetailOrigin(at[k], std::max(item.material.detailTile, 1e-3f), item.detailOrigin[k], item.detailBlock[k]);
                    }
                    // Model: öteleme × cismin dönüşü (c.rotation satır düzeninde gövde → dünya)
                    Mat4 model = Mat4::Translation(t);
                    for (int row = 0; row < 3; ++row)
                        for (int col = 0; col < 3; ++col) model.At(row, col) = float(c.rotation[row * 3 + col]);
                    std::memcpy(item.model, model.m, sizeof(item.model));
                    item.boundsCenter[0] = t.x; item.boundsCenter[1] = t.y; item.boundsCenter[2] = t.z;
                    item.boundsRadius = float(c.radius);
                    item.distance = ViewDepth(frame.view, t);
                    item.distant = !frame.orthographic && frame.farPlane > 0.0f && item.distance - item.boundsRadius > frame.farPlane;
                    farthest = std::max(farthest, double(item.distance) + item.boundsRadius);
                    m_pbr.Add(item);
                }
                if (e.rockField)
                {
                    m_rockBatches.clear();
                    float reach = 0.0f;
                    m_rocks.Select(e.name, *e.rockField, *body, frame, m_rockBatches, reach);
                    for (const RockFieldRenderer::Batch& batch : m_rockBatches)
                    {
                        // Uzak düzey modeli yoksa bir öncekine düşülür.
                        int index = primitives.Find(batch.mesh);
                        if (index < 0)
                            if (const size_t at = batch.mesh.rfind("_lod"); at != std::string::npos && at + 5 <= batch.mesh.size())
                                index = primitives.Find(batch.mesh.substr(0, at) + batch.mesh.substr(at + 5));
                        if (index < 0) continue;
                        const PrimitiveEntry& entry = primitives.GetLit(static_cast<size_t>(index));
                        if (!entry.lit) continue;
                        const std::vector<Nebula::SurfaceMaterial>& materials = primitives.Materials(static_cast<size_t>(index));
                        Nebula::Pbr::DrawItem rocks;
                        rocks.mesh = entry.lit;
                        rocks.profileLabel = ProfileLabel("kaya", source);
                        rocks.material = ToParams(materials.empty() ? mr.material : materials.front(), entry.litHasUVs);
                        rocks.material.detail = item.material.detail;   // aynı toz, kaya boyuna uygun ince ölçekte
                        rocks.material.detailTile = item.material.detailTile * 0.2f;
                        rocks.material.detailStrength = item.material.detailStrength;
                        rocks.castShadows = mr.castShadows;
                        rocks.receiveShadows = mr.receiveShadows;
                        rocks.boundsCenter[0] = frame.cameraPosition.x; rocks.boundsCenter[1] = frame.cameraPosition.y; rocks.boundsCenter[2] = frame.cameraPosition.z;
                        rocks.boundsRadius = reach;
                        rocks.firstInstance = batch.first;
                        rocks.instanceCount = batch.count;
                        farthest = std::max(farthest, double(reach));
                        m_rockItems.push_back(std::move(rocks));   // tampon büyüyebilir: seçimler bitince bağlanır
                    }
                }
                continue;
            }
            const int index = primitives.Find(e.meshRenderer->mesh);
            if (index < 0) continue;
            const PrimitiveEntry& entry = primitives.GetLit(static_cast<size_t>(index));
            if (!entry.lit) continue; // nokta bulutu: PBR yüzeyi yok
            const Nebula::MeshRendererComponent& mr = *e.meshRenderer;

            Nebula::Pbr::DrawItem item;
            item.mesh = entry.lit;
            item.profileLabel = ProfileLabel("model", e.meshRenderer->mesh);
            const Mat4 model = TransformMatrix(e.transform, frame.origin);
            std::memcpy(item.model, model.m, sizeof(item.model));
            // Sınır küresi: yerel orijin merkezli (Bounds::radius orijine göre en uzak köşe), yarıçap en büyük ölçekle büyür.
            item.boundsCenter[0] = model.m[12];
            item.boundsCenter[1] = model.m[13];
            item.boundsCenter[2] = model.m[14];
            item.boundsRadius = std::max(entry.bounds.radius * MaxAbsScale(e.transform), 0.01f);
            item.detailScale = MaxAbsScale(e.transform);
            item.castShadows = mr.castShadows;
            item.receiveShadows = mr.receiveShadows;
            item.distance = ViewDepth(frame.view, Vec3{ model.m[12], model.m[13], model.m[14] });
            item.distant = !frame.orthographic && frame.farPlane > 0.0f && item.distance - item.boundsRadius > frame.farPlane;
            farthest = std::max(farthest, double(item.distance) + item.boundsRadius);
            // Negatif ölçek (ayna) dizilişi ters çevirir: ayıklama yönü bozulmasın diye iki yüzlü çizilir.
            const bool mirrored = e.transform.scale.x * e.transform.scale.y * e.transform.scale.z < 0.0f;
            // Alt mesh'ler: modelin kendi malzemeleri (açıksa) ya da nesnenin tek malzemesi.
            const std::vector<Nebula::SurfaceMaterial>& modelMaterials = primitives.Materials(static_cast<size_t>(index));
            const bool useModel = mr.useModelMaterials && !modelMaterials.empty();
            // Güneş diski: ışıklılık L = E / Ω (ışınımın tanımı: L, diskin katı açısı üzerinde E'yi verir; Real-Time Rendering
            // 4. bs. §8.1.1). E sahnenin güneş aydınlığı (yüzeyleri aydınlatan aynı değer), Ω = π (R/d)² kameradan görülen disk.
            // Işıklılık uzaklıktan bağımsızdır; disk böylece ışığıyla tutarlı olur (gökyüzünün ~10⁴ katı; göz parlaması bunu saçar).
            float sunRadiance[3] = { 0, 0, 0 };
            const Nebula::SceneEnvironment& sceneEnv = scene.environment;
            if (e.celestial && e.celestial->body == 0 && sceneEnv.sunIntensity > 0.0f && !(sceneEnv.celestialFrame && sceneEnv.frameBody == 0))
            {
                const double dx = item.boundsCenter[0] - frame.cameraPosition.x, dy = item.boundsCenter[1] - frame.cameraPosition.y,
                    dz = item.boundsCenter[2] - frame.cameraPosition.z;
                const double d = std::sqrt(dx * dx + dy * dy + dz * dz), radius = double(MaxAbsScale(e.transform));
                if (d > radius)
                {
                    const double omega = 3.14159265358979323846 * (1.0 - std::sqrt(1.0 - (radius / d) * (radius / d)));   // küresel başlık
                    for (int k = 0; k < 3; ++k)
                        sunRadiance[k] = float(Nebula::Pbr::SrgbToLinear(sceneEnv.sunColor[k]) * sceneEnv.sunIntensity / std::max(omega, 1e-12));
                }
            }
            // Araç lambaları gölgede kısılır (IncidentMeter.h, LampDimming): model malzemelerinin ışıması ve kabin LED şeritleri.
            // Gök cisimleri ve itici alevleri lamba değildir; tek malzemeli lambaların ışıklılığı sahnede gerçek değeriyle yazılıdır.
            const bool lamp = !e.celestial && !e.thruster && (useModel || (e.light && e.light->cyclePeriod > 0.0f));
            const float lampLevel = lamp ? float(LampDimming(scene, e.transform.position)) : 1.0f;
            auto submit = [&](const Nebula::SurfaceMaterial& material, uint32_t first, uint32_t count) {
                item.material = ToParams(material, entry.litHasUVs);
                for (float& c : item.material.emissive) c *= (useModel ? mr.emissiveScale : 1.0f) * lampLevel;
                if (sunRadiance[0] > 0.0f)
                {
                    // Dokunun ortalamasına göre (kenar kararması dokuda): ortalama ≈ 1 kabul edilir, renk ışınımdan.
                    for (int k = 0; k < 3; ++k) { item.material.emissive[k] = sunRadiance[k]; item.material.baseColor[k] = 0.0f; }
                }
                // Cam: açık ağda da malzemenin dediği geçerli (iç ve dış cam yüzleri ayrı katmandır).
                item.doubleSided = material.doubleSided || (!entry.cullBackFaces && !material.blend) || mirrored;
                item.firstIndex = first;
                item.indexCount = count;
                m_pbr.Add(item);
            };
            if (entry.data.submeshes.empty())
            {
                submit(useModel ? modelMaterials.front() : mr.material, 0, 0);
            }
            else
            {
                for (const auto& sub : entry.data.submeshes)
                {
                    const Nebula::SurfaceMaterial& material = useModel && sub.material < modelMaterials.size() ? modelMaterials[sub.material] : mr.material;
                    submit(material, sub.firstIndex, sub.indexCount);
                }
            }
        }
        for (Nebula::Pbr::DrawItem& rocks : m_rockItems)
        {
            rocks.instances = m_rocks.Instances();
            m_pbr.Add(rocks);
        }
        m_rockItems.clear();
        AddFarSlices(frame, farthest);
        m_planets.EndFrame();
        m_rocks.EndFrame();
    }
}
