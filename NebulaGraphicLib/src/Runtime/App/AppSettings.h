#pragma once

// Uygulama ayarları (settings.json): çözünürlük, MSAA, VSync, grafik API'si, pencere başlığı.

#include <cstdint>
#include <filesystem>
#include <string>

namespace NebulaApp
{
    struct AppSettings
    {
        uint32_t width = 1280;
        uint32_t height = 720;
        bool antialiasing = true;
        bool vsync = true;
        std::string backend = "opengl";
        std::string title = "Nebula Graphic Lib - aerospace.tr | KoyuMavi team";
    };

#if defined(_WIN32)
    constexpr const char* OsDefaultBackend = "d3d11";
#else
    constexpr const char* OsDefaultBackend = "opengl";
#endif

    std::string ToLower(std::string text);
    bool IsBackendSupportedOnPlatform(const std::string& backend);
    std::string GetBackendDisplayName(const std::string& backend);

    void SaveSettings(const std::filesystem::path& file, const AppSettings& settings);
    AppSettings LoadSettings(const std::filesystem::path& file);
}
