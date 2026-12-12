#pragma once

// Yerleşik yordamsal dokular (dosya gerektirmeyen örnek malzemeler için).
//  - checker, grid: düzgün desenler.
//  - bricks: tuğla + harç; bricks-height ondan yükseklik alanı; bricks-normal yükseklik alanının merkezi
//    farklarla türevinden üretilen teğet uzayı normal haritası (n = normalize(−s·∂h/∂u, −s·∂h/∂v, 1); glTF
//    kuralı: +Y yeşil yukarı — v aşağı arttığı için ∂h/∂v işareti çevrilir).
//  - noise: değer gürültüsünün fraktal toplamı (fBm; Perlin 1985, Ebert ve ark. "Texturing & Modeling", böl. 2).
//  - flat-normal: düz normal (0.5, 0.5, 1).
// Hepsi döşenebilir (kenarlar sarmalı uyumlu): UV tekrarında dikiş görünmez.

#include "ImageLoader.h"

#include <string>
#include <vector>

namespace Nebula::Assets
{
    std::vector<std::string> ProceduralTextureNames();
    // name: önek olmadan ("checker"). Bilinmeyen adda false.
    bool GenerateProceduralTexture(const std::string& name, Image& out, uint32_t size = 512);
}
