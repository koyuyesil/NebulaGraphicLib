#include "FileDialogs.h"

#include <filesystem>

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
#include <shobjidl.h>
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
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

    // Sahne iletişim kutuları projenin Scenes klasöründe açılır: kaydedilen sahne projenin parçası olur.
    static std::wstring ScenesFolder()
    {
        std::error_code ec;
        const std::filesystem::path scenes = std::filesystem::current_path(ec) / "Scenes";
        std::filesystem::create_directories(scenes, ec);
        return scenes.wstring();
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
        const std::wstring folder = ScenesFolder();
        ofn.lpstrInitialDir = folder.c_str();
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
        const std::wstring folder = ScenesFolder();
        ofn.lpstrInitialDir = folder.c_str();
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

    std::string PickFolderDialog(void* ownerWindow, const std::string& title, const std::string& initialDir)
    {
        // Ortak öğe iletişim kutusu (IFileOpenDialog, FOS_PICKFOLDERS): Vista ve sonrası.
        const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        std::string result;
        IFileOpenDialog* dialog = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        {
            DWORD options = 0;
            dialog->GetOptions(&options);
            dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
            const std::wstring wtitle = Widen(title);
            if (!wtitle.empty()) dialog->SetTitle(wtitle.c_str());
            if (!initialDir.empty())
            {
                IShellItem* folder = nullptr;
                if (SUCCEEDED(SHCreateItemFromParsingName(Widen(initialDir).c_str(), nullptr, IID_PPV_ARGS(&folder))))
                {
                    dialog->SetFolder(folder);
                    folder->Release();
                }
            }
            if (SUCCEEDED(dialog->Show(static_cast<HWND>(ownerWindow))))
            {
                IShellItem* item = nullptr;
                if (SUCCEEDED(dialog->GetResult(&item)))
                {
                    PWSTR path = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
                    {
                        result = Narrow(path);
                        CoTaskMemFree(path);
                    }
                    item->Release();
                }
            }
            dialog->Release();
        }
        if (SUCCEEDED(init)) CoUninitialize();
        return result;
    }

    void OpenInShell(const std::string& path)
    {
        ShellExecuteW(nullptr, L"open", Widen(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
#else
    std::string OpenModelFileDialog(void*) { return {}; }
    std::string OpenImageFileDialog(void*) { return {}; }
    void OpenInShell(const std::string&) {}
    std::string PickFolderDialog(void*, const std::string&, const std::string&) { return {}; }
    std::string OpenSceneFileDialog(void*) { return {}; }
    std::string SaveSceneFileDialog(void*, const std::string&) { return {}; }
#endif
}
