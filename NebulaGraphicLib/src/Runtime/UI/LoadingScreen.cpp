#include "LoadingScreen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace NebulaApp
{
    namespace
    {
        ImU32 Col(const float c[4], float alpha)
        {
            return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], c[3] * alpha));
        }
        ImU32 Col(float r, float g, float b, float a) { return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, a)); }
        constexpr float FadeSeconds = 0.45f;
    }

    void LoadingState::Begin(int levelIndex, const std::string& levelTitle, const std::string& levelDescription)
    {
        active = true;
        level = levelIndex;
        step = 0;
        progress = 0.0f;
        title = levelTitle;
        description = levelDescription;
        stepText = "Hazırlanıyor";
        elapsed = 0.0f;
        fadeOut = 0.0f;
        warmFrames = 0;
        warmSeconds = 0.0f;
        seamless = false;
    }

    void LoadingState::Advance(float to, const char* text)
    {
        progress = std::clamp(std::max(progress, to), 0.0f, 1.0f);
        if (text) stepText = text;
    }

    void LoadingState::Finish()
    {
        if (!active) return;
        active = false;
        progress = 1.0f;
        fadeOut = FadeSeconds;
    }

    void DrawLoadingScreen(ImDrawList* list, const ImVec2& size, LoadingState& state, const MenuTheme& theme,
        const std::string& gameTitle, const SystemFonts& fonts, float dpi, float dt)
    {
        if (!state.Visible()) return;
        if (state.active) state.elapsed += dt;
        else state.fadeOut = std::max(0.0f, state.fadeOut - dt);
        const float alpha = state.active ? 1.0f : state.fadeOut / FadeSeconds;
        if (alpha <= 0.0f) return;
        if (state.seamless)
        {
            // Kesintisiz geçiş: üst ortada küçük bir şerit (sahne kapanmaz).
            const std::string text = state.title.empty() ? state.stepText : state.title + " · " + state.stepText;
            const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
            const float pad = 10.0f * dpi;
            const ImVec2 a(0.5f * (size.x - ts.x) - pad, 92.0f * dpi), b(a.x + ts.x + 2.0f * pad, a.y + ts.y + pad);
            list->AddRectFilled(a, b, Col(0.03f, 0.06f, 0.12f, 0.75f * alpha), 6.0f * dpi);
            list->AddRect(a, b, Col(1.0f, 1.0f, 1.0f, 0.15f * alpha), 6.0f * dpi);
            list->AddText(ImVec2(a.x + pad, a.y + 0.5f * pad), Col(0.9f, 0.94f, 1.0f, alpha), text.c_str());
            return;
        }

        // Zemin: temanın panel renginde, opak (sahne arkada ısınırken görünmez).
        const float* p = theme.panel;
        list->AddRectFilledMultiColor(ImVec2(0, 0), size, Col(p[0] * 0.6f, p[1] * 0.6f, p[2] * 0.6f, alpha), Col(p[0] * 0.6f, p[1] * 0.6f, p[2] * 0.6f, alpha),
            Col(p[0], p[1], p[2], alpha), Col(p[0], p[1], p[2], alpha));

        const float margin = 64.0f * dpi;
        float y = size.y * 0.58f;
        // Oyun adı (büyük yazı tipi varsa), bölüm adı ve açıklaması.
        const std::string game = theme.title.empty() ? gameTitle : theme.title;
        if (!game.empty())
        {
            ImFont* font = fonts.title ? fonts.title : ImGui::GetFont();
            const float fs = fonts.title ? fonts.title->LegacySize : ImGui::GetFontSize() * 2.0f;
            list->AddText(font, fs, ImVec2(margin, y - fs - 70.0f * dpi), Col(theme.text, alpha), game.c_str());
        }
        if (!state.title.empty())
        {
            const float fs = ImGui::GetFontSize() * 1.35f;
            list->AddText(ImGui::GetFont(), fs, ImVec2(margin, y - fs - 30.0f * dpi), Col(theme.accent, alpha), state.title.c_str());
        }
        if (!state.description.empty())
        {
            list->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(margin, y - 24.0f * dpi), Col(theme.muted, alpha),
                state.description.c_str(), nullptr, size.x - 2.0f * margin);
        }

        // İlerleme çubuğu: ince, yuvarlatılmış; dolu kısım vurgu renginde.
        y += 22.0f * dpi;
        const float barW = std::min(size.x - 2.0f * margin, 720.0f * dpi), barH = 6.0f * dpi;
        const ImVec2 b0(margin, y), b1(margin + barW, y + barH);
        list->AddRectFilled(b0, b1, Col(1.0f, 1.0f, 1.0f, 0.10f * alpha), barH * 0.5f);
        if (state.progress > 0.0f)
            list->AddRectFilled(b0, ImVec2(margin + barW * state.progress, y + barH), Col(theme.accent, alpha), barH * 0.5f);

        // Adım metni ve yüzde; solunda dönen yay (yükleme sürerken).
        y += barH + 14.0f * dpi;
        const float r = 7.0f * dpi;
        const ImVec2 c(margin + r, y + ImGui::GetFontSize() * 0.5f);
        if (state.active)
        {
            const float a0 = state.elapsed * 5.0f;
            list->PathArcTo(c, r, a0, a0 + 4.2f, 24);
            list->PathStroke(Col(theme.accent, alpha), 0, 2.0f * dpi);
        }
        char percent[16];
        std::snprintf(percent, sizeof(percent), "%%%.0f", state.progress * 100.0f);
        list->AddText(ImVec2(margin + 2.0f * r + 10.0f * dpi, y), Col(theme.text, alpha), state.stepText.c_str());
        const ImVec2 ps = ImGui::CalcTextSize(percent);
        list->AddText(ImVec2(margin + barW - ps.x, y), Col(theme.muted, alpha), percent);
    }
}
