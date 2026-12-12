#pragma once

// Düzenleyici pencereleri (ImGui): Hiyerarşi, Özellikler (inspector), Sahne ayarları, Fizik denetimi.
// Pencereler yüzerdir; konum ve boyutları ImGui ini dosyasında saklanır.

#include "../../Engine/Physics/PhysicsWorld.h"
#include "../../Engine/Scene/ObjectAsset.h"
#include "../../Engine/Scene/Scene.h"
#include "../Rendering/ViewerRendering.h"
#include "OrbitCamera.h"

#include <functional>
#include <string>
#include <vector>

namespace NebulaApp
{
    class ModelLibrary;

    struct EditorSelection
    {
        Nebula::EntityId entity = Nebula::InvalidEntity;
    };

    struct EditorContext
    {
        Nebula::Scene& scene;
        EditorSelection& selection;
        PrimitiveCache& meshes;
        const EffectSettings& effects;
        std::function<void(Nebula::EntityId)> focusEntity;   // kamerayı nesneye odaklar
        // İsteğe bağlı (boşsa ilgili arayüz gizlenir):
        const std::vector<std::string>* scriptClasses = nullptr;   // yüklü betik modülündeki sınıflar
        const ModelLibrary* models = nullptr;                // içe aktarılan modeller (bilgi için)
        std::function<void()> importModel;                          // model içe aktarma iletişim kutusu
        std::function<void(const std::string&)> openScriptClass;    // sınıfın kaynağını Kod penceresinde açar
        std::function<void()> newScript;                            // yeni betik iletişim kutusu
        std::function<void()> buildScripts;                         // derle
        std::function<std::string()> pickTextureFile;               // doku görüntüsü seç (iptal: boş)
        std::function<std::string()> textureError;                  // son doku yükleme hatası
        // Nesne varlıkları ve fiziksel malzemeler (boşsa "Oluştur" menüsü yalnız şekilleri gösterir).
        Nebula::ObjectAssetLibrary* objects = nullptr;
        const Nebula::PhysicalMaterialDatabase* physicalMaterials = nullptr;
        Nebula::MeshVolumeQuery meshVolume;                         // mesh adı → kapalı hacim (m³)
        Nebula::Geometry::Vec3 spawnOffset{ 0, 0, 0 };              // yeni nesnenin yatay konumu (kamera hedefi)
    };

    // Varlığı sahneye ekler (özellikler uygulanır) ve seçer.
    Nebula::EntityId InstantiateObject(EditorContext& context, const Nebula::ObjectAsset& asset);
    // Kapalı mesh hacmi sorgusu (aydınlatılmış mesh'in kütle özelliklerinden; açık mesh: boş).
    Nebula::MeshVolumeQuery MakeMeshVolumeQuery(PrimitiveCache& meshes);

    // Mesh adının arayüzde gösterilen hali (içe aktarılan model: dosya adı).
    std::string MeshDisplayName(const std::string& mesh);

    // Yardım işareti: "(?)" üzerine gelince açıklama gösterir.
    void HelpMarker(const char* text);

    // "Oluştur" menüsünün öğeleri (Hiyerarşi penceresi ve ana menü ortak kullanır). Oluşan nesne seçilir.
    void DrawCreateEntityMenuItems(EditorContext& context);

    // simulationName != nullptr: etkin sahne bir GPU simülasyonudur, düzenleyici nesneleri çizilmez.
    void DrawHierarchyWindow(bool* open, EditorContext& context, const char* simulationName);
    void DrawInspectorWindow(bool* open, EditorContext& context, const char* simulationName);

    // Ortam (arka plan, ızgara), dünya fiziği (yerçekimi, kütleçekimi, zaman adımı) ve editör kamerası.
    void DrawSceneSettingsWindow(bool* open, Nebula::Scene& scene, OrbitCamera& camera, bool editorScene,
        const std::function<void()>& focusSelection);

    enum class PlayAction { None, Play, Pause, Stop, StepOnce, RestartMeasurement };
    // Simülasyon penceresinin düzenleyici sahnesindeki içeriği: oynat/duraklat/durdur ve korunum ölçümleri.
    PlayAction DrawPhysicsControls(const Nebula::Scene& scene, const Nebula::PhysicsWorld& physics, bool playing, bool inPlayMode);
}
