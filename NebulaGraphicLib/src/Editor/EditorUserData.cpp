#include "EditorUserData.h"

#include "../Runtime/Core/Json.h"
#include "../Runtime/Core/Paths.h"

#include <algorithm>

namespace NebulaApp
{
    namespace fs = std::filesystem;

    EditorUserData::EditorUserData(fs::path file) : m_file(std::move(file))
    {
        if (m_file.empty()) m_file = Paths::UserDataDirectory("NebulaEditor") / "user.json";
        Json j;
        if (!Json::LoadFile(m_file.u8string(), j, nullptr)) return;
        for (const Json& r : j["recentProjects"].Items())
        {
            RecentProject p{ r["root"].AsString(""), r["name"].AsString("") };
            if (!p.root.empty() && m_recent.size() < MaxRecentProjects) m_recent.push_back(std::move(p));
        }
        for (const Json& e : j["exports"].Items())
        {
            ProjectExportTarget t{ e["root"].AsString(""), e["outputDir"].AsString(""), e["zip"].AsBool(false) };
            if (!t.root.empty()) m_exports.push_back(std::move(t));
        }
    }

    std::string EditorUserData::Key(const fs::path& root)
    {
        std::error_code ec;
        fs::path p = fs::weakly_canonical(root, ec);
        if (ec) p = root;
        if (!p.has_filename()) p = p.parent_path();   // sondaki ayırıcı aynı klasörü iki kayda bölmesin
        return p.u8string();
    }

    void EditorUserData::PushRecent(const fs::path& root, const std::string& name)
    {
        const std::string key = Key(root);
        RemoveRecent(key);
        m_recent.insert(m_recent.begin(), { key, name });
        if (m_recent.size() > MaxRecentProjects) m_recent.resize(MaxRecentProjects);
    }

    void EditorUserData::RemoveRecent(const std::string& root)
    {
        m_recent.erase(std::remove_if(m_recent.begin(), m_recent.end(), [&](const RecentProject& p) { return p.root == root; }), m_recent.end());
    }

    const ProjectExportTarget* EditorUserData::ExportTarget(const fs::path& root) const
    {
        const std::string key = Key(root);
        for (const ProjectExportTarget& t : m_exports)
            if (t.root == key) return &t;
        return nullptr;
    }

    void EditorUserData::SetExportTarget(const fs::path& root, const std::string& outputDir, bool zip)
    {
        const std::string key = Key(root);
        for (ProjectExportTarget& t : m_exports)
            if (t.root == key) { t.outputDir = outputDir; t.zip = zip; return; }
        m_exports.push_back({ key, outputDir, zip });
    }

    bool EditorUserData::Save() const
    {
        Json j = Json::MakeObject();
        Json recent = Json::MakeArray();
        for (const RecentProject& p : m_recent)
        {
            Json r = Json::MakeObject();
            r.Set("root", p.root);
            r.Set("name", p.name);
            recent.Push(std::move(r));
        }
        j.Set("recentProjects", std::move(recent));
        Json exports = Json::MakeArray();
        for (const ProjectExportTarget& t : m_exports)
        {
            Json e = Json::MakeObject();
            e.Set("root", t.root);
            e.Set("outputDir", t.outputDir);
            e.Set("zip", t.zip);
            exports.Push(std::move(e));
        }
        j.Set("exports", std::move(exports));
        return j.SaveFile(m_file.u8string(), nullptr);
    }
}
