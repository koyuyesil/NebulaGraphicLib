#pragma once

// Tel kafes görüntüleyicinin çizim katmanı: malzeme/efekt ayarları, shader sabitleri, GPU mesh önbelleği.
// Sabit düzeni ViewerShaders.h'deki shader ile aynıdır.

#include "../../Engine/Graphics/Mesh/LitMesh.h"
#include "../../Engine/Graphics/Renderer/Renderer.h"
#include "../../Engine/Scene/Scene.h"
#include "../../Engine/Scene/PhysicsMaterialSystem.h"
#include "../../Engine/Graphics/Mesh/PrimitiveMesh.h"
#include "../../Engine/Math/ViewerMath.h"

#include <memory>
#include <string>
#include <vector>

namespace NebulaApp
{
    enum class RenderMode { Wireframe, HiddenLine, Solid, SolidWireframe, XRay, Points, Realistic, Count };
    enum class ColorMode { Flat, HeightGradient, DepthGradient, Rainbow, Position, Count };

    const char* RenderModeName(RenderMode mode);
    const char* ColorModeName(ColorMode mode);

    // Nesnelerin malzeme ve tel kafes efektleri (tüm sahne nesnelerine uygulanır).
    struct EffectSettings
    {
        RenderMode renderMode = RenderMode::Realistic;   // varsayılan: dokulu (PBR) görünüm; V ile diğer kiplere geçilir
        ColorMode colorMode = ColorMode::HeightGradient;
        float lineColor[4] = { 0.0f, 1.0f, 1.0f, 1.0f };
        float gradientColor[4] = { 0.85f, 0.25f, 1.0f, 1.0f };
        float fillColor[4] = { 0.08f, 0.20f, 0.24f, 1.0f };
        float intensity = 1.6f;       // HDR: 1.0 üstü değerler bloom eşiğini aşar

        bool featureEdges = false;    // false: tüm üçgen kenarları görünür; true: düzlemsel köşegenleri gizle
        float creaseAngle = 15.0f;

        bool depthFog = false;        // efektler varsayılan kapalı
        float fogFarVisibility = 0.18f;

        bool pulse = false;
        float pulseSpeed = 0.35f;
        float pulseWidth = 0.07f;
        float pulseStrength = 1.6f;

        float scanlines = 0.0f;       // hologram tarama çizgileri

        bool vertexDots = false;
        float pointSize = 4.0f;
    };

    // Kullanıcının seçtiği renkler sRGB'dir; ışık/karışım/bloom hesapları doğrusal uzayda yapılmalıdır.
    // Dönüşüm: IEC 61966-2-1 (sRGB) ters transfer fonksiyonu. Çıkışta composite shader tekrar sRGB'ye kodlar.
    float SrgbToLinear(float c);

    struct FrameContext
    {
        Mat4 viewProjection;
        // Uzak cisim bölmesi için (PBR): görüş matrisi ve izdüşüm parametreleri.
        Mat4 view;
        float fovYRadians = 0.0f;
        float aspect = 1.0f;
        float farPlane = 0.0f;
        bool orthographic = false;
        float viewportHeight = 1080.0f;   // piksel (yıldızların piksel katı açısı için)
        // Kameraya göreli çizim (Cozzi & Ring §5.4): çizim uzayı = dünya − origin. origin kameranın dünya konumudur
        // (double); view yalnız dönme içerir, cameraPosition çizim uzayındadır (göz orijinde: 0).
        DVec3 origin;
        Vec3 cameraPosition;
        float time = 0.0f;
        const float* background = nullptr; // sRGB
    };

    struct DrawParams
    {
        Mat4 model;
        const float* colorA = nullptr;
        const float* colorB = nullptr;
        ColorMode colorMode = ColorMode::Flat;
        float alpha = 1.0f;
        float intensity = 1.0f;
        bool fog = false;
        float fogNear = 0.0f;
        float fogFar = 1.0f;
        float fogFarVisibility = 1.0f;
        bool lit = false;
        float localMinY = -1.0f;
        float localMaxY = 1.0f;
        bool pulse = false;
        float pulseSpeed = 0.0f;
        float pulseWidth = 0.1f;
        float pulseStrength = 0.0f;
        float scanlines = 0.0f;
        float pointSize = 1.0f;
        bool additiveBackground = false; // eklemeli karışımda sis siyaha doğru solmalı
    };

