#pragma once

// Yörünge göstergesi: seçili hedefin (Tab), "tümü" kipinde gösterim uzaklığındaki nesnelerin ve harita görünümünde oyuncunun
// aracının yörüngeleri ekranın üstüne, HUD çizgisi olarak çizilir (pencere değil). Koni OrbitPath::AdaptiveConic ile kameraya
// uyarlanmış örneklenir, çift duyarlıkla kameraya göreli perspektif izdüşümüyle ekrana taşınır; yakın düzlemde kırpılır
// (Foley ve ark., "Computer Graphics: Principles and Practice", §6.5.3, homojen kırpma). Sahnedeki 3B çizgiden farkı:
// yakın izdüşümün uzak düzlemi yoktur, Ay ve gezegen yörüngeleri araç yakınındayken de tam görünür.
// Gizli çizgi (Real-Time Rendering 4. bs. §15.4): gök cisminin (küre) arkasında kalan parça soluk çizilir; örtülme gözden
// parçanın orta noktasına giden doğru parçası–küre kesişimiyle analitik bulunur (Ericson, "Real-Time Collision Detection" §5.3.2).

#include "imgui.h"

#include "../../Engine/Orbital/OrbitSelection.h"
#include "../Rendering/ViewerRendering.h"

namespace NebulaApp
{
    void DrawOrbitOverlay(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        const Nebula::OrbitSelection::TargetQuery& query, double simulationTime, float dpiScale);
}
