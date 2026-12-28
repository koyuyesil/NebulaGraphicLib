#pragma once

// BC7 blok sıkıştırma (CPU'da, arka iş parçacığında kullanılabilir): 4 × 4 piksel → 16 bayt, RGBA8'in dörtte biri bellek.
//
// Biçim: Microsoft, "BC7 Format" ve "BC7 Format Mode Reference" (Direct3D 11); OpenGL'de BPTC (4.2 çekirdeği, aynı bitler).
// Kullanılan kipler: 6 (RGBA tek doğru, 7 bit + ortak bit uç, 16 basamak) ve 5 (renk ve alfa ayrı doğrular, 4'er basamak). Uçlar
// ana eksene izdüşümle bulunur (en büyük değişinti yönü; van Waveren 2006, "Real-Time DXT Compression" aralık uydurmasının ana
// eksenli hâli), hatası küçük olan kip yazılır. Kayıplıdır: hata `imagery` testinde ölçülür.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Nebula
{
    // Tam mip zinciri (kenar 1'e kadar), düzeyler arka arkaya. srgb: renk mip'leri doğrusal uzayda ortalanır (IEC 61966-2-1);
    // alfa olduğu gibi ortalanır. Kenarlar 4'ün katı olmayan düzeylerde son satır/sütun yinelenir.
    std::vector<std::byte> CompressBC7(const uint8_t* rgba, uint32_t width, uint32_t height, bool srgb);

    // Bir düzeyin boyu (bayt).
    constexpr size_t BC7LevelBytes(uint32_t width, uint32_t height) { return size_t((width + 3) / 4) * ((height + 3) / 4) * 16; }

    // Yalnız kip 5 ve 6'yı çözer (test).
    void DecodeBC7Block(const uint8_t block[16], uint8_t rgba[64]);
}
