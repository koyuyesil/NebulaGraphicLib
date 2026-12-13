#pragma once

// Sahne → PBR çizici köprüsü (uygulama katmanı). Sahne bileşenlerini (MeshRenderer + SurfaceMaterial, Light,
// SceneEnvironment aydınlatması) motorun sahneden bağımsız PbrRenderer girdisine çevirir.
//
// Kare akışı:
//   pbrScene.Prepare(scene, primitives, frame, focus);   // çizim listesi + ışıklar
//   pbrScene.RenderShadows(renderer);                     // sahne hedefi bağlanmadan önce
//   post.BeginScene(...);
//   pbrScene.Draw(renderer);

#include "../../Engine/Graphics/Pbr/PbrRenderer.h"
#include "../../Engine/Scene/Scene.h"
#include "PlanetRenderer.h"
#include "ViewerRendering.h"

#include <filesystem>
#include <memory>
#include <string>

namespace NebulaApp
{
    class PbrSceneRenderer
    {
    public:
        void Initialize(Nebula::Renderer& renderer);
        void Shutdown();
        bool IsReady() const { return m_pbr.IsReady(); }

        // Göreli doku yolları bu klasöre göre çözülür (sahne dosyasının klasörü ya da çalışma klasörü).
        void SetAssetRoot(const std::filesystem::path& root) { m_root = root; }
        std::string ResolvePath(const std::string& path) const;

        void Prepare(const Nebula::Scene& scene, PrimitiveCache& primitives, const FrameContext& frame, const Vec3& focus);
        void RenderShadows(Nebula::Renderer& renderer) { m_pbr.RenderShadows(renderer); }
        void Draw(Nebula::Renderer& renderer) { m_pbr.DrawScene(renderer); }

        const Nebula::Pbr::FrameStats& Stats() const { return m_pbr.Stats(); }
        size_t PointLightCount() const { return m_pointLights; }
        PlanetRenderer::Stats PlanetStats() const { return m_planets.GetStats(); }
        Nebula::Pbr::TextureLibrary* Textures() { return m_textures.get(); }
        // Son doku yükleme hatası (panelde gösterilir).
        std::string LastTextureError() const { return m_textures ? m_textures->LastError() : std::string(); }

        static Nebula::Pbr::LightingSettings LightingFrom(const Nebula::SceneEnvironment& env);

    private:
        Nebula::Pbr::MaterialParams ToParams(const Nebula::SurfaceMaterial& material, bool hasUVs);
        void AddFarSlices(const FrameContext& frame, double farthest);

        Nebula::Pbr::PbrRenderer m_pbr;
        PlanetRenderer m_planets;
        std::vector<PlanetRenderer::Chunk> m_chunks;
        std::unique_ptr<Nebula::Pbr::TextureLibrary> m_textures;
        std::filesystem::path m_root;
        size_t m_pointLights = 0;
    };
}
