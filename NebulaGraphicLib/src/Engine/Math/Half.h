#pragma once

// IEEE 754-2008 binary32 → binary16 (yarım duyarlık) çevirisi, en yakına yuvarlama (eşitlikte çifte; IEEE varsayılanı).
// Taşma ±∞, NaN sessiz NaN, 2^−14 altı alt normal. RGBA16F doku verisi hazırlamak için (GPU'nun okuduğu biçim).
// Donanım karşılığı: x86 F16C VCVTPS2PH (yuvarlama kipi 0) ile bit bit aynıdır (test: aytest [13]).

#include <cstdint>
#include <cstring>

namespace Nebula
{
    inline uint16_t FloatToHalf(float value)
    {
        uint32_t x;
        std::memcpy(&x, &value, sizeof x);
        const uint16_t sign = uint16_t((x >> 16) & 0x8000u);
        const uint32_t absx = x & 0x7FFFFFFFu;
        if (absx > 0x7F800000u) return uint16_t(sign | 0x7E00u | ((absx >> 13) & 0x3FFu));  // NaN (sessiz, yük korunur)
        if (absx == 0x7F800000u) return uint16_t(sign | 0x7C00u);                            // ∞
        if (absx >= 0x477FF000u) return uint16_t(sign | 0x7C00u);                            // taşma: 65520 ve üstü ∞'a yuvarlanır
        if (absx < 0x38800000u)                                                              // |x| < 2^−14: alt normal
        {
            if (absx < 0x33000000u) return sign;                                             // |x| ≤ 2^−25 sıfıra (eşitlik çifte)
            const uint32_t mant = (absx & 0x007FFFFFu) | 0x00800000u;
            const int shift = 126 - int(absx >> 23);   // değer = mant·2^(e−150); yarım alt normal = h·2^−24
            uint32_t h = mant >> shift;
            const uint32_t rest = mant & ((1u << shift) - 1u), halfway = 1u << (shift - 1);
            if (rest > halfway || (rest == halfway && (h & 1u))) ++h;
            return uint16_t(sign | h);
        }
        uint32_t h = (absx - 0x38000000u) >> 13;       // üs yeniden yanlılanır (127 → 15), mantis 23 → 10 bit
        const uint32_t rest = absx & 0x1FFFu;
        if (rest > 0x1000u || (rest == 0x1000u && (h & 1u))) ++h;   // taşan mantis üsse geçer (doğru sonuç)
        return uint16_t(sign | h);
    }
}
