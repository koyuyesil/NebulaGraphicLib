#include "SystemFonts.h"

#include <filesystem>

namespace NebulaApp
{
    SystemFonts LoadSystemFonts(float baseSize, float titleSize)
    {
        SystemFonts fonts;
#if defined(_WIN32)
        ImGuiIO& io = ImGui::GetIO();
        const char* fontPath = "C:\\Windows\\Fonts\\segoeui.ttf";
        if (!std::filesystem::exists(fontPath)) return fonts;

        auto addMergedSymbols = [&](float size) {
            const float iconSize = size * (15.0f / 17.0f);
            for (const char* iconPath : { "C:\\Windows\\Fonts\\SegoeIcons.ttf", "C:\\Windows\\Fonts\\segmdl2.ttf" })
            {
                if (!std::filesystem::exists(iconPath)) continue;
                static const ImWchar iconRange[] = { 0xE700, 0xF8FF, 0 };
                ImFontConfig icons;
                icons.MergeMode = true;
                icons.GlyphRanges = iconRange;
                icons.GlyphOffset = ImVec2(0.0f, size * (2.0f / 17.0f));
                icons.GlyphMinAdvanceX = size; // ikonlar eş genişlikte: menü metinleri hizalı kalır
                if (io.Fonts->AddFontFromFileTTF(iconPath, iconSize, &icons)) { fonts.iconFont = true; break; }
            }
            const char* symbolPath = "C:\\Windows\\Fonts\\seguisym.ttf";
            if (std::filesystem::exists(symbolPath))
            {
                ImFontConfig merge;
                merge.MergeMode = true;
                static const ImWchar privateUse[] = { 0xE000, 0xF8FF, 0 };
                merge.GlyphExcludeRanges = privateUse; // ikon fontunun alanıyla çakışmasın
                io.Fonts->AddFontFromFileTTF(symbolPath, size, &merge);
            }
        };

        io.Fonts->AddFontFromFileTTF(fontPath, baseSize);
        addMergedSymbols(baseSize);

        const char* monoPath = "C:\\Windows\\Fonts\\consola.ttf";
        if (std::filesystem::exists(monoPath)) fonts.mono = io.Fonts->AddFontFromFileTTF(monoPath, baseSize - 1.0f);

        for (const char* thinPath : { "C:\\Windows\\Fonts\\segoeuisl.ttf", "C:\\Windows\\Fonts\\segoeuil.ttf" })
            if (std::filesystem::exists(thinPath)) { fonts.light = io.Fonts->AddFontFromFileTTF(thinPath, baseSize); break; }

        if (titleSize > 0.0f)
        {
            const char* lightPath = "C:\\Windows\\Fonts\\segoeuil.ttf"; // Segoe UI Light: başlıklar
            fonts.title = io.Fonts->AddFontFromFileTTF(std::filesystem::exists(lightPath) ? lightPath : fontPath, titleSize);
        }
#else
        (void)baseSize;
        (void)titleSize;
#endif
        return fonts;
    }
}
