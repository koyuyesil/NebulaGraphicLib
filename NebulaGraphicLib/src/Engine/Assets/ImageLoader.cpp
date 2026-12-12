#include "ImageLoader.h"

#include <fstream>
#include <iterator>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_PSD
#define STBI_NO_GIF
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include <stb_image.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Nebula::Assets
{
    bool Image::HasAlpha() const
    {
        for (size_t i = 3; i < rgba.size(); i += 4)
            if (rgba[i] != 255) return true;
        return false;
    }

    bool LoadImageMemory(const uint8_t* data, size_t size, Image& out, std::string* error)
    {
        int w = 0, h = 0, channels = 0;
        stbi_uc* pixels = stbi_load_from_memory(data, static_cast<int>(size), &w, &h, &channels, 4);
        if (!pixels)
        {
            if (error) *error = std::string("Görüntü çözülemedi: ") + stbi_failure_reason();
            return false;
        }
        out.width = static_cast<uint32_t>(w);
        out.height = static_cast<uint32_t>(h);
        out.rgba.assign(pixels, pixels + static_cast<size_t>(w) * h * 4);
        stbi_image_free(pixels);
        return true;
    }

    bool LoadImageFile(const std::string& path, Image& out, std::string* error)
    {
#if defined(_WIN32)
        std::wstring wide;
        if (!path.empty())
        {
            const int n = MultiByteToWideChar(CP_UTF8, 0, path.data(), static_cast<int>(path.size()), nullptr, 0);
            wide.assign(static_cast<size_t>(n), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, path.data(), static_cast<int>(path.size()), wide.data(), n);
        }
        std::ifstream in(wide, std::ios::binary);
#else
        std::ifstream in(path, std::ios::binary);
#endif
        if (!in)
        {
            if (error) *error = "Dosya açılamadı: " + path;
            return false;
        }
        const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (!LoadImageMemory(bytes.data(), bytes.size(), out, error))
        {
            if (error) *error += " (" + path + ")";
            return false;
        }
        return true;
    }
}
