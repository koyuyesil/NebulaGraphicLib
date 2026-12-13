#pragma once

// Düzenleyici komutları: menüler, komut paleti (Ctrl+Shift+P) ve kısayol listesi tek bir kayıttan beslenir.
// Bir komut bir kez tanımlanır (ad, kategori, ikon, kısayol metni, etkinlik/işaret koşulu, eylem); menüde, palette ve
// Yardım → Kısayollar'da aynı görünür. Yeni bir özellik eklemek = bir komut kaydı eklemek.
//
// İkonlar Windows'un vektör ikon fontundan gelir (Segoe Fluent Icons, yoksa Segoe MDL2 Assets; özel kullanım alanı
// U+E700–U+F8FF). Font yüklenemezse ikonlar boş bırakılır (soru işareti kutusu görünmez).

#include <functional>
#include <string>
#include <vector>

namespace NebulaApp
{
    // Segoe MDL2 / Fluent ikon kod noktaları (UTF-8; kaynak /utf-8 ile derlenir).
    namespace Icon
    {
        constexpr const char* New = "";
        constexpr const char* Open = "";
        constexpr const char* Save = "";
        constexpr const char* SaveAs = "";
        constexpr const char* Import = "";
        constexpr const char* Recent = "";
        constexpr const char* Exit = "";
        constexpr const char* Undo = "";
        constexpr const char* Redo = "";
        constexpr const char* Cut = "";
        constexpr const char* Copy = "";
        constexpr const char* Paste = "";
        constexpr const char* Delete = "";
        constexpr const char* Add = "";
        constexpr const char* Model = "";
        constexpr const char* Play = "";
        constexpr const char* Pause = "";
        constexpr const char* Stop = "";
        constexpr const char* Step = "";
        constexpr const char* Code = "";
        constexpr const char* Build = "";
        constexpr const char* Folder = "";
        constexpr const char* Settings = "";
        constexpr const char* Search = "";
        constexpr const char* Help = "";
        constexpr const char* Info = "";
        constexpr const char* Window = "";
        constexpr const char* Layout = "";
        constexpr const char* Eye = "";
        constexpr const char* Camera = "";
        constexpr const char* Focus = "";
        constexpr const char* Console = "";
        constexpr const char* Game = "";
        constexpr const char* World = "";
        constexpr const char* Color = "";
        constexpr const char* Warning = "";
        constexpr const char* Error = "";
        constexpr const char* Check = "";
        constexpr const char* Refresh = "";
        constexpr const char* List = "";
        constexpr const char* Stats = "";
        constexpr const char* Keyboard = "";
    }

    // İkon fontu yüklendiyse true (Example.cpp font kurulumunda ayarlanır).
    extern bool g_iconFontLoaded;
    // "ikon  metin" (font yoksa yalnız metin).
    std::string WithIcon(const char* icon, const std::string& text);
    // Arama için katlama: küçük harf, Türkçe harfler ASCII karşılığına (ç→c, ğ→g, ı/İ→i, ö→o, ş→s, ü→u).
    std::string FoldForSearch(const std::string& text);

    struct EditorCommand
    {
        std::string id;                       // "file.save"
        std::string category;                 // "Dosya"
        std::string label;                    // "Sahneyi kaydet"
        const char* icon = nullptr;
        std::string shortcut;                 // gösterim metni ("Ctrl+S"); tuşu uygulama işler
        std::function<void()> run;
        std::function<bool()> enabled;        // boşsa her zaman etkin
        std::function<bool()> checked;        // boşsa işaret kutusu yok
        std::string help;                     // ipucu
    };

    class CommandRegistry
    {
    public:
        void Clear() { m_commands.clear(); }
        void Add(EditorCommand command);
        const EditorCommand* Find(const std::string& id) const;
        bool IsEnabled(const EditorCommand& command) const { return !command.enabled || command.enabled(); }
        bool Run(const std::string& id);
        // Menü öğesi (ikon, kısayol, işaret, etkinlik). Seçilirse çalıştırır ve true döner.
        bool MenuItem(const std::string& id);
        const std::vector<EditorCommand>& All() const { return m_commands; }

        // Komut paleti: aranabilir komut listesi (↑/↓, Enter, Esc). Her karede DrawPalette çağrılır.
        void OpenPalette() { m_openRequest = true; }
        void DrawPalette(float dpiScale);
        // Kısayollar penceresi: kısayolu olan tüm komutlar kategoriye göre.
        void DrawShortcutTable() const;

    private:
        std::vector<EditorCommand> m_commands;
        std::vector<std::string> m_recent;    // palette son kullanılanlar önce
        bool m_openRequest = false;
        bool m_focusInput = false;
        char m_filter[128] = {};
        int m_selected = 0;
    };
}
