#pragma once

// Yerleşik yordamsal dokular (dosya gerektirmeyen örnek malzemeler için).
//  - checker, grid: düzgün desenler.
//  - bricks: tuğla + harç; bricks-height ondan yükseklik alanı; bricks-normal yükseklik alanının merkezi
//    farklarla türevinden üretilen teğet uzayı normal haritası (n = normalize(−s·∂h/∂u, −s·∂h/∂v, 1); glTF
//    kuralı: +Y yeşil yukarı — v aşağı arttığı için ∂h/∂v işareti çevrilir).
//  - noise: değer gürültüsünün fraktal toplamı (fBm; Perlin 1985, Ebert ve ark. "Texturing & Modeling", böl. 2).
//  - flat-normal: düz normal (0.5, 0.5, 1).
//  - regolith: hava aşındırmasız toz zemin (Ay). R, G = eğim (∂h/∂u, ∂h/∂v; bayt = 128 + 127 × eğim / RegolithSlopeMax,
//    boyutsuz: h ve u aynı birimde), B = albedo sapması (0,5: ortalama), A = 1. Yükseklik alanı: küçük kraterler + fBm.
//    Krater sayısı denge dağılımı N(>D) ∝ D⁻² (Gault 1970, Radio Science 5; Xiao & Werner 2015, JGR Planets 120): bu
//    dağılım ölçekten bağımsızdır, aynı doku farklı boylarda üst üste örneklenebilir. Çoğu krater yaşlıdır: derinlik,
//    yayınımla aşınma (Soderblom 1970, JGR 75; Fassett & Thomson 2014, JGR Planets 119) için rastgele azaltılır.
// Hepsi döşenebilir (kenarlar sarmalı uyumlu): UV tekrarında dikiş görünmez.

#include "ImageLoader.h"

#include <string>
#include <vector>

namespace Nebula::Assets
{
    constexpr float RegolithSlopeMax = 1.0f;   // "regolith" dokusunun R, G kanallarının tam ölçeği
    std::vector<std::string> ProceduralTextureNames();
    // name: önek olmadan ("checker"). Bilinmeyen adda false.
    bool GenerateProceduralTexture(const std::string& name, Image& out, uint32_t size = 512);
}
