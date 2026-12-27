#pragma once

// Harita görünümünün göstergeleri (F3; Camera/MapView): rota öngörüsü çizgisi ve odak çubuğu.
//  - Rota (Physics/TrajectoryForecast): ayrılış, bir cismin yanından geçiş ve dönüş ayrı renkte; en yakın nokta, cismin o andaki yeri ve
//    oraya giden yolu işaretlenir. Kamera yanından geçilen cisme odaklıysa çizgi o cisme göre (eylemsiz eksenli, cisimle taşınan çerçeve)
//    çizilir: geçişin hiperbolü cismin çevresinde görünür. Diğer odaklarda merkez cisme göredir.
//  - Odak çubuğu: sahnedeki gök cisimleri, araç ve hedef; tıklayarak ya da PageUp / PageDown ile seçilir.

#include "imgui.h"

#include "../../Engine/Physics/TrajectoryForecast.h"
#include "../Camera/MapView.h"
#include "../Rendering/ViewerRendering.h"

namespace NebulaApp
{
    void DrawTrajectoryForecast(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        const Nebula::TrajectoryForecast& forecast, Nebula::EntityId focusBody, double simulationTime, float dpi);

    // bottomY: çubuğun alt sınırı (< 0: ekranın altı). Seçim yapıldıysa true ve chosen (InvalidEntity: yörünge). hovering: fare çubukta.
    bool DrawMapFocusBar(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const std::vector<Nebula::EntityId>& options,
        const MapViewState& state, float dpi, float bottomY, Nebula::EntityId& chosen, bool& hovering);
    // Ekrandaki noktaya en yakın seçenek (cismin diski ya da 14 piksel çevresi); yoksa InvalidEntity.
    Nebula::EntityId PickMapBody(ImVec2 at, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        const std::vector<Nebula::EntityId>& options, float dpi);
}
