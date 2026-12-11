#include "ScriptEditorPanel.h"

#include "../App/FileDialogs.h"
#include "EditorCommands.h"

#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace NebulaApp
{
    namespace fs = std::filesystem;

    namespace
    {
        bool ReadAll(const std::string& path, std::string& text)
        {
            std::ifstream in(fs::u8path(path), std::ios::binary);
            if (!in) return false;
            std::ostringstream ss;
            ss << in.rdbuf();
            text = ss.str();
            // Düzenleyici \n kullanır; CRLF dosyalar kaydedilirken \n yazılır (MSVC ikisini de okur).
            text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
            return true;
        }

        bool SamePath(const std::string& a, const std::string& b)
        {
            std::error_code ec;
            return fs::equivalent(fs::u8path(a), fs::u8path(b), ec);
        }

        // std::string ile InputTextMultiline (imgui_stdlib olmadan): boyut değişince tampon büyütülür.
        struct EditState
        {
            std::string* text;
            int jumpLine;
            int* cursorLine;
            int* cursorColumn;
            bool jumped;
        };

        int EditCallback(ImGuiInputTextCallbackData* data)
        {
            EditState* state = static_cast<EditState*>(data->UserData);
            if (data->EventFlag == ImGuiInputTextFlags_CallbackResize)
            {
                state->text->resize(static_cast<size_t>(data->BufTextLen));
                data->Buf = state->text->data();
                return 0;
            }
            if (state->jumpLine > 0)
            {
                // İmleci istenen satırın başına taşı (ImGui imleci görünür alana kaydırır).
                int line = 1, pos = 0;
                while (pos < data->BufTextLen && line < state->jumpLine)
                    if (data->Buf[pos++] == '\n') ++line;
                int end = pos;
                while (end < data->BufTextLen && data->Buf[end] != '\n') ++end;
                data->CursorPos = pos;
                data->SelectionStart = pos;
                data->SelectionEnd = end;
                state->jumped = true;
            }
            int line = 1, column = 1;
            for (int i = 0; i < data->CursorPos && i < data->BufTextLen; ++i)
            {
                if (data->Buf[i] == '\n') { ++line; column = 1; }
                else if ((static_cast<unsigned char>(data->Buf[i]) & 0xC0) != 0x80) ++column;
            }
            *state->cursorLine = line;
            *state->cursorColumn = column;
            return 0;
        }

        bool ValidIdentifier(const std::string& s)
        {
            if (s.empty() || !(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_')) return false;
            for (char c : s)
                if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return false;
            return true;
        }
    }

    ScriptEditorPanel::ScriptEditorPanel(std::string scriptsDir) : m_scriptsDir(std::move(scriptsDir)) {}

    void ScriptEditorPanel::Refresh()
    {
        std::error_code ec;
        fs::create_directories(fs::u8path(m_scriptsDir), ec);
        std::vector<std::string> found;
        for (const auto& entry : fs::directory_iterator(fs::u8path(m_scriptsDir), ec))
        {
            if (!entry.is_regular_file(ec)) continue;
            std::string ext = entry.path().extension().u8string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext == ".cpp" || ext == ".h" || ext == ".hpp") found.push_back(entry.path().generic_u8string());
        }
        std::sort(found.begin(), found.end());
        // Açık (değişmiş) dosyalar korunur; silinmiş ve kaydedilmemiş olanlar listede kalır.
        std::vector<File> files;
        for (const std::string& p : found)
        {
            auto it = std::find_if(m_files.begin(), m_files.end(), [&](const File& f) { return SamePath(f.path, p); });
            if (it != m_files.end()) files.push_back(*it);
            else files.push_back({ p });
        }
        for (const File& f : m_files)
            if (f.Dirty() && std::none_of(files.begin(), files.end(), [&](const File& g) { return g.path == f.path; })) files.push_back(f);
        const std::string currentPath = m_current >= 0 && m_current < static_cast<int>(m_files.size()) ? m_files[m_current].path : std::string();
        m_files = std::move(files);
        m_current = -1;
        for (int i = 0; i < static_cast<int>(m_files.size()); ++i)
            if (m_files[i].path == currentPath) m_current = i;
        if (m_current < 0 && !m_files.empty()) m_current = 0;
    }

    ScriptEditorPanel::File* ScriptEditorPanel::Current()
    {
        if (m_current < 0 || m_current >= static_cast<int>(m_files.size())) return nullptr;
        File& f = m_files[m_current];
        if (!f.loaded) Load(f);
        return &f;
    }

    bool ScriptEditorPanel::Load(File& f)
    {
        f.loaded = ReadAll(f.path, f.text);
        f.saved = f.text;
        return f.loaded;
    }

    bool ScriptEditorPanel::Save(File& f)
    {
        if (!f.Dirty()) return true;
        std::ofstream out(fs::u8path(f.path), std::ios::binary);
        if (!out) return false;
        out << f.text;
        if (!out) return false;
        f.saved = f.text;
        return true;
    }

    bool ScriptEditorPanel::SaveAll()
    {
        bool ok = true;
        for (File& f : m_files) ok &= Save(f);
        return ok;
    }

    bool ScriptEditorPanel::HasUnsaved() const
    {
        return std::any_of(m_files.begin(), m_files.end(), [](const File& f) { return f.Dirty(); });
    }

    void ScriptEditorPanel::OpenFile(const std::string& path, int line)
    {
        int index = -1;
        for (int i = 0; i < static_cast<int>(m_files.size()); ++i)
            if (SamePath(m_files[i].path, path)) index = i;
        if (index < 0)
        {
            m_files.push_back({ fs::u8path(path).generic_u8string() });
            index = static_cast<int>(m_files.size()) - 1;
        }
        m_current = index;
        m_jumpLine = line;
        requestFocus = true;
    }

    bool ScriptEditorPanel::NewScript(const std::string& className, std::string* error)
    {
        if (!ValidIdentifier(className))
        {
            if (error) *error = "Sınıf adı harf veya _ ile başlamalı; yalnız İngilizce harf, rakam ve _ içerebilir.";
            return false;
        }
        Refresh();
        const fs::path path = fs::u8path(m_scriptsDir) / fs::u8path(className + ".cpp");
        std::error_code ec;
        if (fs::exists(path, ec))
        {
            if (error) *error = "Bu adla bir dosya zaten var: " + path.u8string();
            return false;
        }
        std::ofstream out(path, std::ios::binary);
        out << "#include \"NebulaScript.h\"\n\n"
               "using namespace Nebula::Scripting;\n\n"
               "// " << className << ": bir nesneye \"Betik\" bileşeniyle eklenir; Oynat sırasında çalışır.\n"
               "class " << className << " : public Script\n"
               "{\n"
               "public:\n"
               "    // İlk karede bir kez.\n"
               "    void OnCreate() override\n"
               "    {\n"
               "        Log(\"%s başladı\", Self().Name());\n"
               "    }\n\n"
               "    // Her karede, fizikten önce. dt: saniye.\n"
               "    void OnUpdate(float dt) override\n"
               "    {\n"
               "        (void)dt;\n"
               "        // Örnek: Boşluk tuşunda yukarı dürtü (rijit cisim gerekir), J = m Δv\n"
               "        if (IsKeyPressed(Key::Space)) AddImpulse({ 0.0f, 4.0f, 0.0f });\n"
               "    }\n\n"
               "    // Durdur'da, nesne silinince veya yeniden derlemede.\n"
               "    void OnDestroy() override {}\n"
               "};\n"
               "NEBULA_SCRIPT(" << className << ")\n";
        if (!out)
        {
            if (error) *error = "Dosya yazılamadı: " + path.u8string();
            return false;
        }
        out.close();
        Refresh();
        OpenFile(path.u8string(), 12);
        return true;
    }

    void ScriptEditorPanel::OpenFolder() const
    {
        std::error_code ec;
        OpenInShell(fs::absolute(fs::u8path(m_scriptsDir), ec).u8string());
    }

    bool ScriptEditorPanel::Build()
    {
        if (m_compiler.Busy()) return false;
        SaveAll();
        return m_compiler.Start(m_scriptsDir);
    }

    std::string ScriptEditorPanel::StatusText() const
    {
        if (m_compiler.Busy()) return "Derleniyor...";
        if (!m_hasResult) return "Derlenmedi";
        char text[128];
        int errors = 0, warnings = 0;
        for (const auto& m : m_last.messages) (m.error ? errors : warnings)++;
        if (m_last.success) std::snprintf(text, sizeof(text), "Derlendi (%.1f s, %d uyarı)", m_last.seconds, warnings);
        else std::snprintf(text, sizeof(text), "Derleme başarısız: %d hata", errors);
        return text;
    }

    bool ScriptEditorPanel::Update(Nebula::ScriptSystem& scripts, Nebula::Scene& scene)
    {
        Nebula::CompileResult result;
        if (!m_compiler.Poll(result)) return false;
        m_last = std::move(result);
        m_hasResult = true;
        if (m_last.success)
        {
            // Sıcak yükleme: örnekler önce sahne erişimiyle yok edilir (OnDestroy), sonra yeni DLL yüklenir.
            const bool hadInstances = scripts.InstanceCount() > 0;
            scripts.StopAll(&scene);
            std::string error;
            if (scripts.LoadModule(m_last.dllPath, &error))
            {
                char text[160];
                std::snprintf(text, sizeof(text), "Derlendi: %zu betik sınıfı, %d kaynak, %.1f s%s", scripts.Classes().size(), m_last.sourceCount,
                    m_last.seconds, hadInstances ? " (betikler yeniden başlatıldı)" : "");
                scripts.AddLog(text, false);
            }
            else
            {
                scripts.AddLog("DLL yüklenemedi: " + error, true);
            }
        }
        else
        {
            for (const auto& m : m_last.messages)
            {
                if (!m.error) continue;
                const std::string where = m.file.empty() ? std::string() : fs::u8path(m.file).filename().u8string() + "(" + std::to_string(m.line) + "): ";
                scripts.AddLog("Derleme hatası " + where + m.code + " " + m.text, true);
            }
        }
        for (const auto& m : m_last.messages)
            if (!m.error) scripts.AddLog("Uyarı " + fs::u8path(m.file).filename().u8string() + "(" + std::to_string(m.line) + "): " + m.code + " " + m.text, false);
        return true;
    }

    void ScriptEditorPanel::Draw(bool* open, ImFont* monoFont, float dpiScale)
    {
        if (requestFocus)
        {
            *open = true;
            ImGui::SetNextWindowFocus();
            requestFocus = false;
        }
        const std::string title = WithIcon(Icon::Code, HasUnsaved() ? "Kod *" : "Kod") + "###Kod";
        ImGui::SetNextWindowSize(ImVec2(900.0f * dpiScale, 620.0f * dpiScale), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin(title.c_str(), open))
        {
            m_focused = false;
            ImGui::End();
            return;
        }
        m_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        const ImGuiIO& io = ImGui::GetIO();
        if (m_focused && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false))
        {
            SaveAll();
            if (autoBuildOnSave) Build();
        }

        // Araç çubuğu
        if (ImGui::Button(WithIcon(Icon::Add, "Yeni betik").c_str())) m_newScriptRequest = true;
        ImGui::SameLine();
        ImGui::BeginDisabled(!HasUnsaved());
        if (ImGui::Button(WithIcon(Icon::Save, "Kaydet").c_str()))
        {
            SaveAll();
            if (autoBuildOnSave) Build();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(Busy());
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.40f, 0.70f, 0.9f));
        if (ImGui::Button(WithIcon(Icon::Build, "Derle (Ctrl+B)").c_str())) Build();
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(WithIcon(Icon::Folder, "Klasör").c_str())) OpenFolder();
        ImGui::SameLine();
        if (ImGui::Button(WithIcon(Icon::Refresh, "Yenile").c_str())) Refresh();
        ImGui::SameLine();
        ImGui::Checkbox("Kaydedince derle", &autoBuildOnSave);
        ImGui::SameLine();
        const bool failed = m_hasResult && !m_last.success && !Busy();
        ImGui::TextColored(Busy() ? ImVec4(1.0f, 0.8f, 0.3f, 1.0f) : (failed ? ImVec4(1.0f, 0.4f, 0.4f, 1.0f) : ImVec4(0.5f, 0.9f, 0.5f, 1.0f)), "%s",
            StatusText().c_str());

        // Yeni betik penceresi
        if (m_newScriptRequest)
        {
            m_newScriptRequest = false;
            m_newName[0] = '\0';
            m_newError.clear();
            ImGui::OpenPopup("Yeni betik");
        }
        if (ImGui::BeginPopupModal("Yeni betik", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted("Sınıf adı (dosya: Scripts/<Ad>.cpp):");
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            const bool enter = ImGui::InputText("##name", m_newName, sizeof(m_newName), ImGuiInputTextFlags_EnterReturnsTrue);
            if (!m_newError.empty()) ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", m_newError.c_str());
            if (ImGui::Button("Oluştur") || enter)
            {
                if (NewScript(m_newName, &m_newError)) ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Vazgeç") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        const float outputHeight = (m_hasResult && !m_last.messages.empty()) ? 120.0f * dpiScale : 0.0f;
        const float listWidth = 170.0f * dpiScale;
        const float bodyHeight = ImGui::GetContentRegionAvail().y - outputHeight - ImGui::GetFrameHeightWithSpacing();

        // Dosya listesi
        ImGui::BeginChild("##files", ImVec2(listWidth, bodyHeight), ImGuiChildFlags_Borders);
        for (int i = 0; i < static_cast<int>(m_files.size()); ++i)
        {
            const File& f = m_files[i];
            std::string name = fs::u8path(f.path).filename().u8string();
            if (f.Dirty()) name += " *";
            if (ImGui::Selectable((name + "##" + std::to_string(i)).c_str(), i == m_current)) m_current = i;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", f.path.c_str());
        }
        if (m_files.empty()) ImGui::TextDisabled("Betik yok.\n'Yeni betik' ile\nbaşlayın.");
        ImGui::EndChild();
        ImGui::SameLine();

        // Düzenleyici
        ImGui::BeginGroup();
        File* file = Current();
        if (file)
        {
            if (monoFont) ImGui::PushFont(monoFont, 0.0f);
            EditState state{ &file->text, m_jumpLine, &m_cursorLine, &m_cursorColumn, false };
            if (m_jumpLine > 0) ImGui::SetKeyboardFocusHere();
            ImGui::InputTextMultiline("##code", file->text.data(), file->text.capacity() + 1, ImVec2(-1.0f, bodyHeight),
                ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_CallbackAlways, EditCallback, &state);
            if (state.jumped) m_jumpLine = 0;
            if (monoFont) ImGui::PopFont();
        }
        else
        {
            ImGui::Dummy(ImVec2(0.0f, bodyHeight));
        }
        ImGui::EndGroup();
        if (file)
            ImGui::TextDisabled("%s   Satır %d, Sütun %d   %s", file->path.c_str(), m_cursorLine, m_cursorColumn, file->Dirty() ? "(kaydedilmedi)" : "");
        else
            ImGui::TextDisabled("Klasör: %s", m_scriptsDir.c_str());

        // Derleme iletileri (tıklanınca satıra git)
        if (outputHeight > 0.0f)
        {
            ImGui::BeginChild("##output", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
            for (size_t i = 0; i < m_last.messages.size(); ++i)
            {
                const Nebula::CompileMessage& m = m_last.messages[i];
                const std::string where = m.file.empty() ? std::string("bağlayıcı") : fs::u8path(m.file).filename().u8string() + "(" + std::to_string(m.line) + ")";
                const std::string text = WithIcon(m.error ? Icon::Error : Icon::Warning, where + ": " + m.code + " " + m.text) + "##msg" + std::to_string(i);
                ImGui::PushStyleColor(ImGuiCol_Text, m.error ? ImVec4(1.0f, 0.45f, 0.45f, 1.0f) : ImVec4(1.0f, 0.8f, 0.35f, 1.0f));
                if (ImGui::Selectable(text.c_str()) && !m.file.empty()) OpenFile(m.file, m.line);
                ImGui::PopStyleColor();
            }
            ImGui::EndChild();
        }
        ImGui::End();
    }

    void ScriptEditorPanel::DrawConsole(bool* open, Nebula::ScriptSystem& scripts, float dpiScale)
    {
        (void)dpiScale;
        const std::string title = WithIcon(Icon::Console, "Konsol") + "###Konsol";
        if (!ImGui::Begin(title.c_str(), open))
        {
            ImGui::End();
            return;
        }
        if (ImGui::Button(WithIcon(Icon::Delete, "Temizle").c_str())) scripts.ClearLog();
        ImGui::SameLine();
        ImGui::Checkbox("Yalnız hatalar", &m_consoleErrorsOnly);
        ImGui::SameLine();
        ImGui::TextDisabled("%zu ileti   %s   %zu betik örneği", scripts.Log().size(), scripts.IsLoaded() ? "modül yüklü" : "modül yok",
            scripts.InstanceCount());
        ImGui::Separator();
        ImGui::BeginChild("##log");
        for (const Nebula::ScriptLogEntry& e : scripts.Log())
        {
            if (m_consoleErrorsOnly && !e.error) continue;
            ImGui::TextDisabled("%7.2f", e.time);
            ImGui::SameLine();
            if (e.error) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", e.text.c_str());
            else ImGui::TextUnformatted(e.text.c_str());
        }
        // Yeni ileti gelince en alta kaydır (kullanıcı yukarı kaydırmadıysa).
        if (scripts.Log().size() != m_consoleSeen && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f) ImGui::SetScrollHereY(1.0f);
        m_consoleSeen = scripts.Log().size();
        ImGui::EndChild();
        ImGui::End();
    }
}
