// Kaynak: NebulaTests (export). Json, GameProject ve oyun dışa aktarma
#include "TestRegistry.h"
// Konsol testi: Json gidiş-dönüş, game.json ayrıştırma, uçtan uca dışa aktarma.
#include "Editor/GameExporter.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Runtime/Core/Json.h"
#include "Runtime/Core/Paths.h"
#include "NebulaVersion.h"
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "opengl32.lib")

namespace
{

using namespace NebulaApp;
namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; std::printf("  BAŞARISIZ: %s (satır %d)\n", #c, __LINE__); } else std::printf("  tamam: %s\n", #c); } while (0)

int Run([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
{
    const fs::path repo = fs::u8path(argv[1]);   // NebulaGraphicLib proje klasörü (içerik kökü)
    const fs::path root = fs::temp_directory_path() / "NebulaTests_export";   // geçici çalışma klasörü
    std::error_code cleanup;
    fs::remove_all(root, cleanup);
    fs::create_directories(root);
    std::printf("[1] Json\n");
    {
        Json j;
        std::string err;
        CHECK(Json::Parse(u8"{\"ad\":\"Ay Görevi \\u00e7\\ud83d\\ude80\",\"n\":[1,2.5,-3e2],\"b\":true,\"o\":{\"x\":null}}", j, &err));
        CHECK(j["ad"].AsString() == u8"Ay Görevi ç\U0001F680");
        CHECK(j["n"].Items().size() == 3 && j["n"].Items()[2].AsNumber() == -300.0);
        Json back;
        CHECK(Json::Parse(j.Dump(2), back, &err) && back.Dump(0) == j.Dump(0));
        CHECK(!Json::Parse("{\"a\":1,}", back, &err) && !err.empty());
        std::printf("  hata iletisi: %s\n", err.c_str());
    }
    std::printf("[2] GameProject\n");
    fs::remove_all(root);
    const fs::path proj = root / u8"proje ğüş";
    fs::create_directories(proj / "Scenes");
    fs::create_directories(proj / "Assets/Textures");
    fs::create_directories(proj / "Scripts");
    fs::create_directories(root / "dis");
    {
        std::ofstream(proj / "Assets/Textures/zemin.png", std::ios::binary) << "PNGDATA";
        std::ofstream(root / "dis/harici.png", std::ios::binary) << "EXTERNAL";
        std::ofstream(proj / "Scripts/Deneme.cpp") << "#include \"NebulaScript.h\"\nusing namespace Nebula::Scripting;\nclass Deneme : public Script { public: void OnUpdate(float) override {} };\nNEBULA_SCRIPT(Deneme)\n";
        fs::copy(repo / "include", proj / "include", fs::copy_options::recursive);
    }
    fs::current_path(proj);
    for (int i = 0; i < 2; ++i)
    {
        Nebula::Scene scene;
        scene.name = "Bolum" + std::to_string(i + 1);
        Nebula::Entity& e = scene.CreateEntity("Zemin");
        e.meshRenderer.emplace();
        e.meshRenderer->material.baseColorMap = "Assets/Textures/zemin.png";
        if (i == 1) e.meshRenderer->material.normalMap = (root / "dis/harici.png").generic_u8string();
        std::string err;
        CHECK(Nebula::SceneSerializer::Save(scene, "Scenes/Bolum" + std::to_string(i + 1) + ".nscene", &err));
    }
    GameProject p;
    p.name = u8"Ay Görevi: Test";
    p.levels.push_back({ "", u8"İniş", "Ay yüzeyine in", "Scenes/Bolum1.nscene", false });
    p.levels.push_back({ "", u8"Krater", "", "Scenes/Bolum2.nscene", true });
    p.menu.layout = 1;
    p.menu.accent[0] = 0.25f;
    p.exportDir = (root / "out").u8string();
    std::string err;
    CHECK(p.Save(GameProject::FileName, &err));
    GameProject q;
    CHECK(q.Load(GameProject::FileName, &err));
    CHECK(q.name == p.name && q.levels.size() == 2 && q.levels[1].lockedUntilPrevious && q.menu.layout == 1 && q.menu.accent[0] == 0.25f);
    CHECK(q.exportDir.empty());   // makineye özel yol proje dosyasına yazılmaz (EditorUserData)
    CHECK(q.engineVersion == NEBULA_ENGINE_VERSION);
    CHECK(q.LevelId(0) == "bolum1");
    GameProgress prog;
    CHECK(prog.IsUnlocked(q, 0) && !prog.IsUnlocked(q, 1));
    prog.Get("bolum1").completed = true;
    CHECK(prog.IsUnlocked(q, 1));

    std::printf("[3] Dışa aktarma\n");
    ExportOptions o;
    o.outputDir = (root / "out").u8string();
    o.makeZip = true;
    ExportReport r = GameExporter::Export(q, proj, o);
    for (auto& l : r.log) std::printf("  log: %s\n", l.c_str());
    for (auto& w : r.warnings) std::printf("  uyarı: %s\n", w.c_str());
    CHECK(r.success);
    const fs::path g = fs::u8path(r.gameDir);
    CHECK(fs::exists(fs::u8path(r.exePath)));
    CHECK(fs::exists(g / "Game/game.json"));
    CHECK(fs::exists(g / "Game/Scenes/Bolum1.nscene") && fs::exists(g / "Game/Scenes/Bolum2.nscene"));
    CHECK(fs::exists(g / "Game/Assets/Textures/zemin.png"));
    CHECK(fs::exists(g / "Game/Assets/External/harici.png"));
    CHECK(fs::exists(g / "Game/scripts.dll"));
    CHECK(fs::exists(g / "vcruntime140.dll") && fs::exists(g / "msvcp140.dll"));
    CHECK(fs::exists(g.parent_path() / fs::u8path(g.filename().u8string() + ".zip")));
    {
        Nebula::Scene s2;
        CHECK(Nebula::SceneSerializer::Load(s2, (g / "Game/Scenes/Bolum2.nscene").u8string(), &err));
        CHECK(!s2.Entities().empty() && s2.Entities()[0].meshRenderer && s2.Entities()[0].meshRenderer->material.normalMap == "Assets/External/harici.png");
        GameProject e;
        CHECK(e.Load((g / "Game/game.json").u8string(), &err) && e.exportDir.empty());
    }
    std::printf("  dosyalar:\n");
    for (auto& f : fs::recursive_directory_iterator(g)) if (f.is_regular_file()) std::printf("    %s (%llu B)\n", f.path().lexically_relative(g).generic_u8string().c_str(), (unsigned long long)f.file_size());
    // İkinci dışa aktarma eski çıktının üstüne yazabilmeli
    ExportReport r2 = GameExporter::Export(q, proj, o);
    CHECK(r2.success);

    std::printf("[4] Görev paketi ve karşılaşma dalgaları\n");
    {
        fs::create_directories(proj / "Missions/Deneme");
        std::ofstream(proj / "Missions/Deneme/mission.json") << "{}";
        std::ofstream(proj / "Missions/Deneme/dalgalar.json") << "{}";
        Nebula::Scene scene;
        scene.name = "Bolum3";
        scene.CreateEntity("Zemin");
        scene.environment.encounter = "Missions/Deneme/dalgalar.json";
        CHECK(Nebula::SceneSerializer::Save(scene, "Scenes/Bolum3.nscene", &err));
        GameProject withMission = q;
        withMission.levels.push_back({ "gorev", u8"Görev", "", "Scenes/Bolum3.nscene", false, "", "Missions/Deneme/mission.json", "" });
        const ExportReport r5 = GameExporter::Export(withMission, proj, o);
        const fs::path game = fs::u8path(r5.gameDir) / "Game";
        CHECK(r5.success && fs::exists(game / "Missions/Deneme/mission.json") && fs::exists(game / "Missions/Deneme/dalgalar.json"));
        // Eksik görev paketi dışa aktarmayı durdurmaz, uyarı verir.
        withMission.levels.back().mission = "Missions/Yok/mission.json";
        const ExportReport r6 = GameExporter::Export(withMission, proj, o);
        CHECK(r6.success && r6.warnings.size() == r5.warnings.size() + 1);
    }

    std::printf("[5] Sahnesiz (hazırlanan) bölümler\n");
    {
        GameProject mixed = q;
        mixed.levels.push_back({ "hazirlaniyor", u8"Hazırlanan bölüm", "", "", false });
        const ExportReport r3 = GameExporter::Export(mixed, proj, o);
        CHECK(r3.success);
        GameProject e;
        CHECK(e.Load((fs::u8path(r3.gameDir) / "Game/game.json").u8string(), &err) && e.levels.size() == 3 && !e.levels[2].Playable());
        // Oynanabilir bölüm yoksa açık hata; önceki çıktı korunur.
        GameProject pending = q;
        for (GameLevel& l : pending.levels) l.scene.clear();
        const ExportReport r4 = GameExporter::Export(pending, proj, o);
        CHECK(!r4.success && !r4.error.empty() && fs::exists(g / "Game/game.json"));
    }
    std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
    return failures ? 1 : 0;
}

// Plan P0 ölçütü: bugünkü oyun dışa aktarılır. Exe, depo klasörünü göremeyeceği geçici klasörde, geliştirme araçları PATH'te
// olmadan --check ile çalıştırılır: bölümler, modeller, görev paketleri ve betikler yalnız paketin içinden gelir.
int RunGameExport(int, char** argv)
{
    failures = 0;
    const fs::path repo = fs::u8path(argv[1]);
    const fs::path out = fs::temp_directory_path() / "NebulaTests_exportgame";
    std::error_code ec;
    fs::remove_all(out, ec);
    fs::create_directories(out);
    GameProject p;
    std::string err;
    CHECK(p.Load((repo / GameProject::FileName).u8string(), &err));
    ExportOptions o;
    o.outputDir = out.u8string();
    const ExportReport r = GameExporter::Export(p, repo, o);
    if (!r.success) std::printf("  hata: %s\n", r.error.c_str());
    for (const std::string& w : r.warnings) std::printf("  uyarı: %s\n", w.c_str());
    CHECK(r.success && r.warnings.empty());
    if (r.success)
    {
        std::printf("  %zu dosya, %.0f MB, %.1f s\n", r.fileCount, double(r.totalBytes) / 1048576.0, r.seconds);
        wchar_t windows[MAX_PATH] = {};
        GetWindowsDirectoryW(windows, MAX_PATH);
        SetEnvironmentVariableW(L"PATH", (std::wstring(windows) + L"\\System32").c_str());   // bu süreç yalnız bu testi çalıştırır
        SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
        const fs::path log = out / "check.txt";
        HANDLE file = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = si.hStdError = file;
        PROCESS_INFORMATION pi{};
        std::wstring cmd = L"\"" + fs::u8path(r.exePath).wstring() + L"\" --check";
        DWORD code = 99;
        if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, out.c_str(), &si, &pi))
        {
            WaitForSingleObject(pi.hProcess, INFINITE);
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
        }
        CloseHandle(file);
        std::ifstream in(log, std::ios::binary);
        for (std::string line; std::getline(in, line);) std::printf("  %s\n", line.c_str());
        in.close();
        CHECK(code == 0);
    }
    fs::remove_all(out, ec);
    std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
    return failures ? 1 : 0;
}
}

NEBULA_TEST(exportgame, "Depodaki oyun (game.json) dışa aktarılır, dışa aktarılan exe içeriğini eksiksiz bulur (Visual Studio gerekir)", RunGameExport, true)
NEBULA_TEST(export, "Json, GameProject ve oyun dışa aktarma", Run, false)
