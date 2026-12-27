#include "GameHud.h"
#include "../../Engine/Control/KeyLayout.h"
#include "../../Engine/Physics/Ephemeris.h"

#include <algorithm>
#include <cmath>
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

    void DrawTimeWarpHud(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::TimeWarp& warp, float dpiScale, const std::string& autopilot)
    {
        const bool warping = warp.Level() > 0 || !warp.Notice().empty();
        if (!warping && autopilot.empty()) return;
        std::vector<std::pair<std::string, ImU32>> lines;
        if (!autopilot.empty()) lines.emplace_back(autopilot, IM_COL32(255, 190, 90, 255));
        char text[128];
        if (warping) std::snprintf(text, sizeof(text), "Zaman ×%.0f  %s", warp.Rate(), warp.OnRails() ? "(yörünge çözümü)" : "(fiziksel)");
        if (warping) lines.emplace_back(text, warp.OnRails() ? IM_COL32(120, 200, 255, 255) : IM_COL32(255, 220, 90, 255));
        if (!warp.OnRails() && warp.Level() > 0 && warp.EffectiveRate() < 0.95 * warp.Rate())
        {
            std::snprintf(text, sizeof(text), "gerçekleşen ×%.1f (hesap süresi sınırı)", warp.EffectiveRate());
            lines.emplace_back(text, IM_COL32(200, 200, 200, 230));
        }
        if (!warp.Notice().empty()) lines.emplace_back(warp.Notice(), IM_COL32(255, 150, 110, 255));
        if (warping) lines.emplace_back(Nebula::KeyLayout::KeysText(Nebula::GameAction::WarpSlower) + " yavaşlat   " + Nebula::KeyLayout::KeysText(Nebula::GameAction::WarpFaster) + " hızlandır", IM_COL32(170, 180, 195, 220));
        const float pad = 8.0f * dpiScale, lineHeight = ImGui::GetTextLineHeightWithSpacing(), rounding = 6.0f * dpiScale;
        float width = 0.0f;
        for (const auto& l : lines) width = std::max(width, ImGui::CalcTextSize(l.first.c_str()).x);
        const float w = width + 2.0f * pad;
        const ImVec2 a(origin.x + 0.5f * (size.x - w), origin.y + 52.0f * dpiScale);   // duraklat düğmesinin altında
        const ImVec2 b(a.x + w, a.y + lines.size() * lineHeight + 2.0f * pad);
        list->AddRectFilled(a, b, IM_COL32(0, 0, 0, 150), rounding);
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const float lw = ImGui::CalcTextSize(lines[i].first.c_str()).x;
            list->AddText(ImVec2(a.x + 0.5f * (w - lw), a.y + pad + i * lineHeight), lines[i].second, lines[i].first.c_str());
        }
    }

    std::string ManeuverSummary(const Nebula::ApsisManeuver& maneuver)
    {
        if (!maneuver.Active()) return {};
        const Nebula::ManeuverStatus& s = maneuver.Status();
        if (s.phase == Nebula::ManeuverPhase::Separation) return "Otonom · kat ayırma bekleniyor";
        const std::string what = s.correction ? "yol düzeltme yanması" : s.flybyBody >= 0 ? std::string(Nebula::Ephemeris::Info(static_cast<Nebula::Ephemeris::Body>(s.flybyBody)).name) + " geçişi yanması" : "yörünge yanması";
        char pass[96] = "", text[256];
        if (s.flybyBody >= 0 && s.impulseTime >= 0.0) std::snprintf(pass, sizeof(pass), " · %s yüzeyinden %.0f km irtifada geçiş", Nebula::Ephemeris::Info(static_cast<Nebula::Ephemeris::Body>(s.flybyBody)).name, s.flybyAltitude / 1000.0);
        if (s.phase == Nebula::ManeuverPhase::Burn)
        {
            if (s.burnRemaining >= 0.0) std::snprintf(text, sizeof(text), "Otonom · %s sürüyor · %.0f s kaldı%s", what.c_str(), s.burnRemaining, pass);
            else std::snprintf(text, sizeof(text), "Otonom · %s sürüyor%s", what.c_str(), pass);
        }
        else
        {
            const int t = int(std::max(0.0, s.timeToBurn));
            std::snprintf(text, sizeof(text), "Otonom · %s · %d:%02d:%02d sonra · Δv %.0f m/s%s", what.c_str(), t / 3600, t / 60 % 60, t % 60, std::fabs(s.deltaV), pass);
        }
        return text;
    }

    bool DrawPauseButton(ImDrawList* list, ImVec2 origin, ImVec2 size, bool paused, float dpiScale)
    {
        const std::string pauseKey = Nebula::KeyLayout::KeysText(Nebula::GameAction::Pause);
        const std::string labelText = paused ? "DURAKLATILDI  ·  devam (" + pauseKey + ")" : "duraklat (" + pauseKey + ")";
        const char* label = labelText.c_str();
        const float pad = 8.0f * dpiScale, icon = 12.0f * dpiScale, rounding = 6.0f * dpiScale;
        const ImVec2 ts = ImGui::CalcTextSize(label);
        const float w = icon + 8.0f * dpiScale + ts.x + 2.0f * pad, h = std::max(icon, ts.y) + 2.0f * pad;
        const ImVec2 a(origin.x + 0.5f * (size.x - w), origin.y + 10.0f * dpiScale), b(a.x + w, a.y + h);
        const ImVec2 m = ImGui::GetIO().MousePos;
        const bool hover = m.x >= a.x && m.x <= b.x && m.y >= a.y && m.y <= b.y;
        list->AddRectFilled(a, b, paused ? IM_COL32(120, 80, 10, 200) : (hover ? IM_COL32(40, 50, 60, 190) : IM_COL32(0, 0, 0, 150)), rounding);
        if (paused || hover) list->AddRect(a, b, IM_COL32(255, 220, 120, paused ? 230 : 120), rounding, 0, 1.0f * dpiScale);
        const ImVec2 ic(a.x + pad, a.y + 0.5f * (h - icon));
        const ImU32 col = IM_COL32(240, 240, 240, 255);
        if (paused)   // devam: üçgen
            list->AddTriangleFilled(ic, ImVec2(ic.x, ic.y + icon), ImVec2(ic.x + icon, ic.y + 0.5f * icon), col);
        else          // duraklat: iki çubuk
        {
            list->AddRectFilled(ic, ImVec2(ic.x + 0.35f * icon, ic.y + icon), col, 1.0f);
            list->AddRectFilled(ImVec2(ic.x + 0.65f * icon, ic.y), ImVec2(ic.x + icon, ic.y + icon), col, 1.0f);
        }
        list->AddText(ImVec2(ic.x + icon + 8.0f * dpiScale, a.y + 0.5f * (h - ts.y)), col, label);
        return hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    }

    bool DrawLevelDoneBanner(ImDrawList* list, ImVec2 origin, ImVec2 size, const std::string& detail, bool hasNext, float autoPauseIn,
        float dpiScale, float bottomY)
    {
        const float pad = 10.0f * dpiScale, rounding = 8.0f * dpiScale, lh = ImGui::GetTextLineHeightWithSpacing();
        std::string line = detail;
        for (char& c : line) if (c == '\n') c = ' ';
        char sub[96];
        if (autoPauseIn < 0.0f) std::snprintf(sub, sizeof(sub), "Benzetim duraklatıldı · %s: devam", Nebula::KeyLayout::KeysText(Nebula::GameAction::Pause).c_str());
        else std::snprintf(sub, sizeof(sub), "Benzetim sürüyor · %d:%02d sonra duraklar", int(autoPauseIn) / 60, int(autoPauseIn) % 60);
        const char* title = "GÖREV TAMAMLANDI";
        const char* nextLabel = "Sonraki bölüm (N)";
        const float textW = std::max({ ImGui::CalcTextSize(title).x, ImGui::CalcTextSize(line.c_str()).x, ImGui::CalcTextSize(sub).x });
        const float icon = 14.0f * dpiScale;
        const float buttonW = hasNext ? icon + 8.0f * dpiScale + ImGui::CalcTextSize(nextLabel).x + 2.0f * pad : 0.0f;
        const float buttonH = 2.0f * lh;
        const float w = textW + 2.0f * pad + (hasNext ? buttonW + pad : 0.0f), h = 3.0f * lh + 2.0f * pad;
        const float bottom = bottomY >= 0.0f ? bottomY : origin.y + size.y - 48.0f * dpiScale;
        const ImVec2 a(origin.x + 0.5f * (size.x - w), bottom - h), b(a.x + w, a.y + h);
        list->AddRectFilled(a, b, IM_COL32(6, 18, 30, 215), rounding);
        list->AddRect(a, b, IM_COL32(110, 220, 150, 200), rounding, 0, 1.0f * dpiScale);
        list->AddText(ImVec2(a.x + pad, a.y + pad), IM_COL32(120, 235, 160, 255), title);
        list->AddText(ImVec2(a.x + pad, a.y + pad + lh), IM_COL32(230, 235, 240, 255), line.c_str());
        list->AddText(ImVec2(a.x + pad, a.y + pad + 2.0f * lh), IM_COL32(170, 180, 195, 220), sub);
        if (!hasNext) return false;
        const ImVec2 ba(b.x - pad - buttonW, a.y + 0.5f * (h - buttonH)), bb(b.x - pad, ba.y + buttonH);
        const ImVec2 m = ImGui::GetIO().MousePos;
        const bool hover = m.x >= ba.x && m.x <= bb.x && m.y >= ba.y && m.y <= bb.y;
        list->AddRectFilled(ba, bb, hover ? IM_COL32(60, 140, 90, 235) : IM_COL32(35, 95, 60, 220), 6.0f * dpiScale);
        list->AddRect(ba, bb, IM_COL32(140, 240, 170, 220), 6.0f * dpiScale, 0, 1.0f * dpiScale);
        // Simge: ileri sar (iki üçgen)
        const ImVec2 ic(ba.x + pad, ba.y + 0.5f * (buttonH - icon));
        const ImU32 col = IM_COL32(245, 250, 245, 255);
        list->AddTriangleFilled(ic, ImVec2(ic.x, ic.y + icon), ImVec2(ic.x + 0.5f * icon, ic.y + 0.5f * icon), col);
        list->AddTriangleFilled(ImVec2(ic.x + 0.5f * icon, ic.y), ImVec2(ic.x + 0.5f * icon, ic.y + icon), ImVec2(ic.x + icon, ic.y + 0.5f * icon), col);
        list->AddText(ImVec2(ic.x + icon + 8.0f * dpiScale, ba.y + 0.5f * (buttonH - ImGui::GetTextLineHeight())), col, nextLabel);
        return hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    }
}
