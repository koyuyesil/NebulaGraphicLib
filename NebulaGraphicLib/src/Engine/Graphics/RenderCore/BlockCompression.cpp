#include "BlockCompression.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace Nebula
{
    namespace
    {
        constexpr int Weights2[4] = { 0, 21, 43, 64 };
        constexpr int Weights4[16] = { 0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 };
        int Interpolate(int a, int b, int w) { return ((64 - w) * a + w * b + 32) >> 6; }

        // 128 bitlik blok, en düşük bitten başlayarak (bayt sırası küçükten büyüğe).
        struct BitWriter
        {
            uint64_t word[2] = {};
            int at = 0;
            void Put(uint32_t value, int bits)
            {
                const int shift = at & 63;
                word[at >> 6] |= uint64_t(value) << shift;
                if (shift + bits > 64) word[1] |= uint64_t(value) >> (64 - shift);
                at += bits;
            }
        };
        struct BitReader
        {
            const uint8_t* in;
            int at = 0;
            uint32_t Get(int bits)
            {
                uint32_t v = 0;
                for (int i = 0; i < bits; ++i, ++at) v |= uint32_t((in[at >> 3] >> (at & 7)) & 1) << i;
                return v;
            }
        };

        int Round(float v) { return int(v + 0.5f); }   // v ≥ 0

        // Noktaların ana eksenindeki uçlar (ilk K kanal).
        template <int K>
        void FitLine(const uint8_t* px, float lo[4], float hi[4])
        {
            int sum[K] = {}, product[K][K] = {};
            for (int i = 0; i < 16; ++i)
                for (int a = 0; a < K; ++a)
                {
                    const int v = px[i * 4 + a];
                    sum[a] += v;
                    for (int b = a; b < K; ++b) product[a][b] += v * px[i * 4 + b];
                }
            float mean[K], cov[K][K];
            for (int a = 0; a < K; ++a)
            {
                mean[a] = float(sum[a]) / 16.0f;
                for (int b = a; b < K; ++b) cov[a][b] = cov[b][a] = float(16 * product[a][b] - sum[a] * sum[b]) / 16.0f;   // tam sayı: yuvarlama hatası yok
            }
            // Kuvvet yinelemesi: değişintisi en büyük kanalın satırından başlar.
            int widest = 0;
            for (int c = 1; c < K; ++c) if (cov[c][c] > cov[widest][widest]) widest = c;
            float axis[K];
            for (int c = 0; c < K; ++c) axis[c] = cov[widest][c];
            for (int k = 0; k < 4; ++k)
            {
                float next[K] = {}, largest = 0.0f;
                for (int a = 0; a < K; ++a) { for (int b = 0; b < K; ++b) next[a] += cov[a][b] * axis[b]; largest = std::max(largest, std::fabs(next[a])); }
                if (largest < 1e-6f) break;
                for (int c = 0; c < K; ++c) axis[c] = next[c] / largest;
            }
            float norm = 0.0f, tMin = 0.0f, tMax = 0.0f;
            for (int c = 0; c < K; ++c) norm += axis[c] * axis[c];
            if (norm > 1e-12f)
                for (int i = 0; i < 16; ++i)
                {
                    float t = 0.0f;
                    for (int c = 0; c < K; ++c) t += (float(px[i * 4 + c]) - mean[c]) * axis[c];
                    tMin = std::min(tMin, t / norm);
                    tMax = std::max(tMax, t / norm);
                }
            for (int c = 0; c < K; ++c)
            {
                lo[c] = std::clamp(mean[c] + tMin * axis[c], 0.0f, 255.0f);
                hi[c] = std::clamp(mean[c] + tMax * axis[c], 0.0f, 255.0f);
            }
        }

        // Her piksele en yakın basamak; toplam karesel hata. Basamaklar uçlar arasındaki doğrunun üzerinde ve neredeyse eşit
        // aralıklıdır: pikselin doğruya izdüşümü en yakın basamağı verir, yuvarlama için iki komşusu da denenir.
        template <int K>
        int Assign(const uint8_t* px, int first, const int* a, const int* b, const int* weights, int steps, uint8_t index[16])
        {
            int palette[16][4];
            for (int s = 0; s < steps; ++s) for (int c = 0; c < K; ++c) palette[s][c] = Interpolate(a[c], b[c], weights[s]);
            int axis[4] = {}, length = 0;
            for (int c = 0; c < K; ++c) { axis[c] = b[c] - a[c]; length += axis[c] * axis[c]; }
            const float scale = length > 0 ? float(steps - 1) / float(length) : 0.0f;
            int total = 0;
            for (int i = 0; i < 16; ++i)
            {
                int along = 0;
                for (int c = 0; c < K; ++c) along += (px[i * 4 + first + c] - a[c]) * axis[c];
                const int near = std::clamp(int(float(along) * scale + 0.5f), 0, steps - 1);
                int best = 1 << 30;
                for (int s = std::max(near - 1, 0); s <= std::min(near + 1, steps - 1); ++s)
                {
                    int e = 0;
                    for (int c = 0; c < K; ++c) { const int d = px[i * 4 + first + c] - palette[s][c]; e += d * d; }
                    if (e < best) { best = e; index[i] = uint8_t(s); }
                }
                total += best;
            }
            return total;
        }

        int Expand7(int v) { return (v << 1) | (v >> 6); }

        void EncodeBlock(const uint8_t px[64], uint8_t out[16])
        {
            // Kip 6: uç = 7 bit + uç başına ortak alt bit.
            float lo[4], hi[4];
            int alphaLow = 255, alphaHigh = 0;
            for (int i = 0; i < 16; ++i) { alphaLow = std::min<int>(alphaLow, px[i * 4 + 3]); alphaHigh = std::max<int>(alphaHigh, px[i * 4 + 3]); }
            const bool flatAlpha = alphaLow == alphaHigh;   // iki kipin renk doğrusu aynıdır
            if (flatAlpha) { FitLine<3>(px, lo, hi); lo[3] = hi[3] = float(alphaLow); }
            else FitLine<4>(px, lo, hi);
            int q[2][4], p[2], end[2][4];
            for (int e = 0; e < 2; ++e)
            {
                const float* v = e ? hi : lo;
                float best = 1e30f;
                for (int bit = 0; bit < 2; ++bit)
                {
                    float error = 0.0f;
                    int t[4];
                    for (int c = 0; c < 4; ++c)
                    {
                        t[c] = std::min(Round(std::max((v[c] - float(bit)) * 0.5f, 0.0f)), 127);
                        const float d = v[c] - float(t[c] * 2 + bit);
                        error += d * d;
                    }
                    if (error < best) { best = error; p[e] = bit; std::copy(t, t + 4, q[e]); }
                }
                for (int c = 0; c < 4; ++c) end[e][c] = q[e][c] * 2 + p[e];
            }
            uint8_t index6[16];
            const int error6 = Assign<4>(px, 0, end[0], end[1], Weights4, 16, index6);

            // Kip 5: renk 7 bit uçlar, alfa 8 bit uçlar, ayrı dizinler.
            if (!flatAlpha) FitLine<3>(px, lo, hi);
            int c5[2][3], e5[2][3], a5[2] = { alphaLow, alphaHigh };
            for (int c = 0; c < 3; ++c)
                for (int e = 0; e < 2; ++e)
                {
                    c5[e][c] = std::min(Round((e ? hi : lo)[c] * (127.0f / 255.0f)), 127);
                    e5[e][c] = Expand7(c5[e][c]);
                }
            uint8_t indexC[16], indexA[16];
            const int error5 = Assign<3>(px, 0, e5[0], e5[1], Weights2, 4, indexC) + Assign<1>(px, 3, &a5[0], &a5[1], Weights2, 4, indexA);

            BitWriter w;
            // İlk pikselin dizininin üst biti yazılmaz (0 sayılır): gerekirse uçlar değiştirilir.
            if (error6 <= error5)
            {
                if (index6[0] & 8)
                {
                    std::swap(q[0], q[1]);
                    std::swap(p[0], p[1]);
                    for (uint8_t& i : index6) i = uint8_t(15 - i);
                }
                w.Put(1u << 6, 7);
                for (int c = 0; c < 4; ++c) for (int e = 0; e < 2; ++e) w.Put(uint32_t(q[e][c]), 7);
                w.Put(uint32_t(p[0]), 1);
                w.Put(uint32_t(p[1]), 1);
                for (int i = 0; i < 16; ++i) w.Put(index6[i], i ? 4 : 3);
                std::memcpy(out, w.word, 16);
                return;
            }
            if (indexC[0] & 2) { std::swap(c5[0], c5[1]); for (uint8_t& i : indexC) i = uint8_t(3 - i); }
            if (indexA[0] & 2) { std::swap(a5[0], a5[1]); for (uint8_t& i : indexA) i = uint8_t(3 - i); }
            w.Put(1u << 5, 6);
            w.Put(0, 2);   // kanal değiştirme yok
            for (int c = 0; c < 3; ++c) for (int e = 0; e < 2; ++e) w.Put(uint32_t(c5[e][c]), 7);
            for (int a : a5) w.Put(uint32_t(a), 8);
            for (int i = 0; i < 16; ++i) w.Put(indexC[i], i ? 2 : 1);
            for (int i = 0; i < 16; ++i) w.Put(indexA[i], i ? 2 : 1);
            std::memcpy(out, w.word, 16);
        }

        const std::array<float, 256>& SrgbTable()
        {
            static const std::array<float, 256> table = [] {
                std::array<float, 256> t{};
                for (int i = 0; i < 256; ++i)
                {
                    const float c = float(i) / 255.0f;
                    t[size_t(i)] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
                }
                return t;
            }();
            return table;
        }
        // Doğrusal → sRGB: 65536 değerlik tablo (karanlık uçta bile bir sRGB basamağına yaklaşık 20 giriş düşer).
        const std::vector<uint8_t>& ToSrgbTable()
        {
            static const std::vector<uint8_t> table = [] {
                std::vector<uint8_t> t(65536);
                for (size_t i = 0; i < t.size(); ++i)
                {
                    const float v = float(i) / 65535.0f;
                    const float c = v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
                    t[i] = uint8_t(std::clamp(int(std::lround(c * 255.0f)), 0, 255));
                }
                return t;
            }();
            return table;
        }
    }

    std::vector<std::byte> CompressBC7(const uint8_t* rgba, uint32_t width, uint32_t height, bool srgb)
    {
        std::vector<std::byte> out;
        if (!rgba || width == 0 || height == 0) return out;
        const auto& linear = SrgbTable();
        const auto& toSrgb = ToSrgbTable();
        std::vector<uint8_t> level(rgba, rgba + size_t(width) * height * 4);
        for (;;)
        {
            const size_t at = out.size();
            out.resize(at + BC7LevelBytes(width, height));
            uint8_t* to = reinterpret_cast<uint8_t*>(out.data()) + at;
            for (uint32_t by = 0; by < height; by += 4)
                for (uint32_t bx = 0; bx < width; bx += 4, to += 16)
                {
                    uint8_t px[64];
                    for (uint32_t y = 0; y < 4; ++y)
                        for (uint32_t x = 0; x < 4; ++x)
                            std::memcpy(px + (y * 4 + x) * 4, &level[(size_t(std::min(by + y, height - 1)) * width + std::min(bx + x, width - 1)) * 4], 4);
                    EncodeBlock(px, to);
                }
            if (width == 1 && height == 1) break;
            const uint32_t w = std::max(1u, width / 2), h = std::max(1u, height / 2);
            std::vector<uint8_t> next(size_t(w) * h * 4);
            for (uint32_t y = 0; y < h; ++y)
                for (uint32_t x = 0; x < w; ++x)
                {
                    const uint32_t x0 = std::min(x * 2, width - 1), x1 = std::min(x * 2 + 1, width - 1), y0 = std::min(y * 2, height - 1), y1 = std::min(y * 2 + 1, height - 1);
                    const uint8_t* s[4] = { &level[(size_t(y0) * width + x0) * 4], &level[(size_t(y0) * width + x1) * 4],
                        &level[(size_t(y1) * width + x0) * 4], &level[(size_t(y1) * width + x1) * 4] };
                    for (int c = 0; c < 4; ++c)
                    {
                        uint8_t& o = next[(size_t(y) * w + x) * 4 + size_t(c)];
                        if (srgb && c < 3) o = toSrgb[size_t(std::min(0.25f * (linear[s[0][c]] + linear[s[1][c]] + linear[s[2][c]] + linear[s[3][c]]), 1.0f) * 65535.0f + 0.5f)];
                        else o = uint8_t((s[0][c] + s[1][c] + s[2][c] + s[3][c] + 2) / 4);
                    }
                }
            level = std::move(next);
            width = w;
            height = h;
        }
        return out;
    }

    void DecodeBC7Block(const uint8_t block[16], uint8_t rgba[64])
    {
        BitReader r{ block };
        int mode = 0;
        while (mode < 8 && !r.Get(1)) ++mode;
        int end[2][4] = {};
        std::memset(rgba, 0, 64);
        if (mode == 6)
        {
            for (int c = 0; c < 4; ++c) for (int e = 0; e < 2; ++e) end[e][c] = int(r.Get(7)) * 2;
            for (int e = 0; e < 2; ++e) { const int bit = int(r.Get(1)); for (int c = 0; c < 4; ++c) end[e][c] += bit; }
            for (int i = 0; i < 16; ++i)
            {
                const int weight = Weights4[r.Get(i ? 4 : 3)];
                for (int c = 0; c < 4; ++c) rgba[i * 4 + c] = uint8_t(Interpolate(end[0][c], end[1][c], weight));
            }
        }
        else if (mode == 5)
        {
            r.Get(2);
            for (int c = 0; c < 3; ++c) for (int e = 0; e < 2; ++e) end[e][c] = Expand7(int(r.Get(7)));
            for (int e = 0; e < 2; ++e) end[e][3] = int(r.Get(8));
            for (int pass = 0; pass < 2; ++pass)
                for (int i = 0; i < 16; ++i)
                {
                    const int weight = Weights2[r.Get(i ? 2 : 1)];
                    for (int c = pass ? 3 : 0; c < (pass ? 4 : 3); ++c) rgba[i * 4 + c] = uint8_t(Interpolate(end[0][c], end[1][c], weight));
                }
        }
    }
}
