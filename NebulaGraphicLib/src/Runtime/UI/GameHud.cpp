#include "GameHud.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace NebulaApp
{
    ImVec4 DrawGameHud(ImDrawList* list, ImVec2 origin, const Nebula::GameplayState& g, float dpiScale, const char* exitHint,
        const std::vector<Nebula::ScriptHudItem>* scriptHud)
    {
        const float pad = 8.0f * dpiScale;
        const float lineHeight = ImGui::GetTextLineHeightWithSpacing();
        const float rounding = 6.0f * dpiScale;
        float y = origin.y + 10.0f * dpiScale;
        const float x = origin.x + 10.0f * dpiScale;
        ImVec4 bounds(x, y, x - 1.0f, y);
        auto grow = [&](ImVec2 a, ImVec2 b) {
            if (bounds.z < bounds.x) bounds = ImVec4(a.x, a.y, b.x, b.y);
            else bounds = ImVec4(std::min(bounds.x, a.x), std::min(bounds.y, a.y), std::max(bounds.z, b.x), std::max(bounds.w, b.y));
        };

        // Oyuncu / toplama satırları yalnız ilgili bileşenler varken.
        std::vector<std::pair<std::string, ImU32>> lines;
        if (g.totalPickups > 0 || g.player != Nebula::InvalidEntity)
        {
            char line[160];
            if (g.totalPickups > 0)
                std::snprintf(line, sizeof(line), "Halka %d / %d    Puan %d    Süre %.1f s%s", g.collected, g.totalPickups, g.score, g.time,
                    g.grounded ? "" : "    (havada)");
            else
                std::snprintf(line, sizeof(line), "Puan %d    Süre %.1f s%s", g.score, g.time, g.grounded ? "" : "    (havada)");
            lines.emplace_back(line, IM_COL32(255, 220, 90, 255));
            std::string hint = "WASD / oklar / sol çubuk: hareket   Boşluk / A: zıpla";
            if (exitHint && exitHint[0]) hint += std::string("   ") + exitHint;
            lines.emplace_back(hint, IM_COL32(200, 200, 200, 255));
        }
        else if (exitHint && exitHint[0])
            lines.emplace_back(exitHint, IM_COL32(200, 200, 200, 220));

        if (!lines.empty())
        {
            float width = 0.0f;
            for (const auto& l : lines) width = std::max(width, ImGui::CalcTextSize(l.first.c_str()).x);
            const ImVec2 a(x, y), b(x + width + 2.0f * pad, y + lines.size() * lineHeight + 2.0f * pad);
            list->AddRectFilled(a, b, IM_COL32(0, 0, 0, 150), rounding);
            grow(a, b);
            for (size_t i = 0; i < lines.size(); ++i) list->AddText(ImVec2(a.x + pad, a.y + pad + i * lineHeight), lines[i].second, lines[i].first.c_str());
            y = b.y + 8.0f * dpiScale;
        }

        // Betik göstergeleri: "etiket   değer" ve isteğe bağlı çubuk.
        if (scriptHud && !scriptHud->empty())
        {
            float labelWidth = 0.0f, valueWidth = 0.0f;
            for (const Nebula::ScriptHudItem& h : *scriptHud)
            {
                labelWidth = std::max(labelWidth, ImGui::CalcTextSize(h.label.c_str()).x);
                valueWidth = std::max(valueWidth, ImGui::CalcTextSize(h.text.c_str()).x);
            }
            const float barWidth = 120.0f * dpiScale;
            const float gap = 14.0f * dpiScale;
            const float width = labelWidth + gap + std::max(valueWidth, barWidth);
            const ImVec2 a(x, y), b(x + width + 2.0f * pad, y + scriptHud->size() * lineHeight + 2.0f * pad);
            list->AddRectFilled(a, b, IM_COL32(0, 0, 0, 150), rounding);
            grow(a, b);
            for (size_t i = 0; i < scriptHud->size(); ++i)
            {
                const Nebula::ScriptHudItem& h = (*scriptHud)[i];
                const float ly = a.y + pad + i * lineHeight;
                list->AddText(ImVec2(a.x + pad, ly), IM_COL32(170, 180, 195, 255), h.label.c_str());
                const float vx = a.x + pad + labelWidth + gap;
                if (h.bar >= 0.0f)
                {
                    const float bh = lineHeight * 0.45f, by = ly + (lineHeight - bh) * 0.5f - 1.0f;
                    list->AddRectFilled(ImVec2(vx, by), ImVec2(vx + barWidth, by + bh), IM_COL32(255, 255, 255, 40), bh * 0.5f);
                    const ImU32 fill = h.bar < 0.15f ? IM_COL32(240, 80, 60, 255) : (h.bar < 0.35f ? IM_COL32(240, 190, 60, 255) : IM_COL32(80, 200, 120, 255));
                    if (h.bar > 0.0f) list->AddRectFilled(ImVec2(vx, by), ImVec2(vx + barWidth * h.bar, by + bh), fill, bh * 0.5f);
                    if (!h.text.empty()) list->AddText(ImVec2(vx + barWidth + gap * 0.5f, ly), IM_COL32(255, 255, 255, 255), h.text.c_str());
                }
                else list->AddText(ImVec2(vx, ly), IM_COL32(255, 255, 255, 255), h.text.c_str());
            }
            y = b.y + 8.0f * dpiScale;
        }

        // Bitiş bildirimi
        if (g.finished || g.failed)
        {
            char done[256];
            std::snprintf(done, sizeof(done), "%s  %s  (%.1f s)", g.finished ? "Görev tamamlandı." : "Görev başarısız.", g.message.c_str(), g.time);
            const ImVec2 size = ImGui::CalcTextSize(done);
            const ImVec2 c(x, y);
            list->AddRectFilled(c, ImVec2(c.x + size.x + 2.0f * pad, c.y + size.y + 2.0f * pad),
                g.finished ? IM_COL32(20, 90, 40, 220) : IM_COL32(110, 30, 25, 220), rounding);
            list->AddText(ImVec2(c.x + pad, c.y + pad), IM_COL32(255, 255, 255, 255), done);
            grow(c, ImVec2(c.x + size.x + 2.0f * pad, c.y + size.y + 2.0f * pad));
        }
        return bounds;
    }

    void DrawTimeWarpHud(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::TimeWarp& warp, float dpiScale)
    {
        if (warp.Level() == 0 && warp.Notice().empty()) return;
        std::vector<std::pair<std::string, ImU32>> lines;
        char text[128];
        std::snprintf(text, sizeof(text), "Zaman ×%.0f  %s", warp.Rate(), warp.OnRails() ? "(ray: Kepler, yaklaşık)" : "(fiziksel)");
        lines.emplace_back(text, warp.OnRails() ? IM_COL32(120, 200, 255, 255) : IM_COL32(255, 220, 90, 255));
        if (!warp.OnRails() && warp.Level() > 0 && warp.EffectiveRate() < 0.95 * warp.Rate())
        {
            std::snprintf(text, sizeof(text), "gerçekleşen ×%.1f (hesap süresi sınırı)", warp.EffectiveRate());
            lines.emplace_back(text, IM_COL32(200, 200, 200, 230));
        }
        if (!warp.Notice().empty()) lines.emplace_back(warp.Notice(), IM_COL32(255, 150, 110, 255));
        lines.emplace_back(", yavaşlat   . hızlandır", IM_COL32(170, 180, 195, 220));
        const float pad = 8.0f * dpiScale, lineHeight = ImGui::GetTextLineHeightWithSpacing(), rounding = 6.0f * dpiScale;
        float width = 0.0f;
        for (const auto& l : lines) width = std::max(width, ImGui::CalcTextSize(l.first.c_str()).x);
        const float w = width + 2.0f * pad;
        const ImVec2 a(origin.x + 0.5f * (size.x - w), origin.y + 10.0f * dpiScale);
        const ImVec2 b(a.x + w, a.y + lines.size() * lineHeight + 2.0f * pad);
        list->AddRectFilled(a, b, IM_COL32(0, 0, 0, 150), rounding);
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const float lw = ImGui::CalcTextSize(lines[i].first.c_str()).x;
            list->AddText(ImVec2(a.x + 0.5f * (w - lw), a.y + pad + i * lineHeight), lines[i].second, lines[i].first.c_str());
        }
    }
}
