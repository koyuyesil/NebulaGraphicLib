#pragma once

// Düzenleyici pencereleri (ImGui): Hiyerarşi, Özellikler (inspector), Sahne ayarları, Fizik denetimi.
// Pencereler yüzerdir; konum ve boyutları ImGui ini dosyasında saklanır.

#include "../../Engine/Physics/PhysicsWorld.h"
#include "../../Engine/Scene/Scene.h"
#include "../Rendering/ViewerRendering.h"
#include "OrbitCamera.h"

#include <functional>

namespace NebulaApp
{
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
    };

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
