#pragma once

// Proje yöneticisi penceresi: yeni proje (şablondan), proje aç, son projeler.
// Proje değişimi düzenleyiciyi yeni proje klasörüyle yeniden başlatır (içerik kökü sürecin çalışma klasörüdür;
// göreli yol, model ve betik önbelleklerinin hepsi böylece temiz kurulur).

#include "EditorUserData.h"

#include <functional>
#include <string>

namespace NebulaApp
{
    class ProjectManagerPanel
    {
    public:
        explicit ProjectManagerPanel(EditorUserData& userData) : m_userData(userData) {}

        // openProject: seçilen proje klasörünü (UTF-8) açar; hata iletisi döner, boş: başarılı.
        void Draw(bool* open, void* window, const std::function<std::string(const std::string&)>& openProject);

    private:
        EditorUserData& m_userData;
        std::string m_name = "Yeni Oyun";
        std::string m_parent;
        bool m_parentSuggested = false;
        int m_template = 0;
        std::string m_message;
    };
}
