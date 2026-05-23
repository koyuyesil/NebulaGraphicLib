#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

namespace Nebula::Core {

struct AppSettings {
    uint32_t width = 1280;
    uint32_t height = 720;
    bool antialiasing = true;
    std::string backend = "opengl";
    std::string title = "Nebula Graphic Lib - Wireframe Viewer";
};

bool IsBackendSupportedOnPlatform(const std::string& backend);
std::string GetBackendDisplayName(const std::string& backend);
std::string GetBackendRuntimeInfo(const std::string& backend);
const char* GetOsDefaultBackend();

AppSettings LoadSettings(const std::filesystem::path& file);
void SaveSettings(const std::filesystem::path& file, const AppSettings& settings);
std::string ToLower(std::string text);

} // namespace Nebula::Core
