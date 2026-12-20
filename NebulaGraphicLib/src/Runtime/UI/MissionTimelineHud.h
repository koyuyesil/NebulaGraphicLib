#pragma once

// Görev zaman çizelgesi yayı (canlı yayın göstergesi): ekranın altında geniş, sığ bir yay; üzerinde aşamalar nokta olarak,
// "şimdi" sabit bir noktada, yay zamanla akar. Geçilmiş ve başarılı aşama yeşil (✓), plandan sapmalı sarı, kaçırılmış
// kırmızı (✕), yalnız zamanı geçen (algılayıcısız) gri; bekleyen boş daire. Altta T+ süresi ve sıradaki aşamaya kalan.

#include "../../Engine/Gameplay/MissionTimeline.h"

#include <imgui.h>

namespace NebulaApp
{
    struct MissionTimelineView
    {
        double span = 0.0;   // yayın kapsadığı süre (s), yumuşatılmış
    };

    // Döndürülen: göstergenin üst kenarı (ekran y); çizilmediyse size.y.
    float DrawMissionTimeline(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::MissionTimeline& timeline, double met,
        MissionTimelineView& view, float dt, float dpiScale);
    // Yayın kapladığı alanın üst kenarı (y): sahne işaretleri bunun üstünde kalır (DrawSceneMarkers bottomLimit).
    float MissionTimelineTop(ImVec2 origin, ImVec2 size, float dpiScale);
}
