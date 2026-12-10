#pragma once

// Sahne modeli: varlık (entity) + isteğe bağlı bileşenler.
// Yöntem: bileşen tabanlı nesne modeli (Gregory, "Game Engine Architecture", 3. bs., §16.2 "Runtime Object Model
// Architectures", bileşen kompozisyonu). Her bileşen yalnızca veri taşır; davranışı sistemler (fizik, animasyon,
// çizim) her karede sahne üzerinde çalıştırır. Bu katman grafik API'sine ve arayüze bağımlı değildir.

#include "../Geometry/PrimitiveFactory.h"

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace Nebula
{
    using EntityId = uint32_t;
    constexpr EntityId InvalidEntity = 0;

    // Konum (m), Euler açıları (derece, uygulama sırası Z·Y·X) ve ölçek.
    struct TransformComponent
    {
        Geometry::Vec3 position{ 0, 0, 0 };
        Geometry::Vec3 rotationDeg{ 0, 0, 0 };
        Geometry::Vec3 scale{ 1, 1, 1 };
    };

    // Görsel model: mesh kütüphanesinden adla seçilir (ileride dosyadan yüklenen modeller de aynı adla bağlanır).
    struct MeshRendererComponent
    {
        std::string mesh = "Cube";
        bool visible = true;
    };

    // Animasyon (fizik değildir): nesneyi sabit açısal hızla döndürür.
    struct RotatorComponent
    {
        Geometry::Vec3 degreesPerSecond{ 0, 25, 0 };
        bool enabled = true;
    };

    // Rijit cisim (öteleme dinamiği). Birimler SI: kg, m, m/s.
    // Cisim, kütle merkezinde toplanmış bir nokta kütledir; dönme dinamiği ve çarpışma henüz modellenmez.
    struct RigidBodyComponent
    {
        double mass = 1.0;                 // kg
        double velocity[3] = { 0, 0, 0 };  // m/s
        bool useGravity = true;            // sahnenin düzgün yerçekimi alanı (SceneEnvironment::gravity)
        bool mutualGravity = true;         // diğer cisimlerle Newton kütleçekimi (çift yönlü, momentum korunur)
        bool kinematic = false;            // kuvvetlerden etkilenmez; sabit hızla dışarıdan sürülür

        // Fizik sisteminin iç durumu: konum çift duyarlıkla tutulur, Transform'a float olarak yazılır.
        // Transform dışarıdan (editör, oyun kodu) değiştirilirse fizik bir sonraki adımda yeni konumu alır.
        // Hız, kütle ve bayraklar da son yazılan değerle karşılaştırılır: dışarıdan değişiklik enerji ölçümünü sıfırlar.
        double simPosition[3] = { 0, 0, 0 };
        Geometry::Vec3 writtenPosition{ 0, 0, 0 };
        double writtenVelocity[3] = { 0, 0, 0 };
        double writtenMass = 0.0;
        int writtenFlags = -1;
        bool simSynced = false;
    };

    // Görselleştirme: cismin geçtiği yolu çizgi olarak saklar.
    struct TrailComponent
    {
        int maxPoints = 600;
        float minSpacing = 0.02f;           // m: bu kadar ilerlemeden yeni nokta eklenmez
        float color[4] = { 1.0f, 0.75f, 0.3f, 0.8f };
        std::deque<Geometry::Vec3> points;  // çalışma anı verisi
    };

    struct Entity
    {
        EntityId id = InvalidEntity;
        std::string name;
        bool active = true;
        TransformComponent transform;
        std::optional<MeshRendererComponent> meshRenderer;
        std::optional<RotatorComponent> rotator;
        std::optional<RigidBodyComponent> rigidBody;
        std::optional<TrailComponent> trail;
    };

    // Sahnenin dünya ayarları (Unreal "World Settings" / Unity "Lighting + Physics" karşılığı).
    struct SceneEnvironment
    {
        // Ortam
        float background[3] = { 0.015f, 0.02f, 0.035f };   // sRGB
        bool showGrid = true;
        float gridHeight = -1.0f;                          // m
        bool gridFollowsCamera = true;                     // ızgara kamera hedefinin altında kalır (çizgiler dünyaya sabit)
        bool showSelectionAxes = true;

        // Fizik
        double gravity[3] = { 0.0, -9.80665, 0.0 };        // m/s²; standart yerçekimi ivmesi g_n (3. CGPM, 1901)
        bool mutualGravity = true;                         // cisimler arası Newton kütleçekimi
        double fixedTimeStep = 1.0 / 240.0;                // s
        double timeScale = 1.0;
        int maxSubSteps = 32;                              // kare başına en fazla fizik adımı
    };

    class Scene
    {
    public:
        // Newton kütleçekimi sabiti, CODATA 2018 (Tiesinga ve ark. 2021, Rev. Mod. Phys. 93, 025010).
        static constexpr double GravitationalConstant = 6.67430e-11; // m³ kg⁻¹ s⁻²

        std::string name = "Sahne";
        SceneEnvironment environment;

        // Döndürülen referans bir sonraki CreateEntity/Destroy çağrısına kadar geçerlidir.
        Entity& CreateEntity(const std::string& entityName);
        EntityId Duplicate(EntityId id);
        bool Destroy(EntityId id);
        void Clear();

        Entity* Find(EntityId id);
        const Entity* Find(EntityId id) const;

        std::vector<Entity>& Entities() { return m_entities; }
        const std::vector<Entity>& Entities() const { return m_entities; }

    private:
        std::vector<Entity> m_entities;
        EntityId m_nextId = 1;
    };

    // Animasyon sistemi: Rotator bileşenlerini ilerletir.
    void UpdateRotators(Scene& scene, float deltaSeconds);
    // İz sistemi: TrailComponent noktalarını günceller.
    void UpdateTrails(Scene& scene);
    void ClearTrails(Scene& scene);
}
