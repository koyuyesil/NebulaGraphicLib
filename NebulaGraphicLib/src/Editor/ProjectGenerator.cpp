#include "ProjectGenerator.h"

#include "../Engine/Scene/SceneSerializer.h"
#include "../Runtime/Core/Paths.h"
#include "NebulaVersion.h"

#include <algorithm>
#include <fstream>
#include <sstream>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#pragma comment(lib, "ole32.lib")
#endif

namespace NebulaApp
{
    namespace fs = std::filesystem;

    namespace
    {
        constexpr const char* ExportMarker = ".nebula-vs-export";
        constexpr const char* LocalPropsMarker = "Nebula düzenleyicisi yazdı.";

        bool ReadFile(const fs::path& p, std::string& text)
        {
            std::ifstream in(p, std::ios::binary);
            if (!in) return false;
            std::ostringstream b;
            b << in.rdbuf();
            text = b.str();
            return true;
        }

        bool WriteFile(const fs::path& p, const std::string& text)
        {
            std::error_code ec;
            fs::create_directories(p.parent_path(), ec);
            std::ofstream out(p, std::ios::binary);
            out << text;
            return static_cast<bool>(out);
        }

        void ReplaceAll(std::string& s, const std::string& from, const std::string& to)
        {
            for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
        }

        std::string XmlEscape(std::string s)
        {
            ReplaceAll(s, "&", "&amp;");
            ReplaceAll(s, "'", "%27");
            ReplaceAll(s, "$", "%24");
            ReplaceAll(s, "@", "%40");
            ReplaceAll(s, ";", "%3B");
            return s;
        }

        // Proje GUID'i rastgeledir (RFC 9562 sürüm 4, CoCreateGuid): aynı çözüme iki oyun eklenince çakışmaz.
        std::string NewGuid()
        {
#if defined(_WIN32)
            GUID g{};
            wchar_t text[64] = {};
            if (FAILED(CoCreateGuid(&g)) || StringFromGUID2(g, text, 64) == 0) return {};
            std::string s;
            for (const wchar_t* c = text; *c; ++c) s += static_cast<char>(*c);
            return s;
#else
            return {};
#endif
        }

        std::string EnvironmentPath(const wchar_t* name)
        {
#if defined(_WIN32)
            wchar_t value[32768] = {};
            const DWORD n = GetEnvironmentVariableW(name, value, static_cast<DWORD>(std::size(value)));
            return n > 0 && n < std::size(value) ? fs::path(value).u8string() : std::string();
#else
            (void)name;
            return {};
#endif
        }

        bool IsPackage(const fs::path& dir)
        {
            std::error_code ec;
            return fs::exists(dir / "NebulaSDK.props", ec) && fs::exists(dir / "lib/x64/Release/NebulaPlayerLib.lib", ec);
        }

        // İlk şablonla üretilmiş Game.vcxproj yalnız game.json'u listeler: sahne, görev, nesne ve varlık dosyaları eklenir.
        // Elle değiştirilmiş proje dosyasına (şablon satırı yoksa ya da içerik zaten listeliyse) dokunulmaz.
        bool AddContentItems(const fs::path& project)
        {
            std::string text;
            const std::string line = "    <None Include=\"..\\game.json\" />";
            if (!ReadFile(project, text) || text.find("..\\Scenes\\") != std::string::npos) return true;
            const size_t at = text.find(line);
            if (at == std::string::npos) return true;
            const std::string newline = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
            std::string items;
            for (const char* folder : { "Scenes", "Missions", "Objects", "Assets" })
                items += newline + "    <None Include=\"..\\" + folder + "\\**\\*\" />";
            text.insert(at + line.size(), items);
            return WriteFile(project, text);
        }

