#include "SceneView.h"

#include "../Core/Paths.h"
#include "../../Engine/Orbital/OrbitPath.h"
#include "../../Engine/Orbital/RouteTube.h"
#include "../../Engine/Orbital/OrbitTunnel.h"
#include "../../Engine/Vehicle/PilotAssist.h"
#include "../../Engine/Physics/CelestialFrame.h"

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
            if (!e.active || !e.trail || e.trail->points.empty()) continue;
            const Nebula::TrailComponent& tr = *e.trail;
            // Noktalar referans cisme göre saklanır; çizimde referansın güncel konumu eklenir, göz konumu çıkarılır.
            const DVec3 origin = Nebula::TrailReferencePosition(scene, tr) - eye;
            std::vector<Vec3> segments;
            segments.reserve(tr.points.size() * 2 + 2);
            for (size_t i = 1; i < tr.points.size(); ++i)
            {
                segments.push_back(ToFloat(tr.points[i - 1] + origin));
                segments.push_back(ToFloat(tr.points[i] + origin));
            }
            if (tr.hasHead)
            {
                segments.push_back(ToFloat(tr.points.back() + origin));   // son tutulan nokta → güncel baş
                segments.push_back(ToFloat(tr.head + origin));
            }
            if (segments.empty()) continue;
            auto trailMesh = renderer.CreateMesh(BuildLineMesh(segments));
            DrawParams d;
            d.colorA = e.trail->color;
            d.alpha = e.trail->color[3];
            renderer.Submit(trailMesh, m_material, BuildConstants(p.frame, d), { Nebula::DepthMode::TestOnly, Nebula::BlendMode::Alpha, false });
        }

        // Gizli çizgi gösterimi (Real-Time Rendering 4. bs. §15.4): yörünge ve tünel çizgileri bir cismin (gezegen, uydu)
        // arkasında kesilmez; örtülü kısım ikinci geçişte (derinlik testi "daha uzak") bu oranda soluk çizilir.
        constexpr float HiddenLineAlpha = 0.3f;
        // Yörünge çizgileri: baskın çekiciye göre anlık Kepler koniği (OrbitLineComponent, Orbital/OrbitPath.h).
        if (scene.environment.celestialFrame)
        {
            const Nebula::Entity* center = Nebula::CelestialFrame::FindCenter(scene);
            bool any = false;
            for (const Nebula::Entity& e : scene.Entities()) any = any || (e.active && e.orbitLine);
            if (any && center)
            {
                namespace CF = Nebula::CelestialFrame;
                const double jd = CF::JulianDate(scene.environment, p.simulationTime);
                const std::vector<CF::Attractor> list = CF::Attractors(scene, jd);
                const CF::FrameState f = CF::FrameAt(scene.environment, jd);
                std::vector<Nebula::OrbitPath::Point> conic;
                for (const Nebula::Entity& e : scene.Entities())
                {
                    if (!e.active || !e.orbitLine) continue;
                    double r[3], v[3];
                    CF::OrbitState s;
                    if (!CF::LocalState(scene, e, jd, r, v) || !CF::OrbitStateAt(scene, list, f, r, v, s)) continue;
                    // Hedefin yörüngesi de çizgi olarak çizilir (uzaktan görünür); yakında üstüne tünel eklenir (aşağıda).
                    const DVec3 origin = DVec3{ s.attractorPosition[0], s.attractorPosition[1], s.attractorPosition[2] } - eye;
                    std::vector<Vec3> segments;
                    // Bütün yörünge çizgileri tek modelle (OrbitPath::AdaptiveConic): düzleme sabit açı ızgarası, kameraya
                    // uyarlanmış ikiye bölme (sehim < 4·10⁻⁴ × uzaklık). Köşeler yörüngede sabit kalır: araç ve kamera
                    // hareket ettikçe çizgi titremez. Açık kol etki alanında kesilir (yamalı konik: dışında başka cisim baskın).
                    const double cameraRel[3] = { -origin.x, -origin.y, -origin.z };
                    const double soi = s.soi > 0.0 && std::isfinite(s.soi) ? s.soi : 0.0;
                    if (!Nebula::OrbitPath::AdaptiveConic(s.gm, s.r, s.v, std::max(e.orbitLine->segments, 8), soi, cameraRel, 4e-4, conic))
                        continue;
                    segments.reserve(conic.size() * 2);
                    for (size_t i = 1; i < conic.size(); ++i)
                    {
                        segments.push_back(ToFloat(DVec3{ conic[i - 1].x, conic[i - 1].y, conic[i - 1].z } + origin));
                        segments.push_back(ToFloat(DVec3{ conic[i].x, conic[i].y, conic[i].z } + origin));
                    }
                    if (segments.empty()) continue;
                    auto mesh = renderer.CreateMesh(BuildLineMesh(segments));
                    DrawParams d;
                    d.colorA = e.orbitLine->color;
                    d.alpha = e.orbitLine->color[3];
                    renderer.Submit(mesh, m_material, BuildConstants(p.frame, d), { Nebula::DepthMode::TestOnly, Nebula::BlendMode::Alpha, false });
                    // Cismin arkasında kalan kısım soluk (gizli çizgi gösterimi; DepthMode::Occluded).
                    d.alpha *= HiddenLineAlpha;
                    renderer.Submit(mesh, m_material, BuildConstants(p.frame, d), { Nebula::DepthMode::Occluded, Nebula::BlendMode::Alpha, false });

                    if (e.orbitLine->tunnelHalfWidth > 0.0)
                    {
                        const double* R = f.toLocal;
                        double ri[3], vi[3];
                        for (int k = 0; k < 3; ++k)
                        {
                            ri[k] = R[k] * s.r[0] + R[3 + k] * s.r[1] + R[6 + k] * s.r[2];
                            vi[k] = R[k] * s.v[0] + R[3 + k] * s.v[1] + R[6 + k] * s.v[2];
                        }
                        Nebula::OrbitTunnel::Tunnel tunnel;
                        if (Nebula::OrbitTunnel::Build(s.gm, ri, vi, p.simulationTime, e.orbitLine->tunnelHalfWidth, tunnel))
                        {
                            const DVec3 c = center->transform.position + DVec3{ s.attractorPosition[0], s.attractorPosition[1], s.attractorPosition[2] };
                            const DVec3 rel = eye - c;
                            const double cameraInertial[3] = { R[0] * rel.x + R[3] * rel.y + R[6] * rel.z,
                                R[1] * rel.x + R[4] * rel.y + R[7] * rel.z, R[2] * rel.x + R[5] * rel.y + R[8] * rel.z };
                            Nebula::OrbitTunnel::Settings settings;
                            settings.halfWidth = e.orbitLine->tunnelHalfWidth;
                            std::vector<double> beams, marks;
                            Nebula::OrbitTunnel::Geometry(tunnel, settings, cameraInertial, beams, marks);
                            auto addInertialSegments = [&](const std::vector<double>& source, std::vector<Vec3>& out) {
                                out.clear();
                                out.reserve(source.size() / 3);
                                for (size_t i = 0; i + 2 < source.size(); i += 3)
                                {
                                    const DVec3 w{ c.x + R[0] * source[i] + R[1] * source[i + 1] + R[2] * source[i + 2],
                                                   c.y + R[3] * source[i] + R[4] * source[i + 1] + R[5] * source[i + 2],
                                                   c.z + R[6] * source[i] + R[7] * source[i + 1] + R[8] * source[i + 2] };
                                    out.push_back(ToFloat(w - eye));
                                }
                            };
                            std::vector<Vec3> tunnelLines;
                            addInertialSegments(beams, tunnelLines);
                            if (!tunnelLines.empty())
                            {
                                auto tube = renderer.CreateMesh(BuildLineMesh(tunnelLines));
                                DrawParams td;
                                td.colorA = e.orbitLine->color;
                                td.alpha = e.orbitLine->color[3] * 0.45f;
                                renderer.Submit(tube, m_material, BuildConstants(p.frame, td), { Nebula::DepthMode::TestOnly, Nebula::BlendMode::Alpha, false });
                                td.alpha *= HiddenLineAlpha;
                                renderer.Submit(tube, m_material, BuildConstants(p.frame, td), { Nebula::DepthMode::Occluded, Nebula::BlendMode::Alpha, false });
                            }
                            addInertialSegments(marks, tunnelLines);
                            if (!tunnelLines.empty())
                            {
                                auto tubeMarks = renderer.CreateMesh(BuildLineMesh(tunnelLines));
                                DrawParams td;
                                td.colorA = e.orbitLine->color;
                                td.alpha = e.orbitLine->color[3];
                                renderer.Submit(tubeMarks, m_material, BuildConstants(p.frame, td), { Nebula::DepthMode::TestOnly, Nebula::BlendMode::Alpha, false });
                                td.alpha *= HiddenLineAlpha;
                                renderer.Submit(tubeMarks, m_material, BuildConstants(p.frame, td), { Nebula::DepthMode::Occluded, Nebula::BlendMode::Alpha, false });
                            }
                        }
                    }
                }
            }
        }

        // Rota tüneli (Orbital/RouteTube.h): önerilen yolun kare kesitli tüneli yalnız köşe L işaretleriyle; sapma yolu
        // (itkisiz öngörü) tünel içinde yeşil, dışında turuncu. Geometri CPU'da üretilir, çizim izlerle aynı çizgi yolundan.
        if (p.pilot)
        {
            const Nebula::TransferPlan& plan = p.pilot->Plan();
            auto submitLines = [&](const std::vector<Vec3>& segments, const float* color) {
                if (segments.empty()) return;
                auto mesh = renderer.CreateMesh(BuildLineMesh(segments));
                DrawParams d;
                d.colorA = color;
                d.alpha = color[3];
                renderer.Submit(mesh, m_material, BuildConstants(p.frame, d), { Nebula::DepthMode::TestOnly, Nebula::BlendMode::Alpha, false });
                d.alpha *= HiddenLineAlpha;
                renderer.Submit(mesh, m_material, BuildConstants(p.frame, d), { Nebula::DepthMode::Occluded, Nebula::BlendMode::Alpha, false });
            };
            // Hedef yörünge tüneli (Orbital/OrbitTunnel.h): eylemsiz uzayda sabit, bir tur; köşelerde hafif ışınlar, kesitlerde
            // L işaretleri. Merkez cismin bu anki yönelimiyle sahneye taşınır.
            if (const Nebula::OrbitTunnel::Tunnel& ot = p.pilot->TargetOrbit(); ot.valid && scene.environment.celestialFrame)
            {
                if (const Nebula::Entity* center = Nebula::CelestialFrame::FindCenter(scene))
                {
                    namespace CF = Nebula::CelestialFrame;
                    const CF::FrameState f = CF::FrameAt(scene.environment, CF::JulianDate(scene.environment, p.simulationTime));
                    const double* R = f.toLocal;
                    // Tünel hedefin baskın çekicisine göredir (PilotAssist::TargetOrbitBody): o cismin bu anki konumu.
                    DVec3 c = center->transform.position;
                    for (const CF::Attractor& a : CF::Attractors(scene, CF::JulianDate(scene.environment, p.simulationTime)))
                        if (a.body == p.pilot->TargetOrbitBody()) c = c + DVec3{ a.r[0], a.r[1], a.r[2] };
                    const DVec3 rel = eye - c;
                    const double cameraInertial[3] = { R[0] * rel.x + R[3] * rel.y + R[6] * rel.z, R[1] * rel.x + R[4] * rel.y + R[7] * rel.z,
                        R[2] * rel.x + R[5] * rel.y + R[8] * rel.z };
                    std::vector<double> beams, marks;
                    Nebula::OrbitTunnel::Geometry(ot, p.pilot->orbitTube, cameraInertial, beams, marks);
                    auto toScene = [&](const std::vector<double>& in, std::vector<Vec3>& out) {
                        out.clear();
                        out.reserve(in.size() / 3);
                        for (size_t i = 0; i + 2 < in.size(); i += 3)
                        {
                            const double x = in[i], y = in[i + 1], z = in[i + 2];
                            const DVec3 w{ c.x + R[0] * x + R[1] * y + R[2] * z, c.y + R[3] * x + R[4] * y + R[5] * z, c.z + R[6] * x + R[7] * y + R[8] * z };
                            out.push_back(ToFloat(w - eye));
                        }
                    };
                    static const float BeamColor[4] = { 1.0f, 0.78f, 0.35f, 0.16f };
                    std::vector<Vec3> lines;
                    toScene(beams, lines);
                    submitLines(lines, BeamColor);
                    // Kesitler uzaklıkla soluklaşır (perspektifte sıklaşan uzak kesitler ekseni kalabalıklaştırmasın): yarı
                    // genişliğin 20/80 katında kademeler. Kameranın içinden geçtiği kesitler (köşesi 2w'den yakın) çizilmez,
                    // 2w–4w arası soluk: yakın L kolları ekranı boydan boya keser, konum bilgisi vermez ("tunnel-in-the-sky"
                    // göstergelerinde geçilen kapı gösterilmez; Grunwald 1984, J. Guidance 7(3)). Her L iki parça (4 köşe).
                    toScene(marks, lines);
                    static const float MarkColors[4][4] = { { 1.0f, 0.8f, 0.4f, 0.3f }, { 1.0f, 0.8f, 0.4f, 0.75f }, { 1.0f, 0.8f, 0.4f, 0.4f },
                        { 1.0f, 0.8f, 0.4f, 0.18f } };
                    std::vector<Vec3> bands[4];
                    const float w = float(ot.halfWidth);
                    for (size_t i = 0; i + 3 < lines.size(); i += 4)
                    {
                        const Vec3& a = lines[i];
                        const float d = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
                        if (d < 2.0f * w) continue;
                        const int band = d < 4.0f * w ? 0 : (d < 20.0f * w ? 1 : (d < 80.0f * w ? 2 : 3));
                        bands[band].insert(bands[band].end(), lines.begin() + std::ptrdiff_t(i), lines.begin() + std::ptrdiff_t(i + 4));
                    }
                    for (int b = 0; b < 4; ++b) submitLines(bands[b], MarkColors[b]);
                }
            }
            if (plan.frames.size() > 1 && plan.tubeHalfWidth > 0.0)
            {
                static const float TubeColor[4] = { 0.35f, 0.85f, 1.0f, 0.75f };
                static const float AxisColor[4] = { 0.35f, 0.85f, 1.0f, 0.22f };
                std::vector<DVec3> marks;
                const double sections = std::max(2.0, p.pilot->tube.sections);
                Nebula::RouteTube::CornerMarks(plan.frames, plan.tubeHalfWidth, plan.frames.back().arcLength / sections, p.pilot->tube.arm, marks);
                std::vector<Vec3> segments;
                segments.reserve(marks.size());
                for (const DVec3& m : marks) segments.push_back(ToFloat(m - eye));
                submitLines(segments, TubeColor);
                segments.clear();
                for (size_t i = 1; i < plan.frames.size(); ++i)
                {
                    segments.push_back(ToFloat(plan.frames[i - 1].position - eye));
                    segments.push_back(ToFloat(plan.frames[i].position - eye));
                }
                submitLines(segments, AxisColor);
            }
            if (plan.predicted.size() > 1 && plan.predictedInside.size() == plan.predicted.size())
            {
                static const float InsideColor[4] = { 0.45f, 1.0f, 0.55f, 0.95f };
                static const float OutsideColor[4] = { 1.0f, 0.55f, 0.2f, 0.95f };
                std::vector<Vec3> inside, outside;
                for (size_t i = 1; i < plan.predicted.size(); ++i)
                {
                    std::vector<Vec3>& out = plan.predictedInside[i - 1] && plan.predictedInside[i] ? inside : outside;
                    out.push_back(ToFloat(plan.predicted[i - 1] - eye));
                    out.push_back(ToFloat(plan.predicted[i] - eye));
                }
                submitLines(inside, InsideColor);
                submitLines(outside, OutsideColor);
            }
        }
    }
}
