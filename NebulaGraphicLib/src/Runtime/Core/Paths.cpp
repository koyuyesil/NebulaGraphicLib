#include "Paths.h"

#include <fstream>
#include <cstdlib>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#endif

namespace NebulaApp::Paths
{
    namespace fs = std::filesystem;

    fs::path ExecutableDirectory()
    {
#if defined(_WIN32)
        std::wstring buffer(MAX_PATH, L'\0');
        for (;;)
        {
            const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
            if (n == 0) return fs::current_path();
            if (n < buffer.size()) { buffer.resize(n); break; }
            buffer.resize(buffer.size() * 2);
        }
        return fs::path(buffer).parent_path();
#else
        std::error_code ec;
        const fs::path self = fs::read_symlink("/proc/self/exe", ec);
        return ec ? fs::current_path() : self.parent_path();
#endif
    }

    fs::path FindContentRoot(const fs::path& exeDirectory, const char* projectFile)
    {
        std::error_code ec;
        const fs::path packaged = exeDirectory / "Game";
        if (fs::exists(packaged / projectFile, ec)) return packaged;
        fs::path dir = exeDirectory;
        for (int level = 0; level <= 4 && !dir.empty(); ++level)
        {
            if (fs::exists(dir / projectFile, ec)) return dir;
            const fs::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        return packaged;
    }

    fs::path FindEditorProject(const fs::path& exeDirectory, const char* projectFile)
    {
        std::error_code ec;
        const fs::path packaged = exeDirectory / "Game";
        std::ifstream marker(packaged / ".nebula-kaynak", std::ios::binary);
        std::string line;
        if (marker && std::getline(marker, line))
        {
            if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);   // MSBuild UTF-8 imi
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            const fs::path source = fs::u8path(line);
            if (!line.empty() && fs::exists(source / projectFile, ec)) return source;
        }
        return fs::exists(packaged / projectFile, ec) ? packaged : fs::path{};
    }

    bool EnterContentRoot(const fs::path& root)
    {
        std::error_code ec;
        if (!fs::is_directory(root, ec)) return false;
        fs::current_path(root, ec);
        return !ec;
    }

    fs::path ContentRoot()
    {
        std::error_code ec;
        const fs::path p = fs::current_path(ec);
        return ec ? fs::path(".") : p;
    }

    std::vector<std::string> CommandLineArguments(int argc, char** argv)
    {
        std::vector<std::string> args;
#if defined(_WIN32)
        int count = 0;
        if (wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count))
        {
            // Çağıran kendi argv'sini verdiyse (sayı farklı) o kullanılır.
            if (count == argc)
                for (int i = 0; i < count; ++i) args.push_back(fs::path(wide[i]).u8string());
            LocalFree(wide);
        }
#endif
        if (args.empty())
            for (int i = 0; i < argc; ++i) args.emplace_back(argv[i]);
        return args;
    }

    fs::path UserDataDirectory(const std::string& appName)
    {
        fs::path base;
#if defined(_WIN32)
        wchar_t* appData = nullptr;
        size_t length = 0;
        if (_wdupenv_s(&appData, &length, L"APPDATA") == 0 && appData) base = appData;
        free(appData);
#else
        if (const char* home = std::getenv("HOME")) base = fs::path(home) / ".local" / "share";
#endif
        if (base.empty()) base = ExecutableDirectory();
        const fs::path dir = base / fs::u8path(SanitizeFileName(appName.empty() ? std::string("NebulaGame") : appName));
        std::error_code ec;
        fs::create_directories(dir, ec);
        return dir;
    }

    std::string SanitizeFileName(const std::string& name)
    {
        std::string out = name;
        for (char& c : out)
        {
            const unsigned char u = static_cast<unsigned char>(c);
            if (u < 32 || c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') c = '_';
        }
        while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
        return out.empty() ? std::string("_") : out;
    }
}
