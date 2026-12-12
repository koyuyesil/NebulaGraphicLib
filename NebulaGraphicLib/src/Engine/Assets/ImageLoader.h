#pragma once

// Görüntü dosyası çözücü (PNG, JPEG, TGA, BMP, HDR değil): stb_image (S. Barrett, kamu malı / MIT).
// Çıkış her zaman 8 bit RGBA, satırlar yukarıdan aşağıya (glTF/D3D doku koordinat kuralı: (0,0) sol üst).
// Bu katman grafik API'sine bağlı değildir; GPU'ya yükleme TextureLibrary'de yapılır.

#include <cstdint>
#include <string>
#include <vector>

namespace Nebula::Assets
{
    struct Image
    {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<uint8_t> rgba; // width × height × 4
        bool HasAlpha() const;     // en az bir piksel tam opak değilse
    };

    // Dosyadan (UTF-8 yol) çözer. Başarısızsa false ve hata metni.
    bool LoadImageFile(const std::string& path, Image& out, std::string* error = nullptr);
    // Bellekten çözer (glTF içine gömülü görüntüler, bufferView).
    bool LoadImageMemory(const uint8_t* data, size_t size, Image& out, std::string* error = nullptr);
}
