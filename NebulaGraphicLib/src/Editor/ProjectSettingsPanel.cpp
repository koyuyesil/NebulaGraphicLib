#include "ProjectSettingsPanel.h"

#include "App/FileDialogs.h"
#include "EditorCommands.h"
#include "../Runtime/Core/Paths.h"

#include "imgui.h"

#include <algorithm>
#include <filesystem>

namespace NebulaApp
{
    namespace fs = std::filesystem;

    namespace
    {
        // std::string için ImGui metin kutusu (imgui_stdlib olmadan): tampon, boyut değişince büyütülür.
        int ResizeCallback(ImGuiInputTextCallbackData* data)
        {
            if (data->EventFlag == ImGuiInputTextFlags_CallbackResize)
            {
                std::string* str = static_cast<std::string*>(data->UserData);
                str->resize(static_cast<size_t>(data->BufTextLen));
                data->Buf = str->data();
            }
            return 0;
        }

        bool InputString(const char* label, std::string& value, ImGuiInputTextFlags flags = 0)
        {
            return ImGui::InputText(label, value.data(), value.capacity() + 1, flags | ImGuiInputTextFlags_CallbackResize, ResizeCallback, &value);
        }

        bool InputMultiline(const char* label, std::string& value, float height)
        {
            return ImGui::InputTextMultiline(label, value.data(), value.capacity() + 1, ImVec2(-1.0f, height), ImGuiInputTextFlags_CallbackResize,
                ResizeCallback, &value);
        }

        std::string RelativeToRoot(const std::string& path)
        {
            std::error_code ec;
            const fs::path abs = fs::weakly_canonical(fs::u8path(path), ec);
            const fs::path rel = abs.lexically_relative(fs::weakly_canonical(Paths::ContentRoot(), ec));
            if (rel.empty() || *rel.begin() == fs::path("..")) return path;
            return rel.generic_u8string();
        }
    }

    void ProjectSettingsPanel::Open(const std::string& projectFile)
    {
        m_file = projectFile;
        m_message.clear();
        m_selectedLevel = -1;
        Load();
    }

    void ProjectSettingsPanel::Close()
    {
        m_file.clear();
        m_project = GameProject{};
        m_dirty = false;
        m_selectedLevel = -1;
    }

    void ProjectSettingsPanel::Load()
    {
        std::error_code ec;
        if (fs::exists(fs::u8path(m_file), ec))
        {
            std::string error;
            if (!m_project.Load(m_file, &error)) m_message = error;
        }
        else
        {
            m_project = GameProject{};
            m_project.menu.subtitle = "Nebula motoru ile yapılmış bir simülasyon oyunu";
        }
        // Hedef klasör makineye özeldir: kullanıcı verisinden gelir. Eski game.json'daki değer yalnız kayıt yoksa kullanılır.
        if (const ProjectExportTarget* target = m_userData.ExportTarget(Paths::ContentRoot()))
        {
            m_project.exportDir = target->outputDir;
            m_project.exportZip = target->zip;
        }
        m_dirty = false;
    }

    bool ProjectSettingsPanel::Save()
    {
        if (!HasProject()) return false;
        std::string error;
        if (!m_project.Save(m_file, &error)) { m_message = "Kaydedilemedi: " + error; return false; }
        if (!m_project.exportDir.empty() || m_project.exportZip)
        {
            m_userData.SetExportTarget(Paths::ContentRoot(), m_project.exportDir, m_project.exportZip);
            m_userData.Save();
        }
        m_dirty = false;
        m_message = "Kaydedildi: " + m_file;
        return true;
    }

    void ProjectSettingsPanel::StartExport(void* window)
    {
        if (m_exporter.Busy()) return;
        if (m_project.exportDir.empty())
        {
            const std::string dir = PickFolderDialog(window, "Oyunun dışa aktarılacağı klasör", "");
            if (dir.empty()) return;
            m_project.exportDir = dir;
            m_dirty = true;
        }
        if (m_dirty) Save();
        ExportOptions options;
        options.outputDir = m_project.exportDir;
        options.makeZip = m_project.exportZip;
        m_hasReport = false;
        m_message = "Dışa aktarılıyor...";
        m_exporter.Start(m_project, Paths::ContentRoot(), options);
    }

    bool ProjectSettingsPanel::Update()
    {
        ExportReport report;
        if (!m_exporter.Poll(report)) return false;
        m_lastReport = std::move(report);
        m_hasReport = true;
        m_message = m_lastReport.success ? "Dışa aktarıldı: " + m_lastReport.gameDir : "Dışa aktarma başarısız: " + m_lastReport.error;
        return true;
    }

