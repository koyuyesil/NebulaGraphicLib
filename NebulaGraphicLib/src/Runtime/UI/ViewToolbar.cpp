#include "ViewToolbar.h"

#include "../../Engine/Control/KeyLayout.h"

namespace NebulaApp
{
    ToolbarAction DrawViewToolbar(ImDrawList* list, ImVec2 size, const ToolbarState& s, HudInput& input, float dpi)
    {
        using Nebula::GameAction;
        const auto key = [](GameAction a) { return Nebula::KeyLayout::KeysText(a); };
        ToolbarAction chosen = ToolbarAction::None;
        const float gap = 4.0f * dpi, margin = 10.0f * dpi, h = HudButtonHeight(dpi);
        struct Item { std::string text, tip; bool on; ToolbarAction action; };
        // Satır sağa yaslı; row 0 en altta.
        const auto drawRow = [&](int row, const std::vector<Item>& items) {
            float w = -gap;
            for (const Item& i : items) w += HudButtonWidth(i.text, dpi) + gap;
            float x = size.x - margin - w;
            const float y = size.y - margin - h - float(row) * (h + gap);
            for (const Item& i : items)
            {
                if (HudButton(list, ImVec2(x, y), i.text, i.on, input, dpi, i.tip.c_str())) chosen = i.action;
                x += HudButtonWidth(i.text, dpi) + gap;
            }
        };
        std::vector<Item> views;
        if (s.celestial)
        {
            views.push_back({ "Harita", (s.map ? "Haritadan çık (" : "Yörünge haritası (") + key(GameAction::Map) + ")", s.map, ToolbarAction::Map });
            views.push_back({ "Gök", "Gök haritası (" + key(GameAction::SkyMap) + ")", s.skyMap, ToolbarAction::SkyMap });
        }
        views.push_back({ "Tuşlar", "Tuş düzeni (" + key(GameAction::KeyHelp) + ")", false, ToolbarAction::KeyHelp });
        drawRow(0, views);
        if (s.celestial && !s.skyMap)
        {
            const char* orbits = s.orbits == "off" ? "Yörünge: kapalı" : s.orbits == "all" ? "Yörünge: tümü" : "Yörünge: seçili";
            drawRow(1, { { orbits, "Hangi yörünge çizgileri çizilsin", s.orbits != "off", ToolbarAction::Orbits } });
            drawRow(2, { { "-", "Daha yakını göster (" + key(GameAction::RangeDown) + ")", false, ToolbarAction::RangeDown },
                { s.range, "Gösterim uzaklığı: bundan uzaktaki nesneler işaretlenmez", false, ToolbarAction::None },
                { "+", "Daha uzağı göster (" + key(GameAction::RangeUp) + ")", false, ToolbarAction::RangeUp } });
        }
        return chosen;
    }
}