    Nebula::DrawConstants BuildConstants(const FrameContext& frame, const DrawParams& p);

    // GPU mesh önbelleği: her primitive yalnızca ilk kullanıldığında üretilir ve yüklenir.
    struct PrimitiveEntry
    {
        bool built = false;
        std::string name;
        PrimitiveData data;
        Nebula::Geometry::Bounds bounds;
        std::shared_ptr<Nebula::Mesh> lines;
        std::shared_ptr<Nebula::Mesh> triangles;
        std::shared_ptr<Nebula::Mesh> points;
        std::shared_ptr<Nebula::Mesh> featureLines;
        float featureAngle = -1.0f;
        size_t featureLineCount = 0;

        // Aydınlatılmış (PBR) çizim: konum + normal + UV mesh'i ve kütle özellikleri (ilk istekte üretilir).
        bool litBuilt = false;
        std::shared_ptr<Nebula::Mesh> lit;
        bool litHasUVs = false;
        bool cullBackFaces = false;
        Nebula::Geometry::MassProperties mass;
    };

    class PrimitiveCache
    {
    public:
        PrimitiveCache(Nebula::Renderer& renderer, std::vector<std::shared_ptr<IPrimitiveGenerator>> generators);

        size_t Count() const { return m_entries.size(); }
        const std::string& Name(size_t index) const { return m_entries[index].name; }
        // Ada göre dizin; bulunamazsa -1.
        int Find(const std::string& name) const;
        PrimitiveEntry& Get(size_t index, bool needFeatureLines, float creaseAngle);
        // Get + aydınlatılmış mesh ve kütle özellikleri (normaller 40° kırılma açısıyla).
        PrimitiveEntry& GetLit(size_t index);
        void Clear() { m_entries.clear(); }
        // Dışarıdan gelen mesh (içe aktarılan model). Aynı adda varsa yerine konur (yeniden içe aktarma). Dizin döner.
        int AddMesh(const std::string& name, PrimitiveData data, std::vector<Nebula::SurfaceMaterial> materials = {});
        // Modelin kendi malzemeleri (alt mesh'in material alanı bu dizinin indisidir); yerleşik şekillerde boş.
        const std::vector<Nebula::SurfaceMaterial>& Materials(size_t index) const { return m_materials[index]; }
        // Yerleşik primitif sayısı: bu dizinden sonrakiler içe aktarılmış modellerdir.
        size_t BuiltInCount() const { return m_builtInCount; }

    private:
        Nebula::Renderer& m_renderer;
        std::vector<std::shared_ptr<IPrimitiveGenerator>> m_generators;
        std::vector<PrimitiveEntry> m_entries;
        std::vector<std::vector<Nebula::SurfaceMaterial>> m_materials;
        size_t m_builtInCount = 0;
    };

    // Model matrisi: T · Rz · Ry · Rx · S (sütun vektörü kuralı).
    // Model matrisi çizim uzayında: öteleme = (konum − origin), double'da çıkarılıp float'a çevrilir.
    Mat4 TransformMatrix(const Nebula::TransformComponent& t, const DVec3& origin);
    float MaxAbsScale(const Nebula::TransformComponent& t);

    Nebula::MeshDescription BuildLineMesh(const std::vector<Vec3>& vertices);
    Nebula::MeshDescription BuildGridMesh(float halfExtent, float step);

    // Bir primitive'i seçili görünüm moduyla (tel kafes, gizli çizgi, katı, X-ray, nokta) çizer.
    // tint != nullptr: nesnenin kendi rengi (sRGB, 3 bileşen); ortak çizgi rengi ve renk geçişi yerine kullanılır.
    void SubmitPrimitive(Nebula::Renderer& renderer, const std::shared_ptr<Nebula::Material>& material,
        const FrameContext& frame, const EffectSettings& fx, const PrimitiveEntry& entry, const Mat4& model,
        float fogNear, float fogFar, float dpiScale, const float* tint = nullptr);

    // Kapalı mesh hacmi sorgusu (aydınlatılmış mesh'in kütle özelliklerinden; açık mesh: boş).
    Nebula::MeshVolumeQuery MakeMeshVolumeQuery(PrimitiveCache& meshes);
}
