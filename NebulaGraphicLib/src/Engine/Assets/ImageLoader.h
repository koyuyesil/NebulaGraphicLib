#pragma once

// Görüntü dosyası çözücü (PNG, JPEG, TGA, BMP; Radiance HDR ayrı işlevle): stb_image (S. Barrett, kamu malı / MIT).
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
        uint32_t channels = 4;     // 4: RGBA, 1: gri (örtü haritaları)
        std::vector<uint8_t> rgba; // width × height × channels
        bool HasAlpha() const;     // en az bir piksel tam opak değilse
    };

    // Dosyadan (UTF-8 yol) çözer. Başarısızsa false ve hata metni.
    bool LoadImageFile(const std::string& path, Image& out, std::string* error = nullptr, int channels = 4);
    // Bellekten çözer (glTF içine gömülü görüntüler, bufferView).
    bool LoadImageMemory(const uint8_t* data, size_t size, Image& out, std::string* error = nullptr, int channels = 4);
    // 16 bit tek kanallı görüntü (yükseklik haritası, 16 bit gri PNG). Değerler dönüştürülmeden okunur.
    bool LoadGray16File(const std::string& path, uint32_t& width, uint32_t& height, std::vector<uint16_t>& out, std::string* error = nullptr);
    // Radiance HDR (RGBE, Ward 1991; düz ya da satır kodlu), doğrusal float RGB: width × height × 3.
    bool LoadHdrFile(const std::string& path, uint32_t& width, uint32_t& height, std::vector<float>& rgb, std::string* error = nullptr);
}
