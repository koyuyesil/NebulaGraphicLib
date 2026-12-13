#pragma once

// Oyun HUD'u (ImGui çizim listesiyle): puan, süre, kontroller, betik göstergeleri ve bitiş bildirimi.

#include "../../Engine/Gameplay/GameplaySystem.h"
#include "../../Engine/Physics/TimeWarp.h"
#include "../../Engine/Scripting/ScriptSystem.h"

#include "imgui.h"

#include <vector>

namespace NebulaApp
{
    // origin: HUD'un sol üst köşesi (sahne görüntüsünün köşesi). exitHint: son satırdaki çıkış yönergesi.
    // scriptHud: betiklerin yazdığı göstergeler (Hud, HudBar); nullptr olabilir.
    // Dönüş: çizilen panellerin sınırı (x0, y0, x1, y1); hiçbir şey çizilmediyse x1 < x0. Diğer katmanlar (HUD işaretleri)
    // bu alandan kaçınır.
    ImVec4 DrawGameHud(ImDrawList* list, ImVec2 origin, const Nebula::GameplayState& state, float dpiScale, const char* exitHint,
        const std::vector<Nebula::ScriptHudItem>* scriptHud = nullptr);

    // Zaman hızlandırma göstergesi: üst ortada kademe (fiziksel / ray), gerçekleşen hız istenenden düşükse o da, kademe
    // düşürme nedeni. 1× ve bildirim yokken çizilmez. size: sahne görüntüsünün boyutu.
    void DrawTimeWarpHud(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::TimeWarp& warp, float dpiScale);
}
