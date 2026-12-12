#include "PbrSceneRenderer.h"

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
        m_pbr.Initialize(renderer);
        m_textures = std::make_unique<Nebula::Pbr::TextureLibrary>(renderer);
        if (m_root.empty()) m_root = std::filesystem::current_path();
    }

    void PbrSceneRenderer::Shutdown()
    {
        m_pbr.Shutdown();
        m_textures.reset();
    }

    std::string PbrSceneRenderer::ResolvePath(const std::string& path) const
    {
        if (path.empty() || path.rfind("builtin:", 0) == 0) return path;
        const std::filesystem::path p = Utf8Path(path);
        if (p.is_absolute()) return path;
        return (m_root / p).lexically_normal().u8string();
    }

    Nebula::Pbr::LightingSettings PbrSceneRenderer::LightingFrom(const Nebula::SceneEnvironment& env)
    {
        Nebula::Pbr::LightingSettings l;
        l.sunAzimuthDeg = env.sunAzimuthDeg;
        l.sunElevationDeg = env.sunElevationDeg;
        std::memcpy(l.sunColor, env.sunColor, sizeof(l.sunColor));
        l.sunIntensity = env.sunIntensity;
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
        if (m_textures)
        {
            p.textures[BaseColorSlot] = m_textures->Get(ResolvePath(m.baseColorMap), true);
            p.textures[MetalRoughSlot] = m_textures->Get(ResolvePath(m.metallicRoughnessMap), false);
            p.textures[NormalSlot] = m_textures->Get(ResolvePath(m.normalMap), false);
            p.textures[OcclusionSlot] = m_textures->Get(ResolvePath(m.occlusionMap), false);
            p.textures[EmissiveSlot] = m_textures->Get(ResolvePath(m.emissiveMap), true);
        }
        return p;
    }

    void PbrSceneRenderer::Prepare(const Nebula::Scene& scene, PrimitiveCache& primitives, const FrameContext& frame, const Vec3& focus)
    {
        Nebula::Pbr::FrameInput input;
        std::memcpy(input.viewProjection, frame.viewProjection.m, sizeof(input.viewProjection));
        input.cameraPosition[0] = frame.cameraPosition.x;
        input.cameraPosition[1] = frame.cameraPosition.y;
        input.cameraPosition[2] = frame.cameraPosition.z;
        input.focus[0] = focus.x; input.focus[1] = focus.y; input.focus[2] = focus.z;
        input.time = frame.time;
        input.lighting = LightingFrom(scene.environment);

        // Nokta ışıklar: kameraya en yakın 8 tanesi (shader sınırı).
        struct Candidate { float distance2; Nebula::Pbr::PointLight light; };
        std::vector<Candidate> lights;
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.light || !e.light->enabled) continue;
            Nebula::Pbr::PointLight l;
            l.position[0] = e.transform.position.x; l.position[1] = e.transform.position.y; l.position[2] = e.transform.position.z;
            for (int k = 0; k < 3; ++k) l.color[k] = Nebula::Pbr::SrgbToLinear(e.light->color[k]);
            l.intensity = e.light->intensity;
            l.range = e.light->range;
            const Vec3 d = e.transform.position - frame.cameraPosition;
            lights.push_back({ d.x * d.x + d.y * d.y + d.z * d.z, l });
        }
        std::sort(lights.begin(), lights.end(), [](const Candidate& a, const Candidate& b) { return a.distance2 < b.distance2; });
        for (size_t i = 0; i < lights.size() && i < 8; ++i) input.pointLights.push_back(lights[i].light);
        m_pointLights = input.pointLights.size();

        m_pbr.Begin(input);
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.meshRenderer || !e.meshRenderer->visible) continue;
            const int index = primitives.Find(e.meshRenderer->mesh);
            if (index < 0) continue;
            const PrimitiveEntry& entry = primitives.GetLit(static_cast<size_t>(index));
            if (!entry.lit) continue; // nokta bulutu: PBR yüzeyi yok
            const Nebula::MeshRendererComponent& mr = *e.meshRenderer;

            Nebula::Pbr::DrawItem item;
            item.mesh = entry.lit;
            const Mat4 model = TransformMatrix(e.transform);
            std::memcpy(item.model, model.m, sizeof(item.model));
            // Sınır küresi: yerel orijin merkezli (Bounds::radius orijine göre en uzak köşe), yarıçap en büyük ölçekle büyür.
            item.boundsCenter[0] = model.m[12];
            item.boundsCenter[1] = model.m[13];
            item.boundsCenter[2] = model.m[14];
            item.boundsRadius = std::max(entry.bounds.radius * MaxAbsScale(e.transform), 0.01f);
            item.castShadows = mr.castShadows;
            item.receiveShadows = mr.receiveShadows;
            // Negatif ölçek (ayna) dizilişi ters çevirir: ayıklama yönü bozulmasın diye iki yüzlü çizilir.
            const bool mirrored = e.transform.scale.x * e.transform.scale.y * e.transform.scale.z < 0.0f;
            // Alt mesh'ler: modelin kendi malzemeleri (açıksa) ya da nesnenin tek malzemesi.
            const std::vector<Nebula::SurfaceMaterial>& modelMaterials = primitives.Materials(static_cast<size_t>(index));
            const bool useModel = mr.useModelMaterials && !modelMaterials.empty();
            auto submit = [&](const Nebula::SurfaceMaterial& material, uint32_t first, uint32_t count) {
                item.material = ToParams(material, entry.litHasUVs);
                item.doubleSided = material.doubleSided || !entry.cullBackFaces || mirrored;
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
    }
}
