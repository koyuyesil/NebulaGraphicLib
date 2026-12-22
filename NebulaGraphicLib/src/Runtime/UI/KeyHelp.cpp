#include "KeyHelp.h"

#include "../../Engine/Control/KeyLayout.h"

#include "imgui.h"

#include <cstring>
#include <string>

namespace NebulaApp
{
    namespace KL = Nebula::KeyLayout;

    void DrawKeyLayoutTable(float dpi)
    {
        const ImGuiTableFlags flags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg | ImGuiTableFlags_PadOuterX;
        if (!ImGui::BeginTable("##keylayout", 2, flags)) return;
        ImGui::TableSetupColumn("Tuş", ImGuiTableColumnFlags_WidthFixed, 150.0f * dpi);
        ImGui::TableSetupColumn("Görev", ImGuiTableColumnFlags_WidthStretch);
        const char* group = nullptr;
        for (int i = 0; i < KL::Count(); ++i)
        {
            const KL::Binding& b = KL::At(i);
            if (!group || std::strcmp(group, b.group) != 0)
            {
                group = b.group;
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Dummy(ImVec2(0.0f, 4.0f * dpi));
                ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), "%s", group);
            }
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(KL::KeysText(b.action).c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::TextWrapped("%s", b.text);
        }
        // Fare (tuş düzeninin parçası değil; sabit)
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted("Sağ tık + tekerlek");
        ImGui::TableSetColumnIndex(1);
        ImGui::TextWrapped("Dürbün yakınlaştırma (gök haritasında boyut)");
        ImGui::EndTable();
    }

    void DrawKeyHelpWindow(bool& open, float dpi)
    {
        if (!open) return;
        const ImGuiIO& io = ImGui::GetIO();
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(620.0f * dpi, 0.0f), ImGuiCond_Always);
        ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(io.DisplaySize.x * 0.95f, io.DisplaySize.y * 0.9f));
        ImGui::SetNextWindowBgAlpha(0.92f);
        const ImGuiWindowFlags wf = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize;
        if (ImGui::Begin("Tuş düzeni  (F1 kapatır)###keyhelp", &open, wf))
        {
            ImGui::TextDisabled("Tuşlar klavyedeki yerlerine bağlıdır; adlar şu anki klavye dilindedir.");
            DrawKeyLayoutTable(dpi);
        }
        ImGui::End();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) open = false;
    }
}
