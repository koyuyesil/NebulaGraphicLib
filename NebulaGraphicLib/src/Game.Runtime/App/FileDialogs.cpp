#include "FileDialogs.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#endif

namespace NebulaApp
{
#if defined(_WIN32)
    namespace
    {
        constexpr wchar_t SceneFilter[] = L"Nebula sahnesi (*.nscene)\0*.nscene\0Tüm dosyalar (*.*)\0*.*\0";

        std::string Narrow(const wchar_t* w)
        {
            const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
            if (n <= 1) return {};
            std::string s(static_cast<size_t>(n - 1), '\0');
            WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
            return s;
        }

        std::wstring Widen(const std::string& s)
        {
            if (s.empty()) return {};
            const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
            std::wstring w(static_cast<size_t>(n), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
            return w;
        }
    }

    std::string OpenSceneFileDialog(void* ownerWindow)
    {
        wchar_t file[MAX_PATH] = L"";
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = static_cast<HWND>(ownerWindow);
        ofn.lpstrFilter = SceneFilter;
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
        return GetOpenFileNameW(&ofn) ? Narrow(file) : std::string();
    }

    std::string SaveSceneFileDialog(void* ownerWindow, const std::string& suggestedName)
    {
        wchar_t file[MAX_PATH] = L"";
        const std::wstring suggested = Widen(suggestedName);
        wcsncpy_s(file, suggested.c_str(), _TRUNCATE);
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = static_cast<HWND>(ownerWindow);
        ofn.lpstrFilter = SceneFilter;
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = L"nscene";
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
        return GetSaveFileNameW(&ofn) ? Narrow(file) : std::string();
    }
    std::string OpenModelFileDialog(void* ownerWindow)
    {
        static constexpr wchar_t ModelFilter[] =
            L"3D model (*.obj; *.gltf; *.glb)\0*.obj;*.gltf;*.glb\0Wavefront OBJ (*.obj)\0*.obj\0glTF 2.0 (*.gltf; *.glb)\0*.gltf;*.glb\0Tüm dosyalar (*.*)\0*.*\0";
        wchar_t file[MAX_PATH] = L"";
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = static_cast<HWND>(ownerWindow);
        ofn.lpstrFilter = ModelFilter;
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
        return GetOpenFileNameW(&ofn) ? Narrow(file) : std::string();
    }

    std::string OpenImageFileDialog(void* ownerWindow)
    {
        static constexpr wchar_t ImageFilter[] =
            L"Görüntü (*.png; *.jpg; *.jpeg; *.tga; *.bmp)\0*.png;*.jpg;*.jpeg;*.tga;*.bmp\0Tüm dosyalar (*.*)\0*.*\0";
        wchar_t file[MAX_PATH] = L"";
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = static_cast<HWND>(ownerWindow);
        ofn.lpstrFilter = ImageFilter;
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
        return GetOpenFileNameW(&ofn) ? Narrow(file) : std::string();
    }

    void OpenInShell(const std::string& path)
    {
        ShellExecuteW(nullptr, L"open", Widen(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
#else
    std::string OpenModelFileDialog(void*) { return {}; }
    std::string OpenImageFileDialog(void*) { return {}; }
    void OpenInShell(const std::string&) {}
    std::string OpenSceneFileDialog(void*) { return {}; }
    std::string SaveSceneFileDialog(void*, const std::string&) { return {}; }
#endif
}
