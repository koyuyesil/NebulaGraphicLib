#pragma once

// Bulut biçimi için döşenebilir 3B gürültü (128³): Perlin–Worley tabanı ve Worley ayrıntısı (Schneider & Vos 2015; Perlin 2002,
// "Improving Noise"; Worley 1996, "A Cellular Texture Basis Function"). Taban eşit olasılıklı dağılıma çevrilir (histogram eşitleme):
// 1 − α eşiğinin üstünde kalan hacim payı tam α olur, böylece örtü haritasının değeri korunur.

#include <cstdint>
#include <vector>

namespace Nebula::Pbr
{
    struct CloudNoiseVolume
    {
        int size = 0;
        std::vector<uint8_t> shape, detail;   // x + size·(y + size·z)
    };
    // Belirlenimcidir (tohum sabit); dilimler iş parçacıklarına bölünür.
    CloudNoiseVolume GenerateCloudNoise(int size);
    // 2B atlas (RGBA8): dilimler `columns` sütunlu döşemelerde, her döşeme bir teksel sarmalı paylı; R, G = tabanın z ve z + 1 dilimi,
    // B, A = ayrıntının. Tek doğrusal okuma üç doğrusal örnek verir.
    std::vector<uint8_t> PackCloudNoiseAtlas(const CloudNoiseVolume& volume, int columns, int& width, int& height);
}
