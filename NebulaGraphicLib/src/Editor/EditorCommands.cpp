#include "EditorCommands.h"

#include "imgui.h"

#include <algorithm>
#include <cstring>
#include <map>

namespace NebulaApp
{
    bool g_iconFontLoaded = false;

    std::string WithIcon(const char* icon, const std::string& text)
    {
        if (!icon || !g_iconFontLoaded) return text;
        return std::string(icon) + "  " + text;
    }

    std::string FoldForSearch(const std::string& text)
    {
        std::string out;
        out.reserve(text.size());
        for (size_t i = 0; i < text.size(); ++i)
        {
            const unsigned char c = static_cast<unsigned char>(text[i]);
            if (c < 0x80)
            {
                out += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
                continue;
            }
            if (i + 1 < text.size())
            {
                const unsigned char d = static_cast<unsigned char>(text[i + 1]);
                char mapped = 0;
                if (c == 0xC3 && (d == 0x87 || d == 0xA7)) mapped = 'c';       // Ç ç
                else if (c == 0xC3 && (d == 0x96 || d == 0xB6)) mapped = 'o';  // Ö ö
                else if (c == 0xC3 && (d == 0x9C || d == 0xBC)) mapped = 'u';  // Ü ü
                else if (c == 0xC4 && (d == 0x9E || d == 0x9F)) mapped = 'g';  // Ğ ğ
                else if (c == 0xC4 && (d == 0xB0 || d == 0xB1)) mapped = 'i';  // İ ı
                else if (c == 0xC5 && (d == 0x9E || d == 0x9F)) mapped = 's';  // Ş ş
                if (mapped)
                {
                    out += mapped;
                    ++i;
                    continue;
                }
            }
            out += static_cast<char>(c);
        }
        return out;
    }

    namespace
    {
        // Puan: tam alt dize > kelime başı > alt dizi (harfler sırayla). 0 = eşleşmedi. Her kelime ayrı aranır.
        int MatchScore(const std::string& haystack, const std::string& query)
        {
            if (query.empty()) return 1;
            int total = 0;
            size_t start = 0;
            while (start < query.size())
            {
                size_t end = query.find(' ', start);
                if (end == std::string::npos) end = query.size();
                const std::string token = query.substr(start, end - start);
                start = end + 1;
                if (token.empty()) continue;
                const size_t at = haystack.find(token);
                if (at != std::string::npos)
                {
                    const bool wordStart = at == 0 || haystack[at - 1] == ' ' || haystack[at - 1] == ':';
                    total += (wordStart ? 100 : 60) - static_cast<int>(std::min<size_t>(at, 40));
                    continue;
                }
                size_t h = 0;
                for (char c : token)
                {
                    h = haystack.find(c, h);
                    if (h == std::string::npos) return 0;
                    ++h;
                }
                total += 10;
            }
            return total;
        }
    }

    void CommandRegistry::Add(EditorCommand command)
    {
        for (EditorCommand& c : m_commands)
            if (c.id == command.id) { c = std::move(command); return; }
        m_commands.push_back(std::move(command));
    }

    const EditorCommand* CommandRegistry::Find(const std::string& id) const
    {
        for (const EditorCommand& c : m_commands)
            if (c.id == id) return &c;
        return nullptr;
    }

    bool CommandRegistry::Run(const std::string& id)
    {
        const EditorCommand* c = Find(id);
        if (!c || !c->run || !IsEnabled(*c)) return false;
        m_recent.erase(std::remove(m_recent.begin(), m_recent.end(), id), m_recent.end());
        m_recent.insert(m_recent.begin(), id);
        if (m_recent.size() > 12) m_recent.pop_back();
        const std::function<void()> action = c->run; // komut kaydı eylem sırasında değişebilir
        action();
        return true;
    }

    bool CommandRegistry::MenuItem(const std::string& id)
    {
        const EditorCommand* c = Find(id);
        if (!c) return false;
        const std::string label = WithIcon(c->icon, c->label);
        const bool checked = c->checked && c->checked();
        const bool selected = ImGui::MenuItem(label.c_str(), c->shortcut.empty() ? nullptr : c->shortcut.c_str(), checked, IsEnabled(*c));
        if (!c->help.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", c->help.c_str());
        if (selected) return Run(id);
        return false;
    }

    void CommandRegistry::DrawPalette(float dpiScale)
    {
        if (m_openRequest)
        {
            m_openRequest = false;
            m_filter[0] = '\0';
            m_selected = 0;
            m_focusInput = true;
            ImGui::OpenPopup("##commandPalette");
        }
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float width = std::min(640.0f * dpiScale, viewport->WorkSize.x - 40.0f * dpiScale);
        ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + (viewport->WorkSize.x - width) * 0.5f, viewport->WorkPos.y + 60.0f * dpiScale));
        ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
        if (!ImGui::BeginPopup("##commandPalette", ImGuiWindowFlags_NoMove)) return;