    void ProjectSettingsPanel::Draw(bool* open, const ProjectPanelContext& context)
    {
        if (!ImGui::Begin("Proje ayarları", open)) { ImGui::End(); return; }
        if (!HasProject())
        {
            ImGui::TextWrapped("Açık proje yok. Bir oyun projesi (game.json) bölümleri, başlangıç menüsünü ve dışa aktarma "
                "ayarlarını tutar.");
            ImGui::Spacing();
            if (ImGui::Button(WithIcon(Icon::Add, "Proje oluştur / aç (game.json)").c_str())) Open(GameProject::FileName);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("İçerik kökündeki game.json açılır; yoksa yeni boş proje oluşturulur.");
            ImGui::TextDisabled("Örnek proje: Örnekler > Ay Görevi (oyun projesi)");
            ImGui::End();
            return;
        }

        // Üst çubuk: kaydet, oyna, dışa aktar
        if (ImGui::Button(WithIcon(Icon::Save, m_dirty ? "Kaydet *" : "Kaydet").c_str())) Save();
        ImGui::SameLine();
        if (ImGui::Button(WithIcon(Icon::Play, "Projeyi oyna").c_str()) && context.playProject) { if (m_dirty) Save(); context.playProject(); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Oyuncu programını başlangıç menüsüyle ayrı pencerede açar.");
        ImGui::SameLine();
        ImGui::BeginDisabled(m_exporter.Busy());
        if (ImGui::Button(WithIcon(Icon::Build, m_exporter.Busy() ? "Dışa aktarılıyor..." : "Oyunu dışa aktar").c_str())) StartExport(context.window);
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(WithIcon(Icon::Code, "Visual Studio'da aç").c_str()) && context.openInVisualStudio) context.openInVisualStudio();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Projede .sln yoksa Visual Studio dosyalarını ekler, sonra çözümü açar.");
        ImGui::SameLine();
        if (ImGui::Button(WithIcon(Icon::Folder, "VS projesi olarak ver...").c_str()) && context.exportVisualStudio) context.exportVisualStudio();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Projeyi gömülü SDK ile başka bir klasöre kopyalar; alan kişiye yalnız Visual Studio gerekir.");
        ImGui::TextDisabled("%s", m_file.c_str());
        ImGui::Separator();

        if (ImGui::BeginTabBar("##projectTabs"))
        {
            if (ImGui::BeginTabItem("Genel")) { DrawGeneral(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Bölümler")) { DrawLevels(context); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Başlangıç menüsü")) { DrawMenuTheme(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Varsayılan ayarlar")) { DrawDefaults(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Dışa aktarma")) { DrawExport(context); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
        ImGui::End();
    }

    void ProjectSettingsPanel::DrawGeneral()
    {
        GameProject& p = m_project;
        m_dirty |= InputString("Oyun adı", p.name);
        m_dirty |= InputString("Sürüm", p.version);
        m_dirty |= InputString("Geliştirici", p.developer);
        m_dirty |= InputString("Betik klasörü", p.scriptsDir);
        ImGui::TextUnformatted("Hakkında metni");
        m_dirty |= InputMultiline("##about", p.about, ImGui::GetTextLineHeight() * 6.0f);
    }

    void ProjectSettingsPanel::DrawLevels(const ProjectPanelContext& context)
    {
        GameProject& p = m_project;
        ImGui::TextWrapped("Bölümler oynanma sırasıyla listelenir. \"Başla\" ilk bölümü açar.");
        ImGui::BeginDisabled(context.currentScenePath.empty());
        if (ImGui::Button(WithIcon(Icon::Add, "Açık sahneyi ekle").c_str()))
        {
            GameLevel l;
            l.scene = RelativeToRoot(context.currentScenePath);
            l.title = fs::u8path(l.scene).stem().u8string();
            p.levels.push_back(l);
            m_selectedLevel = static_cast<int>(p.levels.size()) - 1;
            m_dirty = true;
        }
        ImGui::EndDisabled();
        if (context.currentScenePath.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Önce sahneyi kaydedin (Ctrl+S).");
        ImGui::SameLine();
        if (ImGui::Button(WithIcon(Icon::Open, "Sahne dosyası ekle...").c_str()))
        {
            const std::string path = OpenSceneFileDialog(context.window);
            if (!path.empty())
            {
                GameLevel l;
                l.scene = RelativeToRoot(path);
                l.title = fs::u8path(l.scene).stem().u8string();
                p.levels.push_back(l);
                m_selectedLevel = static_cast<int>(p.levels.size()) - 1;
                m_dirty = true;
            }
        }

        if (ImGui::BeginTable("##levels", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp))
        {
            ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 24.0f);
            ImGui::TableSetupColumn("Bölüm");
            ImGui::TableSetupColumn("Sahne");
            ImGui::TableHeadersRow();
            for (int i = 0; i < static_cast<int>(p.levels.size()); ++i)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%d", i + 1);
                ImGui::TableNextColumn();
                if (ImGui::Selectable((p.levels[static_cast<size_t>(i)].title + "##lv" + std::to_string(i)).c_str(), m_selectedLevel == i,
                    ImGuiSelectableFlags_SpanAllColumns)) m_selectedLevel = i;
                ImGui::TableNextColumn();
                std::error_code ec;
                const bool exists = fs::exists(fs::u8path(p.levels[static_cast<size_t>(i)].scene), ec);
                if (!exists) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.35f, 1.0f), "%s (yok)", p.levels[static_cast<size_t>(i)].scene.c_str());
                else ImGui::TextDisabled("%s", p.levels[static_cast<size_t>(i)].scene.c_str());
            }
            ImGui::EndTable();
        }

