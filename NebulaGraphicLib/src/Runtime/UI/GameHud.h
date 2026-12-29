#pragma once

// Oyun HUD'u (ImGui çizim listesiyle): puan, süre, kontroller, betik göstergeleri ve bitiş bildirimi.

#include "../../Engine/Gameplay/GameplaySystem.h"
#include "../../Engine/Physics/TimeWarp.h"
#include "../../Engine/Scripting/ScriptSystem.h"
#include "../../Engine/Vehicle/ApsisManeuver.h"

#include "HudWidgets.h"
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
    void DrawTimeWarpHud(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::TimeWarp& warp, float dpiScale,
        const std::string& autopilot = std::string());   // autopilot: süren otonom manevranın özeti (ManeuverSummary)
    // Otonom manevranın tek satırlık özeti: sıradaki yanma, kalan süre, Δv, öngörülen yakın geçiş. Süren manevra yoksa boş.
    std::string ManeuverSummary(const Nebula::ApsisManeuver& maneuver);

    // Üst ortada zaman düğmeleri: yavaşlat, duraklat / devam, hızlandır. Tıklanan eylem döner.
    enum class TimeControl { None, Slower, Pause, Faster };
    TimeControl DrawTimeControls(ImDrawList* list, ImVec2 origin, ImVec2 size, bool paused, HudInput& input, float dpiScale);

    // Görev bitti bildirimi (alt orta; benzetim sürerken): sonuç metni, kendiliğinden duraklamaya kalan süre (s; < 0:
    // duraklatıldı) ve hasNext ise "Sonraki bölüm (N)" düğmesi. Düğmeye tıklanınca true.
    // bottomY: bandın alt kenarı (ekran y; < 0: alttan 48 px). Alttaki göstergelerin (görev yayı) üstünde durması için.
    bool DrawLevelDoneBanner(ImDrawList* list, ImVec2 origin, ImVec2 size, const std::string& detail, bool hasNext, float autoPauseIn,
        float dpiScale, float bottomY, HudInput& input);
}
