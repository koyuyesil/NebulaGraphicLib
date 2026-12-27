#pragma once

// Bir oyun sahnesinin (Nebula::Scene) çizimi: düzenleyici görünümü ve dışa aktarılan oyun ortak kullanır.
//
// Kare akışı (post-process zinciriyle):
//   view.Prepare(...)              // PBR çizim listesi + gölge geçişi (sahne hedefi bağlanmadan önce)
//   post.BeginScene(clear)
//   view.Draw(...)                 // opak PBR yüzeyleri → ızgara (saydam) → PBR dışı görünüm modları → izler
//   post.Finish(...)

#include "../../Engine/Orbital/OrbitSelection.h"
#include "PbrSceneRenderer.h"
#include "ViewerRendering.h"
#include "../Camera/OrbitCamera.h"

#include <memory>

namespace Nebula { class PilotAssist; }

namespace NebulaApp
{
    struct SceneViewParams
    {
        const Nebula::Scene* scene = nullptr;
        PrimitiveCache* primitives = nullptr;
        const EffectSettings* fx = nullptr;
        const OrbitCamera* camera = nullptr;
        FrameContext frame;
        float dpiScale = 1.0f;
        Nebula::Pbr::CloudMode clouds = Nebula::Pbr::CloudMode::Shell;   // bulut çizimi (oyuncu ayarı)
        bool showGrid = true;                 // düzenleme ızgarası (oyuncu programında kapalı)
        double simulationTime = 0.0;          // s: benzetim zamanı (gök çerçevesinde jd = epochJd + t/86400; yörünge çizgileri)
        const Nebula::PilotAssist* pilot = nullptr;
        // Seçili hedef (Orbital/OrbitSelection.h). orbitDisplay: kapalı / yalnız seçili hedef / tümü (oyuncu ayarı).
        Nebula::EntityId selectedTarget = Nebula::InvalidEntity;
        Nebula::OrbitSelection::OrbitDisplay orbitDisplay = Nebula::OrbitSelection::OrbitDisplay::Selected;
        Nebula::EntityId ownVehicle = Nebula::InvalidEntity;   // oyuncunun aracı: normal görünümde yörüngesi çizilmez
        // Yörünge tüneli, rota tüneli ve sapma yolu (Orbital/OrbitTunnel, RouteTube): kütüphanede durur, varsayılan kapalı.
        bool drawTunnels = false;
        bool mapView = false;   // harita görünümü (Camera/MapView): oyuncunun aracının yörüngesi de çizilir (kip kapalıysa yalnız o)
        // Gösterim uzaklığı (OrbitSelection::RangeSteps; 0 sınırsız) ve ölçüldüğü nokta: "tümü" kipindeki yörüngeler bununla sınırlı.
        double displayRange = 0.0;
        Nebula::Math::DVec3 rangeFrom;
        // true: yörünge çizgileri sahnede değil ekran göstergesinde (UI/OrbitOverlay) çizilir; tüneller sahnede kalır.
        // Göstergede yakın izdüşümün uzak düzlemi çizgiyi kesmez (Ay, gezegen yörüngeleri araç yakınındayken de tam görünür).
        bool orbitLinesOnHud = false;
    };

    class SceneView
    {
    public:
        void Initialize(Nebula::Renderer& renderer, const Nebula::ShaderDescription& viewerShader);
        void Shutdown();

        // PBR hazırlığı ve gölge haritası. Görünüm modu "Gerçekçi" değilse yalnızca durum kaydedilir.
        void Prepare(Nebula::Renderer& renderer, const SceneViewParams& params);
        // Sahne hedefi bağlıyken çağrılır.
        void Draw(Nebula::Renderer& renderer, const SceneViewParams& params);

        // Sahneyi kapsayan orijin merkezli kürenin yarıçapı (kamera uzak düzlemi ve sığdırma için).
        // Yakın bölmenin yarıçapı (uzak gök cisimleri hariç; bkz. DistantGap).
        static float SceneRadius(const Nebula::Scene& scene, PrimitiveCache& primitives, float creaseAngle);
        static constexpr float DistantGap = 50.0f;
        static float EntityRadius(const Nebula::Entity& e, PrimitiveCache& primitives, float creaseAngle);

        // Kamera ve ekran oranından kare bağlamı.
        static FrameContext MakeFrame(const OrbitCamera& camera, float aspect, float sceneRadius, float time, const float* background,
            float viewportHeight = 1080.0f);

        PbrSceneRenderer& Pbr() { return m_pbr; }
        const std::shared_ptr<Nebula::Material>& Material() const { return m_material; }
        bool Realistic() const { return m_realistic; }

    private:
        PbrSceneRenderer m_pbr;
        std::shared_ptr<Nebula::Shader> m_shader;
        std::shared_ptr<Nebula::Material> m_material;
        std::shared_ptr<Nebula::Mesh> m_grid;
        bool m_realistic = false;
    };
}