        if (m_selectedLevel >= 0 && m_selectedLevel < static_cast<int>(p.levels.size()))
        {
            GameLevel& l = p.levels[static_cast<size_t>(m_selectedLevel)];
            ImGui::SeparatorText("Seçili bölüm");
            if (ImGui::Button("Yukarı") && m_selectedLevel > 0)
            {
                std::swap(p.levels[static_cast<size_t>(m_selectedLevel)], p.levels[static_cast<size_t>(m_selectedLevel - 1)]);
                --m_selectedLevel;
                m_dirty = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Aşağı") && m_selectedLevel + 1 < static_cast<int>(p.levels.size()))
            {
                std::swap(p.levels[static_cast<size_t>(m_selectedLevel)], p.levels[static_cast<size_t>(m_selectedLevel + 1)]);
                ++m_selectedLevel;
                m_dirty = true;
            }
            ImGui::SameLine();
            if (ImGui::Button(WithIcon(Icon::Delete, "Kaldır").c_str()))
            {
                p.levels.erase(p.levels.begin() + m_selectedLevel);
                m_selectedLevel = -1;
                m_dirty = true;
                return;
            }
            m_dirty |= InputString("Başlık", l.title);
            m_dirty |= InputString("Açıklama", l.description);
            m_dirty |= InputString("Sahne dosyası", l.scene);
            m_dirty |= InputString("Kimlik", l.id);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("İlerleme kaydı anahtarı. Boşsa sahne dosya adından türetilir.");
            m_dirty |= ImGui::Checkbox("Önceki bölüm bitmeden kilitli", &l.lockedUntilPrevious);
        }
    }

    void ProjectSettingsPanel::DrawMenuTheme()
    {
        MenuTheme& m = m_project.menu;
        m_dirty |= InputString("Başlık", m.title);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Boşsa oyun adı kullanılır.");
        m_dirty |= InputString("Alt başlık", m.subtitle);
        m_dirty |= InputString("Arka plan sahnesi", m.backgroundScene);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Menünün arkasında dönen sahne. Boşsa ilk bölüm.");
        m_dirty |= ImGui::SliderFloat("Arka plan dönüş hızı (°/s)", &m.orbitSpeedDeg, -30.0f, 30.0f, "%.1f");
        m_dirty |= ImGui::Combo("Yerleşim", &m.layout, "Sol sütun\0Orta\0");
        ImGui::SeparatorText("Renkler");
        m_dirty |= ImGui::ColorEdit4("Vurgu", m.accent);
        m_dirty |= ImGui::ColorEdit4("Panel", m.panel);
        m_dirty |= ImGui::ColorEdit4("Metin", m.text);
        m_dirty |= ImGui::ColorEdit4("İkincil metin", m.muted);
        m_dirty |= ImGui::ColorEdit4("Sahne karartması", m.backdrop);
        ImGui::SeparatorText("Öğeler");
        m_dirty |= ImGui::Checkbox("Bölüm seç", &m.showLevelSelect);
        ImGui::SameLine();
        m_dirty |= ImGui::Checkbox("Ayarlar", &m.showSettings);
        ImGui::SameLine();
        m_dirty |= ImGui::Checkbox("Hakkında", &m.showAbout);
        if (ImGui::TreeNode("Metinler"))
        {
            MenuLabels& L = m.labels;
            m_dirty |= InputString("Başla", L.play);
            m_dirty |= InputString("Devam et", L.resume);
            m_dirty |= InputString("Bölüm seç", L.levels);
            m_dirty |= InputString("Ayarlar", L.settings);
            m_dirty |= InputString("Hakkında", L.about);
            m_dirty |= InputString("Çıkış", L.quit);
            m_dirty |= InputString("Geri", L.back);
            m_dirty |= InputString("Duraklatma başlığı", L.pauseTitle);
            m_dirty |= InputString("Yeniden başlat", L.restart);
            m_dirty |= InputString("Ana menü", L.mainMenu);
            ImGui::TreePop();
        }
    }

