#pragma once

// Arayüz fontları: Segoe UI (Türkçe karakterler), Segoe Fluent Icons / MDL2 vektör ikonları (özel kullanım alanı
// U+E700–U+F8FF ana fonta birleştirilir), Segoe UI Symbol (astronomi sembolleri) ve Consolas (kod).
// Fontlar bulunamazsa ImGui'nin gömülü fontu kalır.

#include "imgui.h"

namespace NebulaApp
{
    struct SystemFonts
    {
        bool iconFont = false;     // ikon glifleri yüklendi
        ImFont* mono = nullptr;    // eş aralıklı (yoksa null)
        ImFont* title = nullptr;   // büyük başlık (menü), yoksa null
        ImFont* light = nullptr;   // ince yazı (Segoe UI Semilight; ayrılma yazıları), yoksa null
    };

    // ImGuiLayer::Initialize'dan sonra, ilk kareden önce çağrılır.
    SystemFonts LoadSystemFonts(float baseSize = 17.0f, float titleSize = 0.0f);
}
