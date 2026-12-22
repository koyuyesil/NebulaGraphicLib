#pragma once

// Düzenleyicinin kullanıcıya ve makineye özel verisi (%APPDATA%/NebulaEditor/user.json): son projeler ve proje başına
// son dışa aktarma hedefi. Mutlak yollar proje dosyasına (game.json) girmez; proje başka makinede de aynı kalır.

#include <filesystem>
#include <string>
#include <vector>

namespace NebulaApp
{
    struct RecentProject
    {
        std::string root;   // proje klasörü (mutlak, UTF-8)
        std::string name;   // game.json adı (liste için; açılınca güncellenir)
    };

    struct ProjectExportTarget
    {
        std::string root;
        std::string outputDir;
        bool zip = false;
    };

    class EditorUserData
    {
    public:
        static constexpr size_t MaxRecentProjects = 10;

        // file boşsa varsayılan yer kullanılır (testler geçici dosya verir).
        explicit EditorUserData(std::filesystem::path file = {});

        const std::vector<RecentProject>& RecentProjects() const { return m_recent; }
        void PushRecent(const std::filesystem::path& root, const std::string& name);
        void RemoveRecent(const std::string& root);

        // Projenin dışa aktarma hedefi; kayıt yoksa nullptr.
        const ProjectExportTarget* ExportTarget(const std::filesystem::path& root) const;
        void SetExportTarget(const std::filesystem::path& root, const std::string& outputDir, bool zip);

        bool Save() const;

    private:
        static std::string Key(const std::filesystem::path& root);

        std::filesystem::path m_file;
        std::vector<RecentProject> m_recent;
        std::vector<ProjectExportTarget> m_exports;
    };
}