    void ProjectSettingsPanel::DrawDefaults()
    {
        PlayerSettings& s = m_project.defaults;
        ImGui::TextWrapped("Oyuncunun ilk açılıştaki ayarları. Oyuncu kendi ayarlarını oyundaki Ayarlar ekranından değiştirir.");
        int size[2] = { static_cast<int>(s.width), static_cast<int>(s.height) };
        if (ImGui::InputInt2("Pencere boyutu", size))
        {
            s.width = static_cast<uint32_t>(std::max(320, size[0]));
            s.height = static_cast<uint32_t>(std::max(240, size[1]));
            m_dirty = true;
        }
        m_dirty |= ImGui::Checkbox("Tam ekran", &s.fullscreen);
        int backend = s.backend == "opengl" ? 1 : 0;
        if (ImGui::Combo("Grafik arayüzü", &backend, "Direct3D 11\0OpenGL\0")) { s.backend = backend == 1 ? "opengl" : "d3d11"; m_dirty = true; }
        m_dirty |= ImGui::Checkbox("Dikey eşitleme", &s.vsync);
        m_dirty |= ImGui::Checkbox("MSAA", &s.antialiasing);
        m_dirty |= ImGui::Checkbox("Bloom", &s.bloom);
        {
            const char* ids[] = { "shell", "layered", "volumetric" };
            int cloud = s.clouds == "volumetric" ? 2 : s.clouds == "layered" ? 1 : 0;
            if (ImGui::Combo("Bulutlar", &cloud, "İnce örtü\0Katmanlı (yaklaşık yöntem)\0Hacimsel\0")) { s.clouds = ids[cloud]; m_dirty = true; }
        }
        m_dirty |= ImGui::SliderFloat("Pozlama", &s.exposure, 0.25f, 4.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
    }

    void ProjectSettingsPanel::DrawExport(const ProjectPanelContext& context)
    {
        GameProject& p = m_project;
        ImGui::TextWrapped("Dışa aktarma; bölüm sahnelerini, başvurdukları model ve dokuları, Release olarak derlenmiş betikleri, "
            "oyuncu programını ve MSVC çalışma zamanı DLL'lerini tek klasöre toplar. Çıkan klasör Visual Studio olmayan makinede çalışır.");
        m_dirty |= InputString("Hedef klasör", p.exportDir);
        ImGui::SameLine();
        if (ImGui::Button("Seç..."))
        {
            const std::string dir = PickFolderDialog(context.window, "Oyunun dışa aktarılacağı klasör", p.exportDir);
            if (!dir.empty()) { p.exportDir = dir; m_dirty = true; }
        }
        m_dirty |= ImGui::Checkbox("Zip arşivi de oluştur", &p.exportZip);

        bool debugPlayer = false;
        const fs::path player = GameExporter::FindPlayerExecutable(&debugPlayer);
        if (player.empty()) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.35f, 1.0f), "NebulaPlayer.exe bulunamadı (NebulaPlayer projesini derleyin).");
        else if (debugPlayer) ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "Oyuncu programı Debug: dağıtım için Release derleyin.");
        else ImGui::TextDisabled("Oyuncu: %s", player.u8string().c_str());
        if (GameExporter::FindCrtRedistDirectory().empty())
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "MSVC çalışma zamanı bulunamadı: hedefte VC++ paketi gerekebilir.");

        ImGui::BeginDisabled(m_exporter.Busy() || p.levels.empty());
        if (ImGui::Button(WithIcon(Icon::Build, "Dışa aktar").c_str())) StartExport(context.window);
        ImGui::EndDisabled();
        if (m_hasReport && m_lastReport.success)
        {
            ImGui::SameLine();
            if (ImGui::Button(WithIcon(Icon::Folder, "Klasörü aç").c_str())) OpenInShell(m_lastReport.gameDir);
            ImGui::SameLine();
            if (ImGui::Button(WithIcon(Icon::Play, "Dışa aktarılan oyunu çalıştır").c_str())) OpenInShell(m_lastReport.exePath);
        }

        if (!m_message.empty()) ImGui::TextWrapped("%s", m_message.c_str());
        if (m_hasReport)
        {
            ImGui::BeginChild("##exportLog", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
            for (const std::string& line : m_lastReport.log) ImGui::TextUnformatted(line.c_str());
            for (const std::string& line : m_lastReport.warnings) ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "Uyarı: %s", line.c_str());
            ImGui::EndChild();
        }
    }
}
