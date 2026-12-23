// Kaynak: NebulaTests (layers). Katman kuralı (extras/docs/Plan.md P2): motor, çalışma zamanı, oynatıcı ve SDK kaynağında görev adı
// geçmez; alt katman üsttekini içermez. Düzenleyici sahne üretmez: sahneler Scenes/**/*.nscene dosyalarıdır.
#include "TestRegistry.h"
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    int Run(int, char**)
    {
        SetConsoleOutputCP(CP_UTF8);
        const fs::path root = NebulaTests::EngineRoot();
        // Üst katman klasörü yalnız #include satırında aranır.
        struct Rule { const char* folder; std::vector<std::string> includes; };
        const Rule rules[] = { { "src/Engine", { "/Runtime/", "/Player/", "/Editor/" } }, { "src/Runtime", { "/Player/", "/Editor/" } },
            { "src/Player", { "/Editor/" } }, { "src/PlayerExe", { "/Editor/" } }, { "include", { "/Editor/" } }, { "sdk", { "/Editor/" } },
            { "src/Editor", { "SceneBuilder" } } };
        int files = 0, errors = 0;
        for (const Rule& rule : rules)
        {
            const fs::path folder = root / rule.folder;
            if (!fs::is_directory(folder)) { std::printf("  HATA: klasör yok: %s\n", rule.folder); ++errors; continue; }
            for (const auto& entry : fs::recursive_directory_iterator(folder))
            {
                if (!entry.is_regular_file()) continue;
                ++files;
                std::ifstream in(entry.path(), std::ios::binary);
                std::string line;
                for (int number = 1; std::getline(in, line); ++number)
                {
                    std::string lower = line;
                    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    bool bad = lower.find("artemis") != std::string::npos;
                    if (line.find("#include \"") != std::string::npos)
                        for (const std::string& f : rule.includes) bad = bad || line.find(f) != std::string::npos;
                    if (!bad) continue;
                    ++errors;
                    std::printf("  HATA: %s:%d: %s\n", entry.path().lexically_relative(root).u8string().c_str(), number, line.c_str());
                }
            }
        }
        // Motor klasöründe oyun içeriği durmaz: Assets altında yalnız temel şekiller (shape_*), gerisi example/ altında.
        for (const char* name : { "game.json", "Scenes", "Missions", "Scripts", "Source" })
            if (fs::exists(root / name)) { std::printf("  HATA: motor klasöründe oyun içeriği: %s\n", name); ++errors; }
        int shapes = 0;
        for (const auto& entry : fs::recursive_directory_iterator(root / "Assets"))
        {
            if (!entry.is_regular_file()) continue;
            const std::string rel = entry.path().lexically_relative(root).generic_u8string();
            if (rel.rfind("Assets/Objects/shape_", 0) == 0) { ++shapes; continue; }
            std::printf("  HATA: temel şekil olmayan dosya: %s\n", rel.c_str());
            ++errors;
        }
        if (shapes == 0) { std::printf("  HATA: temel şekil dosyası yok\n"); ++errors; }
        std::printf("  %d dosya, %d ihlal\n", files, errors);
        if (files < 100) { std::printf("  HATA: beklenenden az dosya tarandı\n"); ++errors; }
        return errors ? 1 : 0;
    }
}

NEBULA_TEST(layers, "Katman kuralı: motorda görev adı ve üst katman bağımlılığı yok", Run, false)
