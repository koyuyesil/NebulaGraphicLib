#include "ViewerRendering.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    const char* RenderModeName(RenderMode mode)
    {
        switch (mode)
        {
        case RenderMode::Wireframe: return "Tel kafes (Wireframe)";
        case RenderMode::HiddenLine: return "Gizli çizgi (Hidden line)";
        case RenderMode::Solid: return "Katı (gölgeli)";
        case RenderMode::SolidWireframe: return "Katı + tel kafes";
        case RenderMode::XRay: return "X-Ray (eklemeli)";
        case RenderMode::Points: return "Noktalar";
        case RenderMode::Realistic: return "Gerçekçi (PBR, gölgeli)";
        default: return "?";
        }
    }

    const char* ColorModeName(ColorMode mode)
    {
        switch (mode)
        {
        case ColorMode::Flat: return "Düz renk";
        case ColorMode::HeightGradient: return "Yükseklik gradyanı";
        case ColorMode::DepthGradient: return "Derinlik gradyanı";
        case ColorMode::Rainbow: return "Gökkuşağı (animasyonlu)";
        case ColorMode::Position: return "Konum renkleri (RGB)";
        default: return "?";
        }
    }

    float SrgbToLinear(float c)
    {
        return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
    }

    namespace
    {
        class ViewerConstants
        {
        public:
            Nebula::DrawConstants value{};

            void SetMatrix(int slot, const Mat4& m) { std::copy(m.m, m.m + 16, value.data.begin() + slot * 4); }
            void SetVec4(int slot, float x, float y, float z, float w)
            {
                float* p = value.data.data() + slot * 4;
                p[0] = x; p[1] = y; p[2] = z; p[3] = w;
            }
            // sRGB renk alır, doğrusal olarak yazar (alfa doğrusaldır, dönüştürülmez).
            void SetColor(int slot, const float* c, float alphaOverride = -1.0f)
            {
                SetVec4(slot, SrgbToLinear(c[0]), SrgbToLinear(c[1]), SrgbToLinear(c[2]), alphaOverride >= 0.0f ? alphaOverride : c[3]);
            }
        };
    }

    Nebula::DrawConstants BuildConstants(const FrameContext& frame, const DrawParams& p)
    {
        ViewerConstants c;
        c.SetMatrix(0, frame.viewProjection * p.model);
        c.SetMatrix(4, p.model);
        c.SetColor(8, p.colorA);
        c.SetColor(9, p.colorB ? p.colorB : p.colorA);
        c.SetVec4(10, static_cast<float>(p.colorMode), frame.time, p.intensity, p.alpha);
        c.SetVec4(11, p.fog ? 1.0f : 0.0f, p.fogNear, p.fogFar, p.fogFarVisibility);
        if (p.additiveBackground || !frame.background) c.SetVec4(12, 0, 0, 0, 0);
        else c.SetColor(12, frame.background, 1.0f);
        c.SetVec4(13, p.pulse ? 1.0f : 0.0f, p.pulseSpeed, p.pulseWidth, p.pulseStrength);
        c.SetVec4(14, p.localMinY, p.localMaxY, p.lit ? 1.0f : 0.0f, p.pointSize);
        c.SetVec4(15, frame.cameraPosition.x, frame.cameraPosition.y, frame.cameraPosition.z, p.scanlines);
        return c.value;
    }

    PrimitiveCache::PrimitiveCache(Nebula::Renderer& renderer, std::vector<std::shared_ptr<IPrimitiveGenerator>> generators)
        : m_renderer(renderer), m_generators(std::move(generators)), m_entries(m_generators.size()), m_materials(m_generators.size())
    {
        for (size_t i = 0; i < m_generators.size(); ++i) m_entries[i].name = m_generators[i]->Name();
        m_builtInCount = m_generators.size();
    }

    namespace
    {
        // Hazır veriyi döndüren üretici (içe aktarılan modeller).
        class DataGenerator final : public IPrimitiveGenerator
        {
        public:
            DataGenerator(std::string name, PrimitiveData data) : m_name(std::move(name)), m_data(std::move(data)) {}
            std::string Name() const override { return m_name; }
            PrimitiveData Generate() const override { return m_data; }

        private:
            std::string m_name;
            PrimitiveData m_data;
        };
    }

    int PrimitiveCache::AddMesh(const std::string& name, PrimitiveData data, std::vector<Nebula::SurfaceMaterial> materials)
    {
        auto generator = std::make_shared<DataGenerator>(name, std::move(data));
        const int existing = Find(name);
        if (existing >= 0)
        {
            m_generators[static_cast<size_t>(existing)] = generator;
            m_entries[static_cast<size_t>(existing)] = PrimitiveEntry{};
            m_entries[static_cast<size_t>(existing)].name = name;
            m_materials[static_cast<size_t>(existing)] = std::move(materials);
            return existing;
        }
        m_generators.push_back(generator);
        m_entries.emplace_back();
        m_entries.back().name = name;
        m_materials.push_back(std::move(materials));
        return static_cast<int>(m_entries.size() - 1);
    }

    int PrimitiveCache::Find(const std::string& name) const
    {
        for (size_t i = 0; i < m_entries.size(); ++i) if (m_entries[i].name == name) return static_cast<int>(i);
        return -1;
    }

    PrimitiveEntry& PrimitiveCache::Get(size_t index, bool needFeatureLines, float creaseAngle)
    {
        PrimitiveEntry& e = m_entries[index];
        if (!e.built)
        {
            e.data = m_generators[index]->Generate();
            e.bounds = Nebula::Geometry::ComputeBounds(e.data);
            Nebula::Geometry::PrimitiveBuildOptions lineOptions{};
            lineOptions.wireframe = true;
            Nebula::Geometry::PrimitiveBuildOptions triOptions{};
            triOptions.wireframe = false;
            Nebula::Geometry::PrimitiveBuildOptions pointOptions{};
            pointOptions.asPoints = true;
            if (!e.data.pointCloud)
            {
                e.lines = m_renderer.CreateMesh(Nebula::Geometry::BuildMeshDescription(e.data, lineOptions));
                e.triangles = m_renderer.CreateMesh(Nebula::Geometry::BuildMeshDescription(e.data, triOptions));
            }
            e.points = m_renderer.CreateMesh(Nebula::Geometry::BuildMeshDescription(e.data, pointOptions));
            e.built = true;
        }
        if (needFeatureLines && !e.data.pointCloud && std::fabs(e.featureAngle - creaseAngle) > 0.01f)
        {
            PrimitiveData edgeData = e.data;
            edgeData.lines = Nebula::Geometry::ExtractFeatureEdges(e.data, creaseAngle);
            e.featureLineCount = edgeData.lines.size() / 2;
            Nebula::Geometry::PrimitiveBuildOptions lineOptions{};
            lineOptions.wireframe = true;
            e.featureLines = m_renderer.CreateMesh(Nebula::Geometry::BuildMeshDescription(edgeData, lineOptions));
            e.featureAngle = creaseAngle;
        }
        return e;
    }

    PrimitiveEntry& PrimitiveCache::GetLit(size_t index)
    {
        PrimitiveEntry& e = Get(index, false, 0.0f);
        if (!e.litBuilt)
        {
            e.litBuilt = true;
            if (!e.data.pointCloud && !e.data.triangles.empty())
            {
                Nebula::Geometry::PreparedLitMesh prepared = Nebula::Geometry::PrepareLitMesh(e.data, 40.0f);
                e.lit = m_renderer.CreateMesh(prepared.mesh);
                e.litHasUVs = prepared.info.hasUVs;
                e.cullBackFaces = prepared.cullBackFaces;
                e.mass = prepared.mass;
            }
        }
        return e;
    }

    Mat4 TransformMatrix(const Nebula::TransformComponent& t, const DVec3& origin)
    {
        constexpr float DegToRad = 3.14159265358979323846f / 180.0f;
        return Mat4::Translation(ToFloat(t.position - origin))
            * Mat4::RotationZ(t.rotationDeg.z * DegToRad)
            * Mat4::RotationY(t.rotationDeg.y * DegToRad)
            * Mat4::RotationX(t.rotationDeg.x * DegToRad)
            * Mat4::Scale(t.scale);
    }

    float MaxAbsScale(const Nebula::TransformComponent& t)
    {
        return std::max({ std::fabs(t.scale.x), std::fabs(t.scale.y), std::fabs(t.scale.z) });
    }

    Nebula::MeshDescription BuildLineMesh(const std::vector<Vec3>& vertices)
    {
        Nebula::MeshDescription m;
        m.layout = { { Nebula::VertexAttributeSemantic::Position, 0, 0, 3 } };
        m.vertexStrideBytes = 3 * sizeof(float);
        m.topology = Nebula::PrimitiveTopology::Lines;
        for (uint32_t i = 0; i < vertices.size(); ++i)
        {
            m.vertices.insert(m.vertices.end(), { vertices[i].x, vertices[i].y, vertices[i].z });
            m.indices.push_back(i);
        }
        return m;
    }

    Nebula::MeshDescription BuildGridMesh(float halfExtent, float step)
    {
        std::vector<Vec3> v;
        const int count = static_cast<int>(halfExtent / step);
        for (int i = -count; i <= count; ++i)
        {
            const float t = i * step;
            v.push_back({ t, 0, -halfExtent }); v.push_back({ t, 0, halfExtent });
            v.push_back({ -halfExtent, 0, t }); v.push_back({ halfExtent, 0, t });
        }
        return BuildLineMesh(v);
    }

    void SubmitPrimitive(Nebula::Renderer& renderer, const std::shared_ptr<Nebula::Material>& material,
        const FrameContext& frame, const EffectSettings& fx, const PrimitiveEntry& entry, const Mat4& model,
        float fogNear, float fogFar, float dpiScale, const float* tint)
    {
        // Nesne rengi: çizgiler ve katı dolgu bu renkte; katı + tel kafes modunda dolgu aynı rengin koyusudur.
        float lineColor[4] = { fx.lineColor[0], fx.lineColor[1], fx.lineColor[2], fx.lineColor[3] };
        float fillColor[4] = { fx.fillColor[0], fx.fillColor[1], fx.fillColor[2], fx.fillColor[3] };
        if (tint)
        {
            for (int k = 0; k < 3; ++k) { lineColor[k] = tint[k]; fillColor[k] = tint[k] * 0.3f; }
            lineColor[3] = fillColor[3] = 1.0f;
        }
        DrawParams base;
        base.model = model;
        base.colorA = lineColor;
        base.colorB = tint ? lineColor : fx.gradientColor;
        base.colorMode = tint ? ColorMode::Flat : fx.colorMode;
        base.intensity = fx.intensity;
        base.fog = fx.depthFog;
        base.fogNear = fogNear;
        base.fogFar = fogFar;
        base.fogFarVisibility = fx.fogFarVisibility;
        base.localMinY = entry.bounds.min.y;
        base.localMaxY = entry.bounds.max.y;
        base.pulse = fx.pulse;
        base.pulseSpeed = fx.pulseSpeed;
        base.pulseWidth = fx.pulseWidth;
        base.pulseStrength = fx.pulseStrength;
        base.scanlines = fx.scanlines;
        base.pointSize = fx.pointSize * dpiScale;

        const std::shared_ptr<Nebula::Mesh>& lineMesh = (fx.featureEdges && entry.featureLines) ? entry.featureLines : entry.lines;
        const RenderMode mode = entry.data.pointCloud ? RenderMode::Points : fx.renderMode;
        const bool xray = mode == RenderMode::XRay;

        auto submitFill = [&](const float* color, bool lit, bool useColorMode) {
            DrawParams p = base;
            p.colorA = color;
            p.colorB = useColorMode ? base.colorB : (lit ? lineColor : color);
            p.colorMode = useColorMode ? base.colorMode : ColorMode::Flat;
            p.lit = lit;
            p.pulse = lit && fx.pulse;
            p.scanlines = lit ? fx.scanlines : 0.0f;
            p.fog = lit && fx.depthFog;
            renderer.Submit(entry.triangles, material, BuildConstants(frame, p), { Nebula::DepthMode::TestWrite, Nebula::BlendMode::Opaque, true });
        };

        auto submitLines = [&](Nebula::DepthMode depth, Nebula::BlendMode blend) {
            DrawParams p = base;
            p.additiveBackground = blend == Nebula::BlendMode::Additive;
            renderer.Submit(lineMesh, material, BuildConstants(frame, p), { depth, blend, false });
        };

        switch (mode)
        {
        case RenderMode::Wireframe:
            submitLines(Nebula::DepthMode::TestWrite, Nebula::BlendMode::Alpha);
            break;
        case RenderMode::HiddenLine:
        {
            const float bg[4] = { frame.background[0], frame.background[1], frame.background[2], 1.0f };
            submitFill(bg, false, false);
            submitLines(Nebula::DepthMode::TestWrite, Nebula::BlendMode::Alpha);
            break;
        }
        case RenderMode::Realistic: // PBR çizicisinin çizemediği mesh'ler için katı görünüm
        case RenderMode::Solid:
            // Yalnız çizgiden oluşan mesh'in (ızgara düzlemi, çember) doldurulacak yüzeyi yoktur: çizgileri çizilir.
            if (entry.data.triangles.empty()) { submitLines(Nebula::DepthMode::TestWrite, Nebula::BlendMode::Alpha); break; }
            submitFill(lineColor, true, true);
            break;
        case RenderMode::SolidWireframe:
            submitFill(fillColor, true, false);
            submitLines(Nebula::DepthMode::TestWrite, Nebula::BlendMode::Alpha);
            break;
        case RenderMode::XRay:
        {
            DrawParams p = base;
            p.alpha = 0.07f;
            p.fog = false;
            p.additiveBackground = true;
            renderer.Submit(entry.triangles, material, BuildConstants(frame, p), { Nebula::DepthMode::Disabled, Nebula::BlendMode::Additive, false });
            submitLines(Nebula::DepthMode::Disabled, Nebula::BlendMode::Additive);
            break;
        }
        case RenderMode::Points:
        default:
        {
            DrawParams p = base;
            renderer.Submit(entry.points, material, BuildConstants(frame, p), { Nebula::DepthMode::TestWrite, Nebula::BlendMode::Alpha, false });
            break;
        }
        }

        if (fx.vertexDots && mode != RenderMode::Points)
        {
            static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
            DrawParams p = base;
            p.colorA = white;
            p.colorMode = ColorMode::Flat;
            p.pulse = false;
            p.additiveBackground = xray;
            renderer.Submit(entry.points, material, BuildConstants(frame, p),
                { xray ? Nebula::DepthMode::Disabled : Nebula::DepthMode::TestOnly, Nebula::BlendMode::Alpha, false });
        }
    }

    Nebula::MeshVolumeQuery MakeMeshVolumeQuery(PrimitiveCache& meshes)
    {
        return [&meshes](const std::string& mesh) -> std::optional<double> {
            const int index = meshes.Find(mesh);
            if (index < 0) return std::nullopt;
            const Nebula::Geometry::MassProperties& m = meshes.GetLit(static_cast<size_t>(index)).mass;
            if (!m.valid) return std::nullopt;
            return std::fabs(m.volume);
        };
    }

}
