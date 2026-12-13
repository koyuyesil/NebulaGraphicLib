#include "SceneView.h"

#include "../Core/Paths.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace NebulaApp
{
    void SceneView::Initialize(Nebula::Renderer& renderer, const Nebula::ShaderDescription& viewerShader)
    {
        m_shader = renderer.CreateShader(viewerShader);
        m_material = renderer.CreateMaterial(m_shader);
        m_grid = renderer.CreateMesh(BuildGridMesh(10.0f, 0.5f));
        m_pbr.Initialize(renderer);
    }

    void SceneView::Shutdown()
    {
        m_pbr.Shutdown();
        m_grid.reset();
        m_material.reset();
        m_shader.reset();
    }

    float SceneView::EntityRadius(const Nebula::Entity& e, PrimitiveCache& primitives, float creaseAngle)
    {
        if (!e.meshRenderer) return 0.25f;
        const int index = primitives.Find(e.meshRenderer->mesh);
        if (index < 0) return 0.25f;
        return std::max(primitives.Get(static_cast<size_t>(index), false, creaseAngle).bounds.radius * MaxAbsScale(e.transform), 0.01f);
    }

    float SceneView::SceneRadius(const Nebula::Scene& scene, PrimitiveCache& primitives, float creaseAngle)
    {
        // Yakın bölme yarıçapı: nesneler orijinden en yakın noktalarına göre sıralanır; bir nesnenin en yakın noktası
        // o ana kadarki yarıçapın DistantGap katından uzaktaysa o ve ötesindekiler "uzak cisim"dir (gök cisimleri).
        // Uzak cisimler ayrı bir izdüşümle, önce çizilir (bkz. PbrSceneRenderer); yakın izdüşümün uzak düzlemi onları
        // kapsamak zorunda kalmaz ve derinlik duyarlığı korunur. Mesh'i olmayan nesneler çizilmez, hesaba girmez.
        struct Span { float lo, hi; };
        std::vector<Span> spans;
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.meshRenderer || !e.meshRenderer->visible) continue;
            const float d = static_cast<float>(Length(e.transform.position)), r = EntityRadius(e, primitives, creaseAngle);
            spans.push_back({ std::max(0.0f, d - r), d + r });
        }
        std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.lo < b.lo; });
        float radius = 1.0f;
        for (const Span& s : spans)
        {
            if (s.lo > radius * DistantGap) break;
            radius = std::max(radius, s.hi);
        }
        return radius;
    }

    FrameContext SceneView::MakeFrame(const OrbitCamera& camera, float aspect, float sceneRadius, float time, const float* background,
        float viewportHeight)
    {
        FrameContext frame;
        frame.origin = camera.EyeWorld();
        frame.view = camera.RelativeView();
        frame.viewProjection = camera.Projection(aspect, sceneRadius) * frame.view;
        frame.fovYRadians = camera.fovDeg * OrbitCamera::DegToRad;
        frame.aspect = aspect;
        frame.farPlane = camera.FarPlane(sceneRadius);
        frame.orthographic = camera.orthographic;
        frame.viewportHeight = std::max(1.0f, viewportHeight);
        frame.cameraPosition = Vec3{ 0, 0, 0 };
        frame.time = time;
        frame.background = background;
        return frame;
    }

    void SceneView::Prepare(Nebula::Renderer& renderer, const SceneViewParams& p)
    {
        m_realistic = p.fx->renderMode == RenderMode::Realistic && m_pbr.IsReady();
        if (!m_realistic) return;
        m_pbr.SetAssetRoot(Paths::ContentRoot()); // doku ve model yolları içerik köküne göreli
        m_pbr.Prepare(*p.scene, *p.primitives, p.frame, ToFloat(p.camera->target - p.frame.origin));
        m_pbr.RenderShadows(renderer);
    }

    void SceneView::Draw(Nebula::Renderer& renderer, const SceneViewParams& p)
    {
        const Nebula::Scene& scene = *p.scene;
        const Nebula::SceneEnvironment& environment = scene.environment;
        const OrbitCamera& camera = *p.camera;
        const EffectSettings& fx = *p.fx;
        PrimitiveCache& primitives = *p.primitives;

        // PBR yüzeyleri opaktır: ızgaradan (saydam) önce çizilir.
        if (m_realistic) m_pbr.Draw(renderer);

        // Zemin ızgarası: kamera hedefini izlerken çizgi aralığının (0,5 m) katlarıyla taşınır.
        if (environment.showGrid && p.showGrid)
        {
            DVec3 gridCenter{ 0.0, environment.gridHeight, 0.0 };
            if (environment.gridFollowsCamera)
            {
                gridCenter.x = std::round(camera.target.x / 0.5) * 0.5;
                gridCenter.z = std::round(camera.target.z / 0.5) * 0.5;
            }
            static const float gridColor[4] = { 0.20f, 0.42f, 0.50f, 0.55f };
            DrawParams d;
            d.model = Mat4::Translation(ToFloat(gridCenter - p.frame.origin));
            d.colorA = gridColor;
            d.fog = true;
            d.fogNear = camera.distance * 0.5f;
            d.fogFar = camera.distance + 10.0f;
            d.fogFarVisibility = 0.0f;
            renderer.Submit(m_grid, m_material, BuildConstants(p.frame, d), { Nebula::DepthMode::TestWrite, Nebula::BlendMode::Alpha, false });
        }

        // PBR dışı görünüm modları (tel kafes, katı, X-ray...) ve aydınlatılmış mesh'i olmayan nesneler.
        const DVec3 eye = p.frame.origin;
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.meshRenderer || !e.meshRenderer->visible) continue;
            const int index = primitives.Find(e.meshRenderer->mesh);
            if (index < 0) continue;
            if (m_realistic && primitives.GetLit(static_cast<size_t>(index)).lit) continue; // PBR ile çizildi
            const PrimitiveEntry& entry = primitives.Get(static_cast<size_t>(index), fx.featureEdges, fx.creaseAngle);
            const float radius = std::max(entry.bounds.radius * MaxAbsScale(e.transform), 0.01f);
            const float centerDistance = static_cast<float>(Length(e.transform.position - eye));
            SubmitPrimitive(renderer, m_material, p.frame, fx, entry, TransformMatrix(e.transform, eye),
                std::max(0.0f, centerDistance - radius), centerDistance + radius, p.dpiScale,
                e.meshRenderer->useColor ? e.meshRenderer->color : nullptr);
        }

        // Yörünge izleri (her karede küçük bir çizgi mesh'i olarak yüklenir).
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.trail || e.trail->points.size() < 2) continue;
            std::vector<Vec3> segments;
            segments.reserve(e.trail->points.size() * 2);
            for (size_t i = 1; i < e.trail->points.size(); ++i)
            {
                segments.push_back(ToFloat(e.trail->points[i - 1] - eye));
                segments.push_back(ToFloat(e.trail->points[i] - eye));
            }
            auto trailMesh = renderer.CreateMesh(BuildLineMesh(segments));
            DrawParams d;
            d.colorA = e.trail->color;
            d.alpha = e.trail->color[3];
            renderer.Submit(trailMesh, m_material, BuildConstants(p.frame, d), { Nebula::DepthMode::TestOnly, Nebula::BlendMode::Alpha, false });
        }
    }
}
