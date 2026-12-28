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
#include "RockFieldRenderer.h"
#include "ViewerRendering.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <set>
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
        // Ön pozlama değeri (PostProcessChain::Exposure): sonraki Prepare'lerde kare girdisine konur; boşsa E = 1.
        void SetExposure(std::shared_ptr<Nebula::RenderTarget> exposure) { m_exposure = std::move(exposure); }
        void RenderShadows(Nebula::Renderer& renderer) { m_pbr.RenderShadows(renderer); m_pbr.RenderEnvironment(renderer); m_pbr.RenderAerial(renderer); m_pbr.RenderClouds(renderer); }
        // Bulut çizimi (oyuncu ayarı): sonraki Prepare'lerde kare girdisine konur.
        void SetCloudMode(Nebula::Pbr::CloudMode mode) { m_cloudMode = mode; }
        bool CloudsPending() const { return m_pbr.CloudsPending(); }
        void Draw(Nebula::Renderer& renderer) { m_pbr.DrawScene(renderer); }

        const Nebula::Pbr::FrameStats& Stats() const { return m_pbr.Stats(); }
        size_t PointLightCount() const { return m_pointLights; }
        PlanetRenderer::Stats PlanetStats() const { return m_planets.GetStats(); }
        RockFieldRenderer::Stats RockStats() const { return m_rocks.GetStats(); }
        Nebula::Pbr::TextureLibrary* Textures() { return m_textures.get(); }
        // Son doku yükleme hatası (panelde gösterilir).
        std::string LastTextureError() const { return m_textures ? m_textures->LastError() : std::string(); }

        static Nebula::Pbr::LightingSettings LightingFrom(const Nebula::SceneEnvironment& env);

        // Yükleme ısınması: ilk karede eşzamanlı yapılacak işler (aydınlatılmış mesh üretimi, doku okuma) önceden, küçük
        // parçalar hâlinde yapılır. BeginWarmUp iş listesini sahneden kurar; WarmUp bütçe (s) dolana dek (en az bir iş)
        // ilerler ve bitince true döndürür. Sonuçlar önbelleklerde kalır; ilk Prepare onları hazır bulur.
        void BeginWarmUp(const Nebula::Scene& scene, PrimitiveCache& primitives);
        bool WarmUp(double budgetSeconds);
        size_t WarmUpDone() const { return m_warmNext; }
        size_t WarmUpTotal() const { return m_warm.size(); }

    private:
        Nebula::Pbr::CloudMode m_cloudMode = Nebula::Pbr::CloudMode::Shell;
        std::shared_ptr<Nebula::RenderTarget> m_exposure;   // ön pozlama (SetExposure)
        Nebula::Pbr::MaterialParams ToParams(const Nebula::SurfaceMaterial& material, bool hasUVs);
        void AddFarSlices(const FrameContext& frame, double farthest);
        // GPU süre ölçümü etiketi "tür/ad" (GpuProfiler); ölçüm kapalıyken nullptr.
        const char* ProfileLabel(const char* kind, const std::string& name);

        Nebula::Renderer* m_renderer = nullptr;
        std::set<std::string> m_profileLabels;   // düğümler yer değiştirmez: c_str kalıcıdır

        Nebula::Pbr::PbrRenderer m_pbr;
        PlanetRenderer m_planets;
        RockFieldRenderer m_rocks;
        std::vector<Nebula::Pbr::DrawItem> m_rockItems;
        std::vector<RockFieldRenderer::Batch> m_rockBatches;
        std::vector<PlanetRenderer::Chunk> m_chunks;
        std::unique_ptr<Nebula::Pbr::TextureLibrary> m_textures;
        std::filesystem::path m_root;
        size_t m_pointLights = 0;
        std::vector<std::function<void()>> m_warm;
        size_t m_warmNext = 0;
    };
}
