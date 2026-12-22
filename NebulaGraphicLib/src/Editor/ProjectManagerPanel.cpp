#include "ProjectManagerPanel.h"

#include "App/FileDialogs.h"
#include "EditorCommands.h"
#include "ProjectGenerator.h"

#include "imgui.h"

#include <filesystem>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#endif

namespace NebulaApp
{
    namespace fs = std::filesystem;

    namespace
    {
        // Yeni projenin önerilen üst klasörü: son projenin yanı, yoksa Belgeler.
        std::string SuggestedParent(const EditorUserData& userData)
        {
            std::error_code ec;
            for (const RecentProject& p : userData.RecentProjects())
                if (const fs::path parent = fs::u8path(p.root).parent_path(); fs::is_directory(parent, ec)) return parent.u8string();
            std::string documents;
#if defined(_WIN32)
            PWSTR path = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &path))) documents = fs::path(path).u8string();
            CoTaskMemFree(path);
#endif
            return documents;
        }

        bool InputString(const char* label, std::string& value)
        {
            return ImGui::InputText(label, value.data(), value.capacity() + 1, ImGuiInputTextFlags_CallbackResize,
                [](ImGuiInputTextCallbackData* data) {
                    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize)
                    {
                        std::string* str = static_cast<std::string*>(data->UserData);
                        str->resize(static_cast<size_t>(data->BufTextLen));
                        data->Buf = str->data();
                    }
                    return 0;
                }, &value);
        }
    }

    void ProjectManagerPanel::Draw(bool* open, void* window, const std::function<std::string(const std::string&)>& openProject)
    {
        if (!m_parentSuggested)
        {
            m_parentSuggested = true;
            if (m_parent.empty()) m_parent = SuggestedParent(m_userData);
        }
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(1.0f);   // panellerin üstünde yüzer: arkadaki yazılar karışmasın
        ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 38.0f, ImGui::GetFontSize() * 30.0f), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Proje yöneticisi", open)) { ImGui::End(); return; }

        const auto tryOpen = [&](const std::string& root) {
            m_message = openProject(root);
        };

        ImGui::SeparatorText("Son projeler");
        if (m_userData.RecentProjects().empty()) ImGui::TextDisabled("Henüz açılmış proje yok.");
        std::string toOpen, toRemove;
        for (size_t i = 0; i < m_userData.RecentProjects().size(); ++i)
        {
            const RecentProject& p = m_userData.RecentProjects()[i];
            ImGui::PushID(static_cast<int>(i));
            std::error_code ec;
            const bool exists = fs::exists(fs::u8path(p.root) / GameProject::FileName, ec);
            ImGui::BeginDisabled(!exists);
            if (ImGui::Button(WithIcon(Icon::Open, "Aç").c_str())) toOpen = p.root;
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("Kaldır")) toRemove = p.root;
            ImGui::SetItemTooltip("Yalnız listeden çıkarır; dosyalara dokunmaz.");
            ImGui::SameLine();
            ImGui::TextUnformatted(p.name.empty() ? p.root.c_str() : p.name.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%s%s", p.root.c_str(), exists ? "" : "  (bulunamadı)");
            ImGui::PopID();
        }
        if (!toRemove.empty()) { m_userData.RemoveRecent(toRemove); m_userData.Save(); }
        if (ImGui::Button(WithIcon(Icon::Folder, "Proje klasörü aç...").c_str()))
        {
            const std::string dir = PickFolderDialog(window, "game.json dosyasını içeren klasör", "");
            if (!dir.empty()) toOpen = dir;
        }
        if (!toOpen.empty()) tryOpen(toOpen);

        ImGui::SeparatorText("Yeni proje");
        InputString("Ad", m_name);
        InputString("Üst klasör", m_parent);
        ImGui::SameLine();
        if (ImGui::Button("Seç..."))
        {
            const std::string dir = PickFolderDialog(window, "Projenin oluşturulacağı üst klasör", m_parent);
            if (!dir.empty()) m_parent = dir;
        }
        const auto& templates = ProjectGenerator::Templates();
        for (int i = 0; i < static_cast<int>(templates.size()); ++i)
        {
            const ProjectTemplate& t = templates[static_cast<size_t>(i)];
            if (ImGui::RadioButton(t.name, m_template == i)) m_template = i;
            ImGui::SameLine();
            ImGui::TextDisabled("%s", t.description);
        }
        if (!m_parent.empty())
            ImGui::TextDisabled("Oluşacak klasör: %s", (fs::u8path(m_parent) / fs::u8path(ProjectGenerator::FileNameOf(m_name))).u8string().c_str());
        else ImGui::TextDisabled("Oluşturmak için bir üst klasör seçin.");
        if (m_name.empty()) ImGui::TextDisabled("Projeye bir ad verin.");
        ImGui::BeginDisabled(m_parent.empty() || m_name.empty());
        if (ImGui::Button(WithIcon(Icon::Add, "Oluştur ve aç").c_str()))
        {
            const ProjectResult r = ProjectGenerator::Create(m_name, fs::u8path(m_parent), templates[static_cast<size_t>(m_template)].id);
            if (r.success) tryOpen(r.root.u8string());
            else m_message = r.error;
        }
        ImGui::EndDisabled();
        if (!m_message.empty()) ImGui::TextWrapped("%s", m_message.c_str());
        ImGui::End();
    }
}
