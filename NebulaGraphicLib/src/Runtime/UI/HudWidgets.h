#pragma once

// Göstergelerin tıklanabilir öğeleri: çizim listesiyle çizilen düğmeler ve ortak fare durumu. Doğrudan kipte (immediate mode)
// çalışır: düğme her kare çizilir ve o karede tıklandıysa true döner.
//  - HudInput::hovered: fare herhangi bir göstergenin üstünde. Kamera döndürme ve sahneye tıklama buna bakar; göstergeler yalnız
//    ekler, silmez (biri ötekinin bilgisini ezmesin). Her karede Begin ile sıfırlanır.

#include "imgui.h"

#include <string>

namespace NebulaApp
{
    struct HudInput
    {
        bool interactive = true;   // false: yakalama, menü ya da başka bir pencere fareyi kullanıyor
        bool hovered = false;

        void Begin(bool enable) { interactive = enable; hovered = false; }
        // Fare dikdörtgenin içinde mi; içindeyse gösterge fareyi tutar.
        bool Over(ImVec2 a, ImVec2 b)
        {
            const ImVec2 m = ImGui::GetIO().MousePos;
            const bool in = interactive && m.x >= a.x && m.x <= b.x && m.y >= a.y && m.y <= b.y;
            hovered = hovered || in;
            return in;
        }
    };

    // Boyut: metin + iç boşluk.
    float HudButtonHeight(float dpi);
    float HudButtonWidth(const std::string& text, float dpi);
    // Düğme (genişlik ve yükseklik HudButtonWidth / HudButtonHeight). on: seçili; tip: üzerinde beklenince açıklama. Tıklandıysa true.
    bool HudButton(ImDrawList* list, ImVec2 at, const std::string& text, bool on, HudInput& input, float dpi, const char* tip = nullptr, float width = 0.0f);
}