        const char* ScriptSource = R"cpp(// Oyun kuralları burada yazılır. Başvuru: NebulaScript.h (düzenleyicide Kod > Betik API başvurusu).
#include "NebulaScript.h"
using namespace Nebula::Scripting;

// Bölüm süresini ekranda gösterir. Nesneye Özellikler > Betik bölümünden bağlanır.
class SureSayaci : public Script
{
public:
    void OnUpdate(float dt) override
    {
        m_time += dt;
        Hud("Süre", "%.1f s", m_time);
    }

private:
    float m_time = 0.0f;
};
NEBULA_SCRIPT(SureSayaci)
)cpp";
    }

    const std::vector<ProjectTemplate>& ProjectGenerator::Templates()
    {
        static const std::vector<ProjectTemplate> list = {
            { "bos", "Boş", "Tek sahne: zemin ve ışık. Sıfırdan başlamak için." },
            { "fizik", "Fizik oyunu", "Oyuncu topu, engeller ve toplanabilirler; süre sayacı betiği bağlı." },
            { "uzay", "Uzay görevi", "Newton kütleçekimiyle iki cisimli yörünge; ek varlık dosyası gerekmez." },
        };
        return list;
    }

    std::string ProjectGenerator::FileNameOf(const std::string& projectName)
    {
        std::string name = Paths::SanitizeFileName(projectName);
        name.erase(std::remove_if(name.begin(), name.end(), [](char c) { return c == ' ' || c == '_'; }), name.end());
        // MSBuild ve çözüm dosyasında özel anlamı olan karakterler.
        name.erase(std::remove_if(name.begin(), name.end(), [](char c) { return std::string("%$@;'(),=&").find(c) != std::string::npos; }), name.end());
        return name.empty() ? std::string("Oyun") : name;
    }

    fs::path ProjectGenerator::FindSolution(const fs::path& root)
    {
        std::error_code ec;
        std::vector<fs::path> found;
        for (const auto& e : fs::directory_iterator(root, ec))
            if (e.is_regular_file(ec) && e.path().extension() == ".sln") found.push_back(e.path());
        std::sort(found.begin(), found.end());
        return found.empty() ? fs::path{} : found.front();
    }

    fs::path ProjectGenerator::FindSdkFiles()
    {
        const fs::path exe = Paths::ExecutableDirectory();
        std::error_code ec;
        for (const fs::path& c : { exe / "Editor", exe.parent_path(), exe.parent_path().parent_path() / "sdk" })   // çıktı, SDK/bin, motor kaynağı
            if (fs::exists(c / "templates/VisualStudio/Game.sln", ec)) return c;
        return FindSdkPackage();
    }

    fs::path ProjectGenerator::FindSdkPackage()
    {
        const fs::path exe = Paths::ExecutableDirectory();
        const std::string version = NEBULA_ENGINE_VERSION;
        const std::string line = version.substr(0, version.rfind('.'));
        std::vector<fs::path> candidates;
        if (const std::string env = EnvironmentPath(L"NEBULA_SDK"); !env.empty()) candidates.push_back(fs::u8path(env));
        candidates.push_back(exe.parent_path());                              // NebulaSDK/bin/NebulaEditor.exe
        candidates.push_back(exe.parent_path() / "NebulaSDK" / line);         // x64/Release → x64/NebulaSDK/0.1
        if (const std::string local = EnvironmentPath(L"LOCALAPPDATA"); !local.empty()) candidates.push_back(fs::u8path(local) / "NebulaSDK" / line);
        for (const fs::path& c : candidates)
            if (IsPackage(c)) return c;
        return {};
    }

    ProjectResult ProjectGenerator::AddVisualStudioFiles(const fs::path& root)
    {
        ProjectResult r;
        r.root = root;
        GameProject project;
        if (!project.Load((root / GameProject::FileName).u8string(), &r.error)) return r;
        const fs::path files = FindSdkFiles();
        if (files.empty()) { r.error = "SDK şablonları bulunamadı (sdk/templates)."; return r; }
        const fs::path templates = files / "templates" / "VisualStudio";

        const std::string fileName = FileNameOf(project.name);
        const std::string gameGuid = NewGuid(), scriptsGuid = NewGuid();
        if (gameGuid.empty() || scriptsGuid.empty()) { r.error = "Proje kimliği (GUID) üretilemedi."; return r; }
        const fs::path existing = FindSolution(root);
        struct File { const char* source; fs::path target; };
        const std::vector<File> list = {
            { "Game.sln", existing.empty() ? fs::path(fs::u8path(fileName + ".sln")) : existing.filename() },
            { "Nebula.props", "Nebula.props" },
            { "Nebula.local.props.example", "Nebula.local.props.example" },
            { "gitignore", ".gitignore" },
            { "Source/Game.vcxproj", "Source/Game.vcxproj" },
            { "Source/Game.vcxproj.filters", "Source/Game.vcxproj.filters" },
            { "Source/main.cpp", "Source/main.cpp" },
            { "Scripts/Scripts.vcxproj", "Scripts/Scripts.vcxproj" },
        };
        // Çözüm ile proje dosyaları aynı GUID'leri taşır; biri var biri yoksa yarım bir çözüm üretilirdi.
        std::error_code ec;
        const bool anyProject = fs::exists(root / "Source/Game.vcxproj", ec) || fs::exists(root / "Scripts/Scripts.vcxproj", ec);
        const bool allProjects = fs::exists(root / "Source/Game.vcxproj", ec) && fs::exists(root / "Scripts/Scripts.vcxproj", ec) && !existing.empty();
        if ((anyProject || !existing.empty()) && !allProjects)
        {
            r.error = "Projede Visual Studio dosyalarının yalnız bir kısmı var (.sln, Source/Game.vcxproj, Scripts/Scripts.vcxproj). "
                      "Üçü birlikte olmalı; eksikleri geri getirin ya da kalanları silip yeniden deneyin.";
            return r;
        }
        // Aynı adlı ama SDK'yı bulmayan bir Nebula.props varsa üretilen çözüm derlenemez: sessizce yarım bırakılmaz.
        if (std::string props; ReadFile(root / "Nebula.props", props) && props.find("NebulaSdkDir") == std::string::npos)
        {
            r.error = "Klasörde oyun projesine ait olmayan bir Nebula.props var; Visual Studio dosyaları eklenmedi: " + (root / "Nebula.props").u8string();
            return r;
        }
        for (const File& f : list)
        {
            const fs::path target = root / f.target;
            if (fs::exists(target, ec)) continue;
            std::string text;
            if (!ReadFile(templates / f.source, text)) { r.error = "Şablon okunamadı: " + (templates / f.source).u8string(); return r; }
            ReplaceAll(text, "{{GAME_GUID}}", gameGuid);
            ReplaceAll(text, "{{SCRIPTS_GUID}}", scriptsGuid);
            ReplaceAll(text, "{{EXE}}", XmlEscape(fileName));
            if (!WriteFile(target, text)) { r.error = "Yazılamadı: " + target.u8string(); return r; }
        }
        if (!AddContentItems(root / "Source/Game.vcxproj")) { r.error = "Yazılamadı: " + (root / "Source/Game.vcxproj").u8string(); return r; }
        // Sürüm alanı olmayan eski proje: derleme SDK sürümünü game.json'dan okur.
        if (project.engineVersion.empty())
        {
            project.engineVersion = NEBULA_ENGINE_VERSION;
            if (!project.Save((root / GameProject::FileName).u8string(), &r.error)) return r;
        }
        if (!EnsureSdkPath(root, &r.error)) return r;
        r.solution = FindSolution(root);
        r.success = true;
        return r;
    }

    bool ProjectGenerator::EnsureSdkPath(const fs::path& root, std::string* error)
    {
        std::error_code ec;
        const auto hasProps = [&](const fs::path& dir) { return fs::exists(dir / "NebulaSDK.props", ec); };
        std::string props;
        if (!ReadFile(root / "Nebula.props", props) || props.find("Nebula.local.props") == std::string::npos || hasProps(root / "NebulaSDK")) return true;
        const fs::path package = FindSdkPackage();
        if (package.empty()) return true;

        const fs::path file = root / "Nebula.local.props";
        const std::string path = XmlEscape(package.lexically_normal().u8string());
        std::string current;
        if (ReadFile(file, current))
        {
            // Kullanıcının dosyasına ve hâlâ geçerli olan kendi kaydımıza dokunulmaz.
            if (current.find(LocalPropsMarker) == std::string::npos || current.find(">" + path + "\\<") != std::string::npos) return true;
        }
        else
        {
            // Nebula.props'un arama sırası: NEBULA_SDK, sonra kurulu SDK.
            const std::string env = EnvironmentPath(L"NEBULA_SDK"), local = EnvironmentPath(L"LOCALAPPDATA");
            const std::string version = NEBULA_ENGINE_VERSION;
            if (!env.empty() ? hasProps(fs::u8path(env))
                : !local.empty() && hasProps(fs::u8path(local) / "NebulaSDK" / version.substr(0, version.rfind('.')))) return true;
        }
        if (WriteFile(file, std::string("<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<!-- ") + LocalPropsMarker +
            " Bu makineye özeldir, git'e girmez. Elle düzenlemek için bu satırı silin. -->\n"
            "<Project xmlns=\"http://schemas.microsoft.com/developer/msbuild/2003\">\n  <PropertyGroup>\n    <NebulaSdkDir>" + path +
            "\\</NebulaSdkDir>\n  </PropertyGroup>\n</Project>\n")) return true;
        if (error) *error = "Yazılamadı: " + file.u8string();
        return false;
    }

    ProjectResult ProjectGenerator::Create(const std::string& name, const fs::path& parent, const std::string& templateId)
    {
        ProjectResult r;
        const auto fail = [&](const std::string& message) { r.success = false; r.error = message; return r; };
        if (name.find_first_not_of(" \t") == std::string::npos) return fail("Proje adı boş.");
        const auto& templates = Templates();
        if (std::none_of(templates.begin(), templates.end(), [&](const ProjectTemplate& t) { return templateId == t.id; }))
            return fail("Bilinmeyen şablon: " + templateId);
        std::error_code ec;
        if (!fs::is_directory(parent, ec)) return fail("Klasör yok: " + parent.u8string());
        const fs::path root = parent / fs::u8path(FileNameOf(name));
        if (fs::exists(root, ec) && !(fs::is_directory(root, ec) && fs::is_empty(root, ec))) return fail("Bu klasör zaten var ve boş değil: " + root.u8string());
        for (const char* dir : { "Scenes", "Scripts", "Source", "Missions", "Objects", "Assets" })
        {
            fs::create_directories(root / dir, ec);
            if (ec) return fail("Klasör oluşturulamadı: " + (root / dir).u8string() + " (" + ec.message() + ")");
        }
        r.root = root;

        // Başlangıç sahnesi şablon dosyasıdır (sdk/templates/Scenes/<şablon>.nscene); kodda sahne üretilmez.
        const fs::path sceneTemplate = FindSdkFiles() / "templates" / "Scenes" / (templateId + ".nscene");
        Nebula::Scene scene;
        if (!Nebula::SceneSerializer::Load(scene, sceneTemplate.u8string(), &r.error)) return fail("Şablon sahnesi okunamadı: " + sceneTemplate.u8string() + " (" + r.error + ")");
        scene.name = name;
        // Başlangıç nesneleri (top, blok, zemin, ışık, oyuncu…): projenin kendi dosyaları olur.
        fs::copy(FindSdkFiles() / "templates" / "Assets", root / "Assets", fs::copy_options::recursive | fs::copy_options::skip_existing, ec);
        if (ec) return fail("Şablon nesneleri kopyalanamadı: " + ec.message());
        if (!Nebula::SceneSerializer::Save(scene, (root / "Scenes/Bolum1.nscene").u8string(), &r.error)) return fail("Sahne yazılamadı: " + r.error);
        if (!WriteFile(root / "Scripts/Oyun.cpp", ScriptSource)) return fail("Betik yazılamadı.");

        GameProject project;
        project.name = name;
        project.engineVersion = NEBULA_ENGINE_VERSION;
        project.levels.push_back({ "bolum1", "Bölüm 1", "", "Scenes/Bolum1.nscene", false });
        if (!project.Save((root / GameProject::FileName).u8string(), &r.error)) return fail(r.error);

        ProjectResult vs = AddVisualStudioFiles(root);
        if (!vs.success) return fail(vs.error);
        return vs;
    }

    ProjectResult ProjectGenerator::ExportVisualStudio(const fs::path& root, const fs::path& outputDir)
    {
        ProjectResult r;
        const auto fail = [&](const std::string& message) { r.success = false; r.error = message; return r; };
        const fs::path package = FindSdkPackage();
        if (package.empty()) return fail("Derlenmiş NebulaSDK bulunamadı. Motor çözümünde \"SDK Yayınla\" projesini derleyin (extras/tools/build_sdk.py --install).");
        if (FindSolution(root).empty()) return fail("Projede .sln yok. Önce \"Visual Studio'da aç\" ile Visual Studio dosyalarını ekleyin.");
        std::error_code ec;
        const fs::path source = fs::weakly_canonical(root, ec);
        const fs::path target = fs::weakly_canonical(outputDir, ec) / fs::u8path(source.filename().u8string() + "_VS");
        const fs::path inside = target.lexically_relative(source);
        if (!inside.empty() && *inside.begin() != fs::path("..")) return fail("Hedef, proje klasörünün içinde olamaz: " + target.u8string());
        if (fs::exists(target, ec))
        {
            // Yalnız bu işlevin ürettiği klasör silinir (işaret dosyası taşır).
            if (!fs::exists(target / ExportMarker, ec)) return fail("Hedefte aynı adda başka bir klasör var: " + target.u8string());
            fs::remove_all(target, ec);
            if (ec) return fail("Eski çıktı silinemedi: " + ec.message());
        }
        fs::create_directories(target, ec);
        if (ec) return fail("Klasör oluşturulamadı: " + target.u8string());
        WriteFile(target / ExportMarker, "Nebula \"VS projesi olarak ver\" çıktısı. Yeniden verildiğinde bu klasör silinip yeniden yazılır.\n");

        // Derleme çıktıları, sürüm denetimi ve makineye özel dosyalar kopyalanmaz.
        const std::vector<std::string> skipDirs = { ".git", ".vs", ".build", "bin", "obj", "x64", "NebulaSDK" };
        const std::vector<std::string> skipFiles = { "Nebula.local.props", "imgui_viewer.ini", "recent_scenes.txt" };
        for (auto it = fs::recursive_directory_iterator(source, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        {
            const std::string file = it->path().filename().u8string();
            if (it->is_directory())
            {
                // bin, obj ve x64 yalnız kökte derleme çıktısıdır; alt klasörde içerik olabilir.
                const bool rootOnly = file == "bin" || file == "obj" || file == "x64" || file == "NebulaSDK";
                if (std::find(skipDirs.begin(), skipDirs.end(), file) != skipDirs.end() && (!rootOnly || it.depth() == 0)) it.disable_recursion_pending();
                continue;
            }
            if (!it->is_regular_file() || it->path().extension() == ".user" || std::find(skipFiles.begin(), skipFiles.end(), file) != skipFiles.end()) continue;
            const fs::path to = target / it->path().lexically_relative(source);
            std::error_code copy;
            fs::create_directories(to.parent_path(), copy);
            fs::copy_file(it->path(), to, fs::copy_options::overwrite_existing, copy);
            if (copy) return fail("Kopyalanamadı: " + it->path().u8string() + " (" + copy.message() + ")");
        }
        if (ec) return fail("Proje klasörü okunamadı: " + ec.message());

        // Gömülü SDK: düzenleyici ve şablonlar dışında her şey (oyunu derlemek için gerekenler).
        fs::create_directories(target / "NebulaSDK", ec);
        for (const char* part : { "NebulaSDK.props", "NebulaContent.targets", "sdk.json", "include", "lib" })
        {
            fs::copy(package / part, target / "NebulaSDK" / part, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
            if (ec) return fail(std::string("SDK kopyalanamadı: ") + part + " (" + ec.message() + ")");
        }
        r.root = target;
        r.solution = FindSolution(target);
        r.success = true;
        return r;
    }
}
