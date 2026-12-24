#include "ImageLoader.h"

#include <fstream>
#include <iterator>

#define STB_IMAGE_IMPLEMENTATION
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

#include "../Core/Utf8Path.h"

namespace Nebula::Assets
{
    namespace
    {
        // Dosyanın tamamı tek okumayla (karakter karakter okuma büyük dokularda saniyeler sürer). Hata: boş dizi.
        std::vector<uint8_t> ReadAll(std::ifstream& in)
        {
            in.seekg(0, std::ios::end);
            const std::streamoff size = in.tellg();
            if (!in || size <= 0) return {};
            in.seekg(0, std::ios::beg);
            std::vector<uint8_t> bytes(static_cast<size_t>(size));
            in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
            if (in.gcount() != static_cast<std::streamsize>(size)) return {};
            return bytes;
        }
    }

    bool Image::HasAlpha() const
    {
        if (channels != 4) return false;
        for (size_t i = 3; i < rgba.size(); i += 4)
            if (rgba[i] != 255) return true;
        return false;
    }

    bool LoadImageMemory(const uint8_t* data, size_t size, Image& out, std::string* error, int wanted)
    {
        int w = 0, h = 0, channels = 0;
        stbi_uc* pixels = stbi_load_from_memory(data, static_cast<int>(size), &w, &h, &channels, wanted);
        if (!pixels)
        {
            if (error) *error = std::string("Görüntü çözülemedi: ") + stbi_failure_reason();
            return false;
        }
        out.width = static_cast<uint32_t>(w);
        out.height = static_cast<uint32_t>(h);
        out.channels = static_cast<uint32_t>(wanted);
        out.rgba.assign(pixels, pixels + static_cast<size_t>(w) * h * wanted);
        stbi_image_free(pixels);
        return true;
    }

    bool LoadGray16File(const std::string& path, uint32_t& width, uint32_t& height, std::vector<uint16_t>& out, std::string* error)
    {
        std::ifstream in(Core::Utf8Path(path), std::ios::binary);
        if (!in)
        {
            if (error) *error = "Dosya açılamadı: " + path;
            return false;
        }
        const std::vector<uint8_t> bytes = ReadAll(in);
        int w = 0, h = 0, channels = 0;
        stbi_us* pixels = stbi_load_16_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &channels, 1);
        if (!pixels)
        {
            if (error) *error = std::string("Görüntü çözülemedi: ") + stbi_failure_reason() + " (" + path + ")";
            return false;
        }
        width = static_cast<uint32_t>(w);
        height = static_cast<uint32_t>(h);
        out.assign(pixels, pixels + static_cast<size_t>(w) * h);
        stbi_image_free(pixels);
        return true;
    }

    bool LoadHdrFile(const std::string& path, uint32_t& width, uint32_t& height, std::vector<float>& rgb, std::string* error)
    {
        std::ifstream in(Core::Utf8Path(path), std::ios::binary);
        if (!in)
        {
            if (error) *error = "Dosya açılamadı: " + path;
            return false;
        }
        const std::vector<uint8_t> bytes = ReadAll(in);
        int w = 0, h = 0, channels = 0;
        float* pixels = stbi_loadf_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &channels, 3);
        if (!pixels)
        {
            if (error) *error = std::string("HDR çözülemedi: ") + stbi_failure_reason() + " (" + path + ")";
            return false;
        }
        width = static_cast<uint32_t>(w);
        height = static_cast<uint32_t>(h);
        rgb.assign(pixels, pixels + static_cast<size_t>(w) * h * 3);
        stbi_image_free(pixels);
        return true;
    }

    bool LoadImageFile(const std::string& path, Image& out, std::string* error, int channels)
    {
        std::ifstream in(Core::Utf8Path(path), std::ios::binary);
        if (!in)
        {
            if (error) *error = "Dosya açılamadı: " + path;
            return false;
        }
        const std::vector<uint8_t> bytes = ReadAll(in);
        if (!LoadImageMemory(bytes.data(), bytes.size(), out, error, channels))
        {
            if (error) *error += " (" + path + ")";
            return false;
        }
        return true;
    }
}
