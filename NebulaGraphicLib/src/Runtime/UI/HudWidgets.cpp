#include "HudWidgets.h"

#include <algorithm>

namespace NebulaApp
{
    float HudButtonHeight(float dpi) { return ImGui::GetTextLineHeight() + 10.0f * dpi; }
    float HudButtonWidth(const std::string& text, float dpi) { return ImGui::CalcTextSize(text.c_str()).x + 18.0f * dpi; }

    bool HudButton(ImDrawList* list, ImVec2 at, const std::string& text, bool on, HudInput& input, float dpi, const char* tip, float width)
    {
        const float w = width > 0.0f ? width : HudButtonWidth(text, dpi), h = HudButtonHeight(dpi), round = 5.0f * dpi;
        const ImVec2 end(at.x + w, at.y + h);
        const bool over = input.Over(at, end), down = over && ImGui::IsMouseDown(ImGuiMouseButton_Left);
        list->AddRectFilled(at, end, down ? IM_COL32(30, 95, 135, 245) : on ? IM_COL32(40, 120, 165, 235) : over ? IM_COL32(50, 70, 92, 230) : IM_COL32(20, 30, 42, 215), round);
        list->AddRect(at, end, on || over ? IM_COL32(150, 225, 255, 255) : IM_COL32(90, 120, 150, 150), round);
        const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
        list->AddText(ImVec2(at.x + 0.5f * (w - ts.x), at.y + 0.5f * (h - ts.y)), on || over ? IM_COL32(255, 255, 255, 255) : IM_COL32(205, 215, 228, 255), text.c_str());
        if (!over) return false;
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (tip && *tip)
        {
            const ImVec2 size = ImGui::CalcTextSize(tip), screen = ImGui::GetIO().DisplaySize;
            const float pad = 6.0f * dpi;
            const ImVec2 a(std::clamp(at.x + 0.5f * (w - size.x) - pad, pad, std::max(pad, screen.x - size.x - 3.0f * pad)),
                at.y > size.y + 4.0f * pad ? at.y - size.y - 3.0f * pad : end.y + pad);
            // Açıklama göstergelerin üstünde kalır (sonradan çizilenler örtmesin).
            ImDrawList* top = ImGui::GetForegroundDrawList();
            top->AddRectFilled(a, ImVec2(a.x + size.x + 2.0f * pad, a.y + size.y + 2.0f * pad), IM_COL32(6, 12, 20, 245), round);
            top->AddRect(a, ImVec2(a.x + size.x + 2.0f * pad, a.y + size.y + 2.0f * pad), IM_COL32(110, 150, 185, 200), round);
            top->AddText(ImVec2(a.x + pad, a.y + pad), IM_COL32(225, 232, 242, 255), tip);
        }
        return ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    }
}
