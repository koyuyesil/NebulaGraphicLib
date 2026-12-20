#pragma once

// Yükleme ekranı: bölüm (ya da menü arka planı) yüklenirken tam ekran çizilir; game.json menü temasının renklerini kullanır.
//
// Yükleme adımlara bölünür ve her adımdan sonra pencere mesajları işlenip bir kare sunulur. Böylece pencere hep yanıt verir;
// Windows yanıt vermeyen pencerenin yerine hayalet pencere koyar ve uygulamanın her Present çağrısı 2 s bekler.
// Bu modül yalnız çizer ve ilerlemeyi tutar; adımları oyuncu programı yürütür.

#include "../Project/GameProject.h"
#include "SystemFonts.h"

#include "imgui.h"

#include <string>

namespace NebulaApp
{
    struct LoadingState
    {
        bool active = false;
        int level = -1;              // yüklenen bölüm; −1: menü arka planı
        int step = 0;                // oyuncu programının adım sayacı
        float progress = 0.0f;       // [0, 1]; geri gitmez
        std::string title;           // bölüm adı
        std::string description;
        std::string stepText;        // o anki adım ("Sahne okunuyor" ...)
        float elapsed = 0.0f;        // s: yükleme başladığından beri
        float fadeOut = 0.0f;        // s: yükleme bitince ekranın solarak kalkması için kalan süre
        int warmFrames = 0;          // ısınma kareleri (doku, gölge, arazi öbekleri)
        float warmSeconds = 0.0f;    // s: ısınmada geçen süre
        // Kesintisiz geçiş (açık dünya, SceneHandoff): ekran kapanmaz, sahne çizilmeye devam eder; yalnız küçük bir bilgi.
        bool seamless = false;

        void Begin(int levelIndex, const std::string& levelTitle, const std::string& levelDescription);
        void Advance(float to, const char* text);   // ilerlemeyi en az `to`ya çıkarır
        void Finish();                               // solarak kalkmaya başlar
        bool Visible() const { return active || fadeOut > 0.0f; }
    };

    // Ekranı ön plana çizer. dt: karenin süresi (dönen gösterge ve solma için). Sürekli çizilir; yükleme bitince solar.
    void DrawLoadingScreen(ImDrawList* list, const ImVec2& size, LoadingState& state, const MenuTheme& theme,
        const std::string& gameTitle, const SystemFonts& fonts, float dpiScale, float dt);
}
