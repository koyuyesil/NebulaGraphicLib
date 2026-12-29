#pragma once

// Görünüm araç çubuğu (sağ alt): gösterim uzaklığı, yörünge çizgileri, harita, gök haritası ve tuş düzeni. Her düğme aynı işi yapan
// tuşun adını da gösterir; eylemi oyuncu programı uygular (tuşla aynı yol).

#include "HudWidgets.h"

#include <string>
#include <vector>

namespace NebulaApp
{
    enum class ToolbarAction { None, RangeDown, RangeUp, Orbits, Map, SkyMap, KeyHelp };

    struct ToolbarState
    {
        std::string range;           // gösterim uzaklığı metni
        std::string orbits;          // yörünge çizgileri: "off", "selected", "all"
        bool celestial = true;       // sahnede gök işaretleri var (yoksa yalnız tuş düzeni)
        bool map = false, skyMap = false;
    };

    ToolbarAction DrawViewToolbar(ImDrawList* list, ImVec2 size, const ToolbarState& state, HudInput& input, float dpi);
}
