#pragma once

// Kod penceresi (betik düzenleyici + derleme) ve Konsol penceresi (betik günlüğü + derleme iletileri).
//  - Scripts klasöründeki .cpp/.h dosyalarını listeler, açar, düzenler, kaydeder (Ctrl+S pencere odaktayken).
//  - Derle (Ctrl+B): önce tüm değişiklikleri kaydeder, MSVC'yi arka planda çalıştırır; başarılı olunca DLL'i yükler.
//    Oynarken derlenirse betikler yeni kodla yeniden başlar (sıcak yükleme).
//  - Derleme hatasına tıklamak dosyayı açar ve imleci o satıra götürür.

#include "../../Engine/Scene/Scene.h"
#include "../../Engine/Scripting/ScriptCompiler.h"
#include "../../Engine/Scripting/ScriptSystem.h"

#include <string>
#include <vector>

struct ImFont;

namespace NebulaApp
{
    class ScriptEditorPanel
    {
    public:
        explicit ScriptEditorPanel(std::string scriptsDir = "Scripts");

        // Klasör yoksa oluşturur; dosya listesini yeniler.
        void Refresh();
        // Her karede: derleme sonucu geldiyse DLL'i yükler (oynanıyorsa örnekler sahnede yeniden başlar).
        bool Update(Nebula::ScriptSystem& scripts, Nebula::Scene& scene); // yeni derleme sonucu geldiyse true

        void Draw(bool* open, ImFont* monoFont, float dpiScale);
        void DrawConsole(bool* open, Nebula::ScriptSystem& scripts, float dpiScale);

        bool Build();                                    // kaydet + derle (arka planda)
        bool Busy() const { return m_compiler.Busy(); }
        bool SaveAll();
        bool HasUnsaved() const;
        void OpenFile(const std::string& path, int line = 0);
        bool NewScript(const std::string& className, std::string* error);
        void RequestNewScriptDialog() { m_newScriptRequest = true; }
        void OpenFolder() const;
        bool WindowFocused() const { return m_focused; }
        const std::string& ScriptsDir() const { return m_scriptsDir; }
        const Nebula::CompileResult& LastResult() const { return m_last; }
        bool HasResult() const { return m_hasResult; }
        std::string StatusText() const;

        bool autoBuildOnSave = true;                     // kaydedince derle
        bool requestFocus = false;                       // pencereyi öne getir

    private:
        struct File
        {
            std::string path;                           // UTF-8
            std::string text;
            std::string saved;
            bool loaded = false;
            bool Dirty() const { return loaded && text != saved; }
        };

        File* Current();
        bool Load(File& f);
        bool Save(File& f);

        std::string m_scriptsDir;
        std::vector<File> m_files;
        int m_current = -1;
        Nebula::ScriptCompiler m_compiler;
        Nebula::CompileResult m_last;
        bool m_hasResult = false;
        bool m_buildAfterSave = false;
        bool m_focused = false;
        bool m_newScriptRequest = false;
        char m_newName[64] = {};
        std::string m_newError;
        int m_jumpLine = 0;                               // >0: imleç bu satıra taşınacak
        int m_cursorLine = 1, m_cursorColumn = 1;
        bool m_consoleErrorsOnly = false;
        size_t m_consoleSeen = 0;
    };
}
