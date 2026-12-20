#pragma once

// Dışa aktarılan oyunun başlangıç ve duraklatma menüsü (ImGui ile çizilir, game.json temasıyla özelleştirilir).
//
// Ekranlar: Ana menü → Bölüm seç / Ayarlar / Hakkında; oyunda Esc → Duraklatma; bölüm bitince Sonuç.
// Klavye (oklar, Enter, Esc), fare ve gamepad (XInput: sol çubuk/yön tuşları, A seç, B geri) ile gezinilir.
// Ekran değişiminde kısa bir solma + kayma geçişi yapılır.

#include "../../Engine/Audio/GameAudio.h"
#include "../Project/GameProject.h"
#include "SystemFonts.h"

#include "imgui.h"

#include <string>
#include <vector>

namespace NebulaApp
{
    enum class MenuScreen { Hidden, Main, Levels, Settings, About, Pause, Result };

    enum class MenuAction
    {
        None,
        PlayLevel,          // level: bölüm indisi
        Resume,
        Restart,
        MainMenu,
        ApplySettings,      // ayarlar değişti (Player uygular; backend değiştiyse yeniden başlatır)
        Quit,
    };

    struct MenuResult
    {
        MenuAction action = MenuAction::None;
        int level = -1;
    };

    // Bölüm sonu bilgisi (Sonuç ekranı).
    struct LevelResult
    {
        bool success = false;
        std::string title;          // "Görev tamamlandı" / "Görev başarısız"
        std::string detail;         // süre, puan, neden
        int level = -1;
        bool hasNext = false;
    };

    struct MenuContext
    {
        const GameProject* project = nullptr;
        const GameProgress* progress = nullptr;
        PlayerSettings* settings = nullptr;   // Ayarlar ekranı düzenler; Uygula'da ApplySettings döner
        const SystemFonts* fonts = nullptr;
        float dpiScale = 1.0f;
        float dt = 0.0f;
        bool canResume = false;               // "Devam et" gösterilsin (kayıtlı son bölüm var)
        std::string deviceName;               // Hakkında: GPU
        std::string backendName;
        Nebula::IGameAudio* audio = nullptr;  // menü sesleri (gezinme, seçim, geri); nullptr: sessiz
    };

    class GameMenu
    {
    public:
        void Open(MenuScreen screen);
        void Close() { Open(MenuScreen::Hidden); }
        MenuScreen Screen() const { return m_screen; }
        bool Visible() const { return m_screen != MenuScreen::Hidden; }
        void ShowResult(const LevelResult& result) { m_result = result; Open(MenuScreen::Result); }

        MenuResult Draw(const MenuContext& context);

    private:
        // Tema renkli büyük düğme; seçiliyken (fare/klavye/gamepad) vurgu çubuğu ve dolgu.
        bool MenuButton(const char* label, const char* hint, bool enabled = true);
        void BeginScreen(const MenuContext& c, const char* heading);
        void EndScreen();
        void DrawBackdrop(const MenuContext& c);

        MenuResult DrawMain(const MenuContext& c);
        MenuResult DrawLevels(const MenuContext& c);
        MenuResult DrawSettings(const MenuContext& c);
        MenuResult DrawAbout(const MenuContext& c);
        MenuResult DrawPause(const MenuContext& c);
        MenuResult DrawResult(const MenuContext& c);
        bool BackPressed();

        MenuScreen m_screen = MenuScreen::Main;
        MenuScreen m_returnScreen = MenuScreen::Main;  // Ayarlar/Hakkında'dan dönülecek ekran
        float m_transition = 1.0f;                     // 0 → 1: ekran geçişi
        bool m_focusFirst = true;                      // yeni ekranda ilk düğmeye odaklan
        int m_focusDelay = 0;
        int m_openedFrame = -1;                        // Open'ın çağrıldığı ImGui karesi (o karede geri tuşu yok sayılır)                          // odak isteği kaç kare ertelenir (ekranı açan Enter etkinleştirmesi bitsin)
        bool m_focusNow = false;
        ImGuiID m_hotId = 0;                           // klavye/gamepad odağındaki düğme (değişince "click" sesi)
        ImGuiID m_hoverId = 0;                         // farenin üstündeki düğme (değişince "click" sesi)
        bool m_silentHot = true;                       // ekran açılışındaki ilk vurgu sessiz                       // bu karede odak isteği verilecek
        PlayerSettings m_editing;                      // Ayarlar ekranındaki taslak
        bool m_editingLoaded = false;
        LevelResult m_result;
        const MenuContext* m_context = nullptr;
    };
}
