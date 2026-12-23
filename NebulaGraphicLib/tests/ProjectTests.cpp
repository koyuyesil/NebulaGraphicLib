// Oyun projesi: sürüm uyumu, kullanıcı verisi, şablonlardan proje üretimi; "projectbuild": üretilen projelerin Visual Studio
// araçlarıyla (MSBuild) derlenmesi ve oynatıcının içerik denetimi (--check).
#include "TestRegistry.h"

#include "Editor/EditorUserData.h"
#include "Editor/ProjectGenerator.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Engine/Scripting/ScriptCompiler.h"
#include "Runtime/Core/Paths.h"
#include "NebulaVersion.h"

#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <sstream>

namespace
{
using namespace NebulaApp;
namespace fs = std::filesystem;
int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; std::printf("  BAŞARISIZ: %s (satır %d)\n", #c, __LINE__); } else std::printf("  tamam: %s\n", #c); } while (0)

std::string ReadText(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    std::ostringstream b;
    b << in.rdbuf();
    return b.str();
}

fs::path FreshDirectory(const char* name)
{
    const fs::path dir = fs::temp_directory_path() / name;
    std::error_code ec;
    fs::current_path(fs::temp_directory_path(), ec);
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    return dir;
}

// Bir programı verilen ortam bloğuyla çalıştırır; çıktısı dosyaya yazılır.
int RunProgram(const std::wstring& commandLine, const fs::path& directory, const fs::path& log, const std::wstring& environment)
{
    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE out = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = out;
    PROCESS_INFORMATION pi{};
    std::wstring line = commandLine, block = environment;
    const BOOL ok = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
        block.empty() ? nullptr : block.data(), directory.c_str(), &si, &pi);
    CloseHandle(out);
    if (!ok) return -1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return static_cast<int>(code);
}

// Geçerli ortam, verilen değişkenler değiştirilmiş (boş değer: silinmiş) olarak.
std::wstring EnvironmentWith(const std::vector<std::pair<std::wstring, std::wstring>>& changes)
{
    std::wstring block;
    wchar_t* all = GetEnvironmentStringsW();
    for (const wchar_t* v = all; *v; v += wcslen(v) + 1)
    {
        const std::wstring entry = v;
        bool changed = false;
        for (const auto& [name, value] : changes)
            changed |= entry.size() > name.size() && entry[name.size()] == L'=' && _wcsnicmp(entry.c_str(), name.c_str(), name.size()) == 0;
        if (!changed) block += entry + L'\0';
    }
    FreeEnvironmentStringsW(all);
    for (const auto& [name, value] : changes)
        if (!value.empty()) block += name + L"=" + value + L'\0';
    return block + L'\0';
}

int Run(int, char** argv)
{
    failures = 0;
    const fs::path root = FreshDirectory("NebulaTests_project");

    std::printf("[1] Sürüm uyumu (SemVer 2.0.0: 0.x'te alt sürüm, sonra ana sürüm)\n");
    CHECK(GameProject::IsCompatible("0.1.0", "0.1.7") && GameProject::IsCompatible("0.1.7", "0.1.0"));
    CHECK(!GameProject::IsCompatible("0.1.0", "0.2.0") && !GameProject::IsCompatible("0.2.0", "0.1.0"));
    CHECK(GameProject::IsCompatible("1.2.0", "1.3.0") && !GameProject::IsCompatible("1.3.0", "1.2.9"));
    CHECK(!GameProject::IsCompatible("1.0.0", "2.0.0") && !GameProject::IsCompatible("0.1.0", "1.1.0"));
    CHECK(GameProject::IsCompatible("", "0.1.0") && !GameProject::IsCompatible("bozuk", "0.1.0"));
    {
        std::ofstream(root / "eski.json", std::ios::binary) << "{\"name\":\"Eski\",\"export\":{\"outputDir\":\"D:/x\",\"zip\":true}}";
        std::ofstream(root / "yeni.json", std::ios::binary) << "{\"name\":\"Yeni\",\"engineVersion\":\"9.0.0\"}";
        GameProject p;
        std::string error;
        CHECK(p.Load((root / "eski.json").u8string(), &error) && p.engineVersion.empty() && p.exportDir == "D:/x" && p.exportZip);
        CHECK(!p.Load((root / "yeni.json").u8string(), &error) && error.find("9.0.0") != std::string::npos);
    }

    std::printf("[2] Kullanıcı verisi\n");
    {
        const fs::path file = root / "user.json";
        EditorUserData data(file);
        for (int i = 0; i < 12; ++i) data.PushRecent(root / ("p" + std::to_string(i)), "P" + std::to_string(i));
        data.PushRecent(root / "p5" / "", "P5 yeni");   // aynı klasör, sonda ayırıcı: başa taşınır, ikinci kayıt oluşmaz
        data.SetExportTarget(root / "p5", "D:/cikti", true);
        CHECK(data.Save());
        const EditorUserData back(file);
        CHECK(back.RecentProjects().size() == EditorUserData::MaxRecentProjects && back.RecentProjects().front().name == "P5 yeni");
        int fives = 0;
        for (const RecentProject& r : back.RecentProjects()) fives += r.root == back.RecentProjects().front().root;
        CHECK(fives == 1);
        const ProjectExportTarget* t = back.ExportTarget(root / "p5" / "");
        CHECK(t && t->outputDir == "D:/cikti" && t->zip && !back.ExportTarget(root / "p6"));
    }

    std::printf("[3] İçerik kökünün bulunması\n");
    {
        fs::create_directories(root / "kok/bin/x64/Release");
        fs::create_directories(root / "paket/Game");
        std::ofstream(root / "kok/game.json") << "{}";
        std::ofstream(root / "paket/Game/game.json") << "{}";
        std::ofstream(root / "paket/game.json") << "{}";
        CHECK(Paths::FindContentRoot(root / "kok/bin/x64/Release", GameProject::FileName) == root / "kok");
        CHECK(Paths::FindContentRoot(root / "paket", GameProject::FileName) == root / "paket/Game");
        CHECK(Paths::FindContentRoot(root / "yok/a", GameProject::FileName) == root / "yok/a/Game");
    }

    std::printf("[4] Şablonlardan proje\n");
    CHECK(ProjectGenerator::FileNameOf(u8"Ay Görevi: Çıkış & İniş") == u8"AyGöreviÇıkışİniş");
    for (const ProjectTemplate& t : ProjectGenerator::Templates())
    {
        const ProjectResult r = ProjectGenerator::Create(std::string("Proje ") + t.id, root, t.id);
        if (!r.success) std::printf("  hata: %s\n", r.error.c_str());
        CHECK(r.success && r.solution.filename() == fs::u8path(std::string("Proje") + t.id + ".sln"));
        GameProject p;
        std::string error;
        CHECK(p.Load((r.root / GameProject::FileName).u8string(), &error) && p.engineVersion == NEBULA_ENGINE_VERSION && p.levels.size() == 1);
        Nebula::Scene scene;
        CHECK(Nebula::SceneSerializer::Load(scene, (r.root / "Scenes/Bolum1.nscene").u8string(), &error) && !scene.Entities().empty());
        bool placeholders = false, all = true;
        for (const char* f : { "Nebula.props", ".gitignore", "Source/Game.vcxproj", "Source/main.cpp", "Scripts/Scripts.vcxproj", "Scripts/Oyun.cpp", "Assets/Objects/player.nobject", "Assets/Objects/ball_steel.nobject" })
        {
            all &= fs::exists(r.root / f);
            placeholders |= ReadText(r.root / f).find("{{") != std::string::npos;
        }
        CHECK(all && !placeholders && ReadText(r.solution).find("{{") == std::string::npos);
    }
    std::printf("[5] Var olan dosyalar korunur\n");
    {
        CHECK(!ProjectGenerator::Create("Proje bos", root, "bos").success);   // klasör dolu
        CHECK(!ProjectGenerator::Create("X", root / "olmayan", "bos").success && !ProjectGenerator::Create("X", root, "yok").success);
        const fs::path p = root / "Projebos";
        // Elle yazılmış yerel ayara ve şablondan gelmeyen Nebula.props'a (motor deposu) dokunulmaz.
        std::ofstream(p / "Nebula.local.props", std::ios::binary) << "<!-- elle -->";
        CHECK(ProjectGenerator::EnsureSdkPath(p) && ReadText(p / "Nebula.local.props") == "<!-- elle -->");
        fs::create_directories(root / "motor");
        std::ofstream(root / "motor/Nebula.props", std::ios::binary) << "<Project />";
        std::ofstream(root / "motor/game.json", std::ios::binary) << "{\"name\":\"Motor\"}";
        CHECK(!ProjectGenerator::AddVisualStudioFiles(root / "motor").success && !fs::exists(root / "motor/Source"));
        CHECK(ProjectGenerator::EnsureSdkPath(root / "motor") && !fs::exists(root / "motor/Nebula.local.props"));
        std::ofstream(p / "Source/main.cpp", std::ios::binary) << "// elle";
        const std::string before = ReadText(p / "Source/Game.vcxproj");
        CHECK(ProjectGenerator::AddVisualStudioFiles(p).success && ReadText(p / "Source/main.cpp") == "// elle" && ReadText(p / "Source/Game.vcxproj") == before);
        fs::remove(p / "Scripts/Scripts.vcxproj");   // yarım kalan çözüm sessizce "tamamlanmaz"
        CHECK(!ProjectGenerator::AddVisualStudioFiles(p).success);
    }
    fs::current_path(fs::u8path(argv[1]));
    std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
    return failures ? 1 : 0;
}

// Plan P1 ölçütü: proje, düzenleyici ve motor kaynağı olmadan yalnız Visual Studio araçlarıyla derlenir ve çalışır.
// Derlemeler birbirinden bağımsızdır: kurulu SDK kipinde Release ile gömülü kipte Debug aynı anda çalışır.
int RunBuild(int, char** argv)
{
    failures = 0;
    std::string error;
    const std::string msbuild = Nebula::ScriptCompiler::FindMSBuild(&error);
    const fs::path package = ProjectGenerator::FindSdkPackage();
    if (msbuild.empty() || package.empty())
    {
        std::printf("  BAŞARISIZ: %s\n", msbuild.empty() ? error.c_str() : "NebulaSDK paketi yok (motoru Release derleyin ya da python extras/tools/build_sdk.py)");
        return 1;
    }
    std::printf("  SDK: %s\n", package.u8string().c_str());
    const fs::path root = FreshDirectory("NebulaTests_projectbuild");
    // Yolda Türkçe harf ve boşluk: MSBuild, betik derleyicisi ve oynatıcı üçü de bununla çalışmalı.
    const fs::path parent = root / fs::u8path(u8"oyun geliştirme ğş");
    fs::create_directories(parent);
    // Paket kurulu SDK değilse kurulu SDK gizlenir: düzenleyicinin projeye yazdığı yol (Nebula.local.props) sınanır.
    wchar_t local[MAX_PATH] = {};
    GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    const bool usesInstalled = package.parent_path() == fs::path(local) / "NebulaSDK";
    if (!usesInstalled) SetEnvironmentVariableW(L"LOCALAPPDATA", (root / "bos").c_str());
    const ProjectResult project = ProjectGenerator::Create(u8"Çarpışma Oyunu", parent, "fizik");
    CHECK(project.success);
    const ProjectResult given = ProjectGenerator::ExportVisualStudio(project.root, root / "verilen");
    if (!given.success) std::printf("  hata: %s\n", given.error.c_str());
    CHECK(given.success && fs::exists(given.root / "NebulaSDK/lib/x64/Debug/NebulaEngine.lib"));
    // Düzenleyicinin bulduğu paket standart yerde değilse yolu projeye yazılır; verilen projeye makine yolu girmez.
    CHECK(!fs::exists(given.root / "Nebula.local.props"));
    CHECK(fs::exists(project.root / "Nebula.local.props") != usesInstalled);
    if (failures) return 1;

    const auto build = [&](const ProjectResult& p, const wchar_t* configuration, const std::wstring& env, const fs::path& log) {
        return RunProgram(L"\"" + fs::u8path(msbuild).wstring() + L"\" \"" + p.solution.wstring() + L"\" -nologo -v:m -nr:false -p:Platform=x64 -p:Configuration=" + configuration,
            p.root, log, env);
    };
    // Gömülü kip: kurulu SDK'yı ve kaynağı göremez (NEBULA_SDK silinir, LOCALAPPDATA boş klasöre bakar).
    const std::wstring isolated = EnvironmentWith({ { L"NEBULA_SDK", L"" }, { L"LOCALAPPDATA", (root / "bos").wstring() } });
    const std::wstring installed = EnvironmentWith({ { L"NEBULA_SDK", package.wstring() } });
    auto first = std::async(std::launch::async, [&] { return build(project, L"Release", usesInstalled ? installed : isolated, root / "release.txt"); });
    auto second = std::async(std::launch::async, [&] { return build(given, L"Debug", isolated, root / "debug.txt"); });
    const int releaseCode = first.get(), debugCode = second.get();
    if (releaseCode) std::printf("%s\n", ReadText(root / "release.txt").c_str());
    if (debugCode) std::printf("%s\n", ReadText(root / "debug.txt").c_str());
    CHECK(releaseCode == 0 && debugCode == 0);

    struct Case { const char* name; const ProjectResult& project; const char* configuration; };
    for (const Case& c : { Case{ "kurulu SDK, Release", project, "Release" }, Case{ "gömülü SDK, Debug", given, "Debug" } })
    {
        const fs::path bin = c.project.root / "bin/x64" / c.configuration;
        const fs::path exe = bin / fs::u8path(u8"ÇarpışmaOyunu.exe");
        std::printf("  %s\n", c.name);
        CHECK(fs::exists(exe) && fs::exists(bin / "scripts.dll"));
        // --content verilmez: exe, proje klasörünü ve yanındaki scripts.dll'i kendisi bulur (F5 ve çift tıklama).
        const int code = RunProgram(L"\"" + exe.wstring() + L"\" --check", bin, root / "check.txt", {});
        std::printf("    %s", ReadText(root / "check.txt").c_str());
        CHECK(code == 0 && ReadText(root / "check.txt").find("1 betik") != std::string::npos);
    }

    std::printf("  düzenleyicinin betik derlemesi, aynı Scripts.vcxproj ile\n");
    {
        fs::current_path(project.root);
        const std::string scripts = (project.root / "Scripts").u8string();
        const Nebula::CompileResult r = Nebula::ScriptCompiler::Compile(scripts);
        if (!r.success) std::printf("%s\n", r.output.c_str());
        CHECK(r.success && !fs::exists(project.root / "Scripts/.build/Scripts.vcxproj"));
        {
            std::ofstream bad(project.root / "Scripts/Bozuk.cpp", std::ios::binary);
            bad << "int F()\n{\n    return tanimsiz;\n}\n";
        }
        const Nebula::CompileResult broken = Nebula::ScriptCompiler::Compile(scripts);
        CHECK(!broken.success && broken.messages.size() == 1);
        if (!broken.messages.empty())
        {
            const Nebula::CompileMessage& m = broken.messages.front();
            std::printf("    %s(%d): %s %s\n", m.file.c_str(), m.line, m.code.c_str(), m.text.c_str());
            CHECK(m.code == "C2065" && m.line == 3 && fs::u8path(m.file).filename() == "Bozuk.cpp" && m.text.find(".vcxproj") == std::string::npos);
        }
    }

    // Depodaki oyun: SDK ile verilen kopyası derlenir, çıktısı kendi içeriğiyle açılır.
    std::printf("  example/AyGorevi, SDK ile\n");
    {
        const ProjectResult game = ProjectGenerator::ExportVisualStudio(fs::u8path(argv[1]), root / "oyun");
        if (!game.success) std::printf("  hata: %s\n", game.error.c_str());
        CHECK(game.success);
        const int code = game.success ? build(game, L"Release", isolated, root / "oyun.txt") : 1;
        if (code) std::printf("%s\n", ReadText(root / "oyun.txt").c_str());
        CHECK(code == 0);
        const fs::path bin = root / "tasinan";   // çıktı klasörü projeden ayrı durur
        fs::rename(game.root / "bin/x64/Release", bin);
        CHECK(fs::exists(bin / "Game/game.json") && fs::exists(bin / "Game/Assets/Earth"));
        const int check = RunProgram(L"\"" + (bin / fs::u8path(u8"AyGörevi.exe")).wstring() + L"\" --check", root, root / "oyun_denetim.txt", {});
        std::printf("    %s", ReadText(root / "oyun_denetim.txt").c_str());
        CHECK(check == 0);
    }

    std::printf("  uyumsuz sürüm açık hata verir\n");
    {
        fs::remove(project.root / "Scripts/Bozuk.cpp");
        std::string json = ReadText(project.root / GameProject::FileName);
        const size_t at = json.find(NEBULA_ENGINE_VERSION);
        json.replace(at, std::string(NEBULA_ENGINE_VERSION).size(), "0.99.0");
        std::ofstream(project.root / GameProject::FileName, std::ios::binary) << json;
        const int code = build(project, L"Release", installed, root / "surum.txt");
        CHECK(code != 0 && ReadText(root / "surum.txt").find("NEBULA003") != std::string::npos);
        fs::remove(project.root / "Nebula.local.props");
        const int missing = build(project, L"Release", isolated, root / "yok.txt");
        CHECK(missing != 0 && ReadText(root / "yok.txt").find("NEBULA001") != std::string::npos);
    }
    fs::current_path(fs::u8path(argv[1]));
    std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
    return failures ? 1 : 0;
}
}

NEBULA_TEST(project, "Oyun projesi: sürüm uyumu, kullanıcı verisi, şablonlar, içerik kökü", Run, false)
NEBULA_TEST(projectbuild, "Üretilen oyun projesinin MSBuild ile derlenmesi (kurulu ve gömülü SDK; Visual Studio ve SDK paketi gerekir)", RunBuild, true)
