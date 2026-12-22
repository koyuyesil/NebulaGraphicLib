#pragma once

// Proje Ayarları penceresi: game.json düzenleme (kimlik, bölüm listesi, başlangıç menüsü teması, varsayılan
// grafik ayarları) ve tek tıkla dışa aktarma / oyunu test etme.

#include "EditorUserData.h"
#include "GameExporter.h"
#include "../Runtime/Project/GameProject.h"

#include <functional>
#include <string>

namespace NebulaApp
{
    struct ProjectPanelContext
    {
        void* window = nullptr;                 // iletişim kutularının sahibi
        std::string currentScenePath;           // açık sahne dosyası (boş: kaydedilmemiş)
        std::function<void()> playProject;      // oyuncu programını proje menüsüyle başlat
        std::function<void()> testScene;        // açık sahneyi oyuncu programında dene
        std::function<void()> openInVisualStudio;
        std::function<void()> exportVisualStudio;
    };

    class ProjectSettingsPanel
    {
    public:
        // Açılışta proje yüklenmez: kullanıcı Örnekler'den ya da "Proje aç/oluştur" ile seçer.
        // userData: dışa aktarma hedefi projeye değil kullanıcı verisine yazılır.
        explicit ProjectSettingsPanel(EditorUserData& userData) : m_userData(userData) {}

        // projectFile (UTF-8) varsa okunur, yoksa yeni boş proje olarak açılır (ilk Kaydet'te yazılır).
        void Open(const std::string& projectFile);
        void Close();
        bool HasProject() const { return !m_file.empty(); }
        void Load();
        bool Save();
        GameProject& Project() { return m_project; }
        const std::string& ProjectFile() const { return m_file; }
        bool Dirty() const { return m_dirty; }
        const std::string& Message() const { return m_message; }

        // Dışa aktarmayı başlatır (hedef seçilmemişse sorar). Sonuç pencerede gösterilir.
        void StartExport(void* window);
        bool Exporting() const { return m_exporter.Busy(); }
        // Her karede: arka plan dışa aktarmasını yoklar. Biten olursa true.
        bool Update();

        void Draw(bool* open, const ProjectPanelContext& context);

    private:
        void DrawGeneral();
        void DrawLevels(const ProjectPanelContext& context);
        void DrawMenuTheme();
        void DrawDefaults();
        void DrawExport(const ProjectPanelContext& context);

        EditorUserData& m_userData;
        std::string m_file;                     // boş: proje açık değil
        GameProject m_project;
        bool m_dirty = false;
        std::string m_message;
        GameExporter m_exporter;
        ExportReport m_lastReport;
        bool m_hasReport = false;
        int m_selectedLevel = -1;
    };
}