        // Eşleşenler: puan, sonra son kullanım. (Önceki karenin metniyle hesaplanır; yazınca bir sonraki karede güncellenir.)
        struct Hit { const EditorCommand* command; int score; };
        std::vector<Hit> hits;
        const std::string query = FoldForSearch(m_filter);
        for (const EditorCommand& c : m_commands)
        {
            if (!c.run) continue;
            const int score = MatchScore(FoldForSearch(c.category + ": " + c.label + " " + c.id), query);
            if (score <= 0) continue;
            const auto recent = std::find(m_recent.begin(), m_recent.end(), c.id);
            const int bonus = recent == m_recent.end() ? 0 : 50 - static_cast<int>(recent - m_recent.begin());
            hits.push_back({ &c, score + (query.empty() ? bonus * 10 : bonus) });
        }
        std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.score > b.score; });

        // Arama kutusu ↑/↓ tuşlarını kendisi alır (geçmiş geri çağırması): klavye gezinmesi odağı listeye kaydırmaz,
        // yazmaya devam edilebilir.
        if (m_focusInput)
        {
            ImGui::SetKeyboardFocusHere();
            m_focusInput = false;
        }
        struct Nav { int* selected; int count; };
        Nav nav{ &m_selected, static_cast<int>(hits.size()) };
        ImGui::SetNextItemWidth(-1.0f);
        const std::string hint = WithIcon(Icon::Search, "Komut ara (ör. kaydet, derle, model, oyun)...");
        if (ImGui::InputTextWithHint("##filter", hint.c_str(), m_filter, sizeof(m_filter), ImGuiInputTextFlags_CallbackHistory,
                [](ImGuiInputTextCallbackData* data) {
                    Nav* n = static_cast<Nav*>(data->UserData);
                    if (n->count <= 0) return 0;
                    if (data->EventKey == ImGuiKey_DownArrow) *n->selected = (*n->selected + 1) % n->count;
                    if (data->EventKey == ImGuiKey_UpArrow) *n->selected = (*n->selected + n->count - 1) % n->count;
                    return 0;
                }, &nav))
            m_selected = 0;
        m_selected = std::clamp(m_selected, 0, std::max(0, static_cast<int>(hits.size()) - 1));
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        std::string toRun;
        if ((ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) && !hits.empty() && IsEnabled(*hits[m_selected].command))
            toRun = hits[m_selected].command->id;

        const float rowHeight = ImGui::GetTextLineHeightWithSpacing();
        ImGui::BeginChild("##results", ImVec2(0.0f, std::min(static_cast<float>(hits.size()), 12.0f) * rowHeight + 8.0f * dpiScale));
        for (int i = 0; i < static_cast<int>(hits.size()); ++i)
        {
            const EditorCommand& c = *hits[i].command;
            const bool enabled = IsEnabled(c);
            ImGui::PushID(c.id.c_str());
            if (!enabled) ImGui::BeginDisabled();
            const std::string label = WithIcon(c.icon, c.category + ": " + c.label);
            if (ImGui::Selectable(label.c_str(), i == m_selected, ImGuiSelectableFlags_None)) toRun = c.id;
            if (i == m_selected) ImGui::SetScrollHereY();
            if (!c.shortcut.empty())
            {
                ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - ImGui::CalcTextSize(c.shortcut.c_str()).x - 4.0f * dpiScale);
                ImGui::TextDisabled("%s", c.shortcut.c_str());
            }
            if (!enabled) ImGui::EndDisabled();
            ImGui::PopID();
        }
        if (hits.empty()) ImGui::TextDisabled("Eşleşen komut yok.");
        ImGui::EndChild();
        ImGui::TextDisabled("↑/↓ seç   Enter çalıştır   Esc kapat   %zu komut", hits.size());
        if (!toRun.empty()) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        if (!toRun.empty()) Run(toRun); // popup kapandıktan sonra (eylem başka popup/diyalog açabilir)
    }

    void CommandRegistry::DrawShortcutTable() const
    {
        std::map<std::string, std::vector<const EditorCommand*>> byCategory;
        std::vector<std::string> order;
        for (const EditorCommand& c : m_commands)
        {
            if (c.shortcut.empty()) continue;
            if (!byCategory.count(c.category)) order.push_back(c.category);
            byCategory[c.category].push_back(&c);
        }
        if (!ImGui::BeginTable("##shortcuts", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) return;
        for (const std::string& category : order)
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::SeparatorText(category.c_str());
            for (const EditorCommand* c : byCategory[category])
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(c->shortcut.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(WithIcon(c->icon, c->label).c_str());
            }
        }
        ImGui::EndTable();
    }
}
