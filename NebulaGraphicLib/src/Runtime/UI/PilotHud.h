#pragma once

// Pilot yardımcısı HUD'u (oyuncu ve düzenleyicide Oynat): sağ üstte yönelim modu, hedef, yörünge ve plan paneli; sahnede
// hedef çerçevesi, planlı rota çizgisi (iki cisim yayılımı, aracın yolu) ve varış noktası; aracın etrafında ileri (○),
// geri (⊗), hedef ve manevra yön işaretleri (yönler kameraya göre izdüşürülür, seyir küresi işaretleri gibi).

#include "../../Engine/Scene/Scene.h"
#include "../../Engine/Vehicle/PilotAssist.h"
#include "../Rendering/ViewerRendering.h"

#include "imgui.h"

namespace NebulaApp
{
    void DrawPilotHud(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        const Nebula::PilotAssist& pilot, double physicsTime, float dpiScale);
}
