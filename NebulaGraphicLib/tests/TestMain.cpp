// NebulaTests: motor testlerinin çalıştırıcısı.
//   NebulaTests                  hızlı testlerin hepsi
//   NebulaTests all              hepsi (yavaşlar dahil, eski bölümler hariç)
//   NebulaTests legacy           plansız eski bölümlerin testleri (önemsiz; silinmedi)
//   NebulaTests list             testlerin listesi
//   NebulaTests <ad> [ek…]       tek test (ek bağımsız değişkenler teste geçer)
//   --root <klasör>              içerik kökü (varsayılan: exe'nin iki üstü, NebulaGraphicLib)
// Çıkış kodu: başarısız test sayısı.

#include "TestRegistry.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    fs::path DefaultRoot()
    {
        wchar_t buffer[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, buffer, MAX_PATH);
        return fs::path(buffer).parent_path().parent_path().parent_path();   // x64/<Yapılandırma>/NebulaTests.exe
    }
}

int main(int argc, char** argv)
{
    SetConsoleOutputCP(CP_UTF8);
    setvbuf(stdout, nullptr, _IONBF, 0);

    fs::path root = DefaultRoot();
    std::vector<std::string> positional;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--root") == 0 && i + 1 < argc) root = fs::u8path(argv[++i]);
        else positional.emplace_back(argv[i]);
    }

    std::vector<NebulaTests::TestInfo> tests = NebulaTests::Registry();
    std::sort(tests.begin(), tests.end(), [](const auto& a, const auto& b) { return std::strcmp(a.name, b.name) < 0; });

    const std::string command = positional.empty() ? std::string() : positional.front();
    if (command == "list")
    {
        for (const auto& t : tests)
            std::printf("%-16s %s%s%s\n", t.name, t.description, t.slow ? "  (yavaş)" : "", t.legacy ? "  (eski, önemsiz)" : "");
        return 0;
    }

    std::vector<const NebulaTests::TestInfo*> selected;
    std::vector<std::string> extra;
    if (command.empty() || command == "all")
    {
        for (const auto& t : tests) if (!t.legacy && (command == "all" || !t.slow)) selected.push_back(&t);
    }
    else if (command == "legacy")
    {
        for (const auto& t : tests) if (t.legacy) selected.push_back(&t);
    }
    else
    {
        for (const auto& t : tests) if (command == t.name) selected.push_back(&t);
        if (selected.empty()) { std::printf("bilinmeyen test: %s (liste: NebulaTests list)\n", command.c_str()); return 1; }
        extra.assign(positional.begin() + 1, positional.end());
    }

    std::error_code ec;
    if (!fs::is_directory(root / "Scenes", ec)) { std::printf("içerik kökü bulunamadı: %s (--root ile verin)\n", root.u8string().c_str()); return 1; }
    const std::string rootText = root.u8string();

    int failed = 0;
    std::vector<std::pair<std::string, double>> summary;
    for (const NebulaTests::TestInfo* t : selected)
    {
        std::printf("\n===== %s: %s\n", t->name, t->description);
        fs::current_path(root, ec);
        std::vector<std::string> args = { t->name, rootText };
        args.insert(args.end(), extra.begin(), extra.end());
        std::vector<char*> av;
        for (std::string& a : args) av.push_back(a.data());
        av.push_back(nullptr);
        const auto start = std::chrono::steady_clock::now();
        const int code = t->run(static_cast<int>(args.size()), av.data());
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (code != 0) ++failed;
        summary.emplace_back(std::string(code == 0 ? "tamam      " : "BAŞARISIZ  ") + t->name, seconds);
    }
    std::printf("\n===== Özet\n");
    for (const auto& s : summary) std::printf("  %-32s %7.1f s\n", s.first.c_str(), s.second);
    std::printf("Sonuç: %s (%d / %zu test başarısız)\n", failed ? "BAŞARISIZ" : "TAMAM", failed, selected.size());
    return failed;
}
