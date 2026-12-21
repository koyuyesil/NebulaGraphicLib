#include "SceneView.h"

#include "../Core/Paths.h"
#include "../../Engine/Orbital/OrbitPath.h"
#include "../../Engine/Orbital/RouteTube.h"
#include "../../Engine/Orbital/OrbitTunnel.h"
#include "../../Engine/Orbital/OrbitSelection.h"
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
            if (!e.active || !e.meshRenderer || !e.meshRenderer->visible || !Nebula::LampLit(e)) continue;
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
            if (!e.active || !e.meshRenderer || !e.meshRenderer->visible || !Nebula::LampLit(e)) continue;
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
        // Yörünge çizimi (Orbital/OrbitSelection.h): yalnız seçili hedefin yörüngesi, tam; uydu ve araçta kamera yakınsa
        // tek tünel. Her karede yeniden kurulur: hedef değişince eskisinden hiçbir şey kalmaz.
        // Çizilecek yörüngeler: ayara göre yalnız seçili hedef (oyuncunun aracı değilse) ya da tümü (gök cisimleri ve işaretli
        // nesneler). Seçili hedef "tümü" kipinde de çizilir.
        namespace OSel = Nebula::OrbitSelection;
        std::vector<const Nebula::Entity*> orbitTargets;
        if (p.mapView && scene.environment.celestialFrame)
            if (const Nebula::Entity* own = scene.Find(p.ownVehicle)) orbitTargets.push_back(own);
        if (p.orbitDisplay != OSel::OrbitDisplay::Off && scene.environment.celestialFrame)
        {
            const Nebula::Entity* sel = p.selectedTarget != Nebula::InvalidEntity ? scene.Find(p.selectedTarget) : nullptr;
            if (sel && sel->id != p.ownVehicle) orbitTargets.push_back(sel);
            if (p.orbitDisplay == OSel::OrbitDisplay::All)
                for (const Nebula::Entity& e : scene.Entities())
                    if (OSel::ShownInAll(scene, e, p.ownVehicle) && (!sel || e.id != sel->id)) orbitTargets.push_back(&e);
        }
        bool drawPilotTunnel = false;
        for (const Nebula::Entity* selected : orbitTargets)
        {
        const bool pilotTunnelIsSelected = p.drawTunnels && p.pilot && p.pilot->target == selected->id && p.pilot->TargetOrbit().valid;
        if (selected->active)
        {
            namespace CF = Nebula::CelestialFrame;
            namespace OS = Nebula::OrbitSelection;
            const double jd = CF::JulianDate(scene.environment, p.simulationTime);
            OS::Orbit orbit;
            if (OS::Compute(scene, *selected, jd, orbit))
            {
                const DVec3 origin = orbit.primaryPosition - eye;
                // Tek model (OrbitPath::AdaptiveConic): düzleme sabit açı ızgarası, kameraya uyarlanmış ikiye bölme
                // (sehim < 4·10⁻⁴ × uzaklık); köşeler yörüngede sabit kalır, çizgi titremez. Elips tam kapalı.
                const double cameraRel[3] = { -origin.x, -origin.y, -origin.z };
                const int segments = selected->orbitLine ? std::max(selected->orbitLine->segments, 8) : 256;
                std::vector<Nebula::OrbitPath::Point> conic;
                if (Nebula::OrbitPath::AdaptiveConic(orbit.gm, orbit.r, orbit.v, segments, orbit.maxRadius, cameraRel, 4e-4, conic))
                {
                    std::vector<Vec3> segmentsList;
                    segmentsList.reserve(conic.size() * 2);
                    for (size_t i = 1; i < conic.size(); ++i)
                    {
                        segmentsList.push_back(ToFloat(DVec3{ conic[i - 1].x, conic[i - 1].y, conic[i - 1].z } + origin));
                        segmentsList.push_back(ToFloat(DVec3{ conic[i].x, conic[i].y, conic[i].z } + origin));
                    }
                    if (!segmentsList.empty())
                    {
                        // Renk: hedefin OrbitLineComponent'i; yoksa türe göre (gök cismi yeşil, yapay mavi, araç turuncu).
                        float color[4] = { 1.0f, 0.8f, 0.4f, 0.55f };
                        if (selected->orbitLine) std::copy(selected->orbitLine->color, selected->orbitLine->color + 4, color);
                        else if (orbit.kind == OS::TargetKind::Planet || orbit.kind == OS::TargetKind::NaturalSatellite)
                        { color[0] = 0.4f; color[1] = 1.0f; color[2] = 0.6f; }
                        else if (orbit.kind == OS::TargetKind::ArtificialSatellite) { color[0] = 0.45f; color[1] = 0.75f; color[2] = 1.0f; }
                        auto mesh = renderer.CreateMesh(BuildLineMesh(segmentsList));
                        DrawParams d;
                        d.colorA = color;
                        d.alpha = color[3];
                        renderer.Submit(mesh, m_material, BuildConstants(p.frame, d), { Nebula::DepthMode::TestOnly, Nebula::BlendMode::Alpha, false });
                        // Cismin arkasında kalan kısım soluk (gizli çizgi gösterimi; DepthMode::Occluded): çizgi kesilmez.
                        d.alpha *= HiddenLineAlpha;
                        renderer.Submit(mesh, m_material, BuildConstants(p.frame, d), { Nebula::DepthMode::Occluded, Nebula::BlendMode::Alpha, false });

                        const DVec3 toTarget = selected->transform.position - eye;
                        const double cameraDistance = std::sqrt(toTarget.x * toTarget.x + toTarget.y * toTarget.y + toTarget.z * toTarget.z);
                        if (!p.drawTunnels) {}
                        else if (orbit.tunnel && pilotTunnelIsSelected)
                            drawPilotTunnel = OS::CameraIsNear(cameraDistance, p.pilot->TargetOrbit().halfWidth);   // pilot hedef tüneli (aşağıda)
                        else if (orbit.tunnel && OS::CameraIsNear(cameraDistance, OS::TunnelHalfWidth(*selected)))
                        {
                            const CF::FrameState f = CF::FrameAt(scene.environment, jd);
                            const double* R = f.toLocal;
                            double ri[3], vi[3];
                            for (int k = 0; k < 3; ++k)
                            {
                                ri[k] = R[k] * orbit.r[0] + R[3 + k] * orbit.r[1] + R[6 + k] * orbit.r[2];
                                vi[k] = R[k] * orbit.v[0] + R[3 + k] * orbit.v[1] + R[6 + k] * orbit.v[2];
                            }
                            const double halfWidth = OS::TunnelHalfWidth(*selected);
                            Nebula::OrbitTunnel::Tunnel tunnel;
                            if (Nebula::OrbitTunnel::Build(orbit.gm, ri, vi, p.simulationTime, halfWidth, tunnel))
                            {
                                const DVec3 c = orbit.primaryPosition;
                                const DVec3 rel = eye - c;
                                const double cameraInertial[3] = { R[0] * rel.x + R[3] * rel.y + R[6] * rel.z,
                                    R[1] * rel.x + R[4] * rel.y + R[7] * rel.z, R[2] * rel.x + R[5] * rel.y + R[8] * rel.z };
                                Nebula::OrbitTunnel::Settings settings;
                                settings.halfWidth = halfWidth;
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
                                for (int pass = 0; pass < 2; ++pass)
                                {
                                    addInertialSegments(pass == 0 ? beams : marks, tunnelLines);
                                    if (tunnelLines.empty()) continue;
                                    auto tube = renderer.CreateMesh(BuildLineMesh(tunnelLines));
                                    DrawParams td;
                                    td.colorA = color;
                                    td.alpha = color[3] * (pass == 0 ? 0.45f : 1.0f);
                                    renderer.Submit(tube, m_material, BuildConstants(p.frame, td), { Nebula::DepthMode::TestOnly, Nebula::BlendMode::Alpha, false });
                                    td.alpha *= HiddenLineAlpha;
                                    renderer.Submit(tube, m_material, BuildConstants(p.frame, td), { Nebula::DepthMode::Occluded, Nebula::BlendMode::Alpha, false });
                                }
                            }
                        }
                    }
                }
            }
        }

        }

        // Rota tüneli (Orbital/RouteTube.h): önerilen yolun kare kesitli tüneli yalnız köşe L işaretleriyle; sapma yolu
        // (itkisiz öngörü) tünel içinde yeşil, dışında turuncu. Geometri CPU'da üretilir, çizim izlerle aynı çizgi yolundan.
        if (p.pilot && p.drawTunnels)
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
            if (const Nebula::OrbitTunnel::Tunnel& ot = p.pilot->TargetOrbit(); ot.valid && drawPilotTunnel && scene.environment.celestialFrame)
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
