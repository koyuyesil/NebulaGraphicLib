#include "ProceduralTextures.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Nebula::Assets
{
    namespace
    {
        uint8_t ToByte(float v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); }

        void Put(Image& img, uint32_t x, uint32_t y, float r, float g, float b, float a = 1.0f)
        {
            uint8_t* p = &img.rgba[(static_cast<size_t>(y) * img.width + x) * 4];
            p[0] = ToByte(r); p[1] = ToByte(g); p[2] = ToByte(b); p[3] = ToByte(a);
        }

        // Kafes noktasında tam sayı karması (Wang hash türevi), [0,1).
        float Hash(int x, int y, int period)
        {
            x = ((x % period) + period) % period;
            y = ((y % period) + period) % period;
            uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u;
            h = (h ^ (h >> 13)) * 1274126177u;
            h ^= h >> 16;
            return static_cast<float>(h & 0xFFFFFF) / 16777216.0f;
        }

        // Döşenebilir değer gürültüsü: kafes değerleri arasında beşinci derece yumuşak adım (Perlin 2002) ile ara değer.
        float ValueNoise(float x, float y, int period)
        {
            const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
            const float fx = x - x0, fy = y - y0;
            auto fade = [](float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); };
            const float u = fade(fx), v = fade(fy);
            const float a = Hash(x0, y0, period), b = Hash(x0 + 1, y0, period);
            const float c = Hash(x0, y0 + 1, period), d = Hash(x0 + 1, y0 + 1, period);
            return (a + (b - a) * u) + ((c + (d - c) * u) - (a + (b - a) * u)) * v;
        }

        float Fbm(float x, float y, int basePeriod)
        {
            float sum = 0.0f, amp = 0.5f, norm = 0.0f;
            int period = basePeriod;
            for (int o = 0; o < 5; ++o)
            {
                sum += amp * ValueNoise(x * (period / static_cast<float>(basePeriod)), y * (period / static_cast<float>(basePeriod)), period);
                norm += amp;
                amp *= 0.5f;
                period *= 2;
            }
            return sum / norm;
        }

        // Tuğla deseni yükseklik alanı: 1 = tuğla yüzü, 0 = harç; kenarlarda yumuşak geçiş. u, v ∈ [0,1).
        float BrickHeight(float u, float v, float* brickTone)
        {
            const int rows = 8, cols = 4;
            const float mortar = 0.035f;
            const float rv = v * rows;
            const int row = static_cast<int>(std::floor(rv));
            const float ru = u * cols + ((row & 1) ? 0.5f : 0.0f);
            const int col = static_cast<int>(std::floor(ru));
            const float fu = ru - col, fv = rv - row;
            const float du = std::min(fu, 1.0f - fu) / cols;  // doku birimine çevrilmiş harç uzaklığı
            const float dv = std::min(fv, 1.0f - fv) / rows;
            const float d = std::min(du, dv);
            if (brickTone) *brickTone = Hash(col, row, 1 << 16);
            const float t = std::clamp((d - mortar * 0.5f) / (mortar * 0.6f), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }
    }

    namespace
    {
        // SplitMix64 (Steele, Lea & Flood 2014): tohumlu, platformdan bağımsız dizi.
        struct Random
        {
            uint64_t state;
            double Next()
            {
                uint64_t z = (state += 0x9E3779B97F4A7C15ull);
                z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
                z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
                return static_cast<double>((z ^ (z >> 31)) >> 11) * (1.0 / 9007199254740992.0);
            }
        };

        // Regolit yükseklik alanı ve albedo sapması (doku birimi: kenar = 1). Döşenebilir: krater uzaklığı sarmalıdır.
        void RegolithFields(uint32_t size, std::vector<float>& height, std::vector<float>& albedo)
        {
            const size_t count = static_cast<size_t>(size) * size;
            height.assign(count, 0.0f);
            albedo.assign(count, 0.0f);
            const float inv = 1.0f / static_cast<float>(size);
            for (uint32_t y = 0; y < size; ++y)
                for (uint32_t x = 0; x < size; ++x)
                {
                    const float u = (x + 0.5f) * inv, v = (y + 0.5f) * inv;
                    const size_t k = static_cast<size_t>(y) * size + x;
                    height[k] = 0.010f * Fbm(u * 6.0f, v * 6.0f, 6) + 0.0022f * Fbm(u * 64.0f + 3.0f, v * 64.0f, 64);
                    albedo[k] = 0.30f * (Fbm(u * 5.0f, v * 5.0f + 2.0f, 5) - 0.5f) + 0.35f * (Fbm(u * 90.0f, v * 90.0f, 90) - 0.5f);
                }
            // N(>D) = c D⁻², c = 0,1 (denge; geometrik doygunluğun ~%6'sı). Ters dönüşümle örnekleme: D = D_min / √(1 − ξ (1 − (D_min/D_max)²)).
            constexpr double Dmin = 0.012, Dmax = 0.13, Density = 0.10;
            const int craters = static_cast<int>(Density * (1.0 / (Dmin * Dmin) - 1.0 / (Dmax * Dmax)));
            Random random{ 0x5EED0A7ull };
            for (int i = 0; i < craters; ++i)
            {
                const double cx = random.Next(), cy = random.Next();
                const double D = Dmin / std::sqrt(1.0 - random.Next() * (1.0 - (Dmin / Dmax) * (Dmin / Dmax)));
                const double fresh = std::pow(random.Next(), 2.2);          // çoğu yaşlı (sığ)
                const double R = 0.5 * D, depth = D * (0.03 + 0.15 * fresh), rim = 0.22 * depth;
                const int reach = static_cast<int>(std::ceil(2.2 * R * size)), ix = static_cast<int>(cx * size), iy = static_cast<int>(cy * size);
                for (int dy = -reach; dy <= reach; ++dy)
                    for (int dx = -reach; dx <= reach; ++dx)
                    {
                        const double px = (ix + dx + 0.5) * inv - cx, py = (iy + dy + 0.5) * inv - cy;
                        const double x = std::sqrt(px * px + py * py) / R;
                        if (x >= 2.2) continue;
                        // Parabolik çanak (x < 1) ve sönen sırt; ikisi yumuşak minimumla (genişlik yaşla büyür) birleşir.
                        const double bowl = rim + (depth) * (x * x - 1.0), t = (2.2 - x) / 1.2;
                        const double outer = rim * (x < 1.0 ? 1.0 : t * t * t);
                        const double w = depth * (0.12 + 0.5 * (1.0 - fresh)), h = std::max(w - std::fabs(bowl - outer), 0.0) / std::max(w, 1e-9);
                        const double value = std::min(bowl, outer) - h * h * w * 0.25;
                        const int sx = ((ix + dx) % static_cast<int>(size) + static_cast<int>(size)) % static_cast<int>(size);
                        const int sy = ((iy + dy) % static_cast<int>(size) + static_cast<int>(size)) % static_cast<int>(size);
                        const size_t k = static_cast<size_t>(sy) * size + sx;
                        height[k] += static_cast<float>(value);
                        albedo[k] += static_cast<float>(0.16 * fresh * std::exp(-(x - 1.0) * (x - 1.0) * 6.0));   // taze sırt daha parlak
                    }
            }
        }
    }

    std::vector<std::string> ProceduralTextureNames()
    {
        return { "checker", "grid", "bricks", "bricks-height", "bricks-normal", "noise", "flat-normal", "regolith" };
    }

    bool GenerateProceduralTexture(const std::string& name, Image& out, uint32_t size)
    {
        size = std::max(name == "regolith" ? 1024u : 8u, size);
        out.width = out.height = size;
        out.rgba.assign(static_cast<size_t>(size) * size * 4, 255);
        const float inv = 1.0f / static_cast<float>(size);

        if (name == "checker")
        {
            for (uint32_t y = 0; y < size; ++y)
                for (uint32_t x = 0; x < size; ++x)
                {
                    const bool odd = ((x * 8 / size) + (y * 8 / size)) & 1;
                    const float c = odd ? 0.85f : 0.35f;
                    Put(out, x, y, c, c, c);
                }
            return true;
        }
        if (name == "grid")
        {
            for (uint32_t y = 0; y < size; ++y)
                for (uint32_t x = 0; x < size; ++x)
                {
                    const float u = (x + 0.5f) * inv * 8.0f, v = (y + 0.5f) * inv * 8.0f;
                    const float du = std::abs(u - std::round(u)), dv = std::abs(v - std::round(v));
                    const float major = (std::min(du, dv) < 0.02f) ? 1.0f : 0.0f;
                    const float c = 0.55f + 0.35f * major;
                    Put(out, x, y, c, c, c);
                }
            return true;
        }
        if (name == "bricks" || name == "bricks-height")
        {
            for (uint32_t y = 0; y < size; ++y)
                for (uint32_t x = 0; x < size; ++x)
                {
                    float tone = 0.0f;
                    const float u = (x + 0.5f) * inv, v = (y + 0.5f) * inv;
                    const float h = BrickHeight(u, v, &tone);
                    if (name == "bricks-height") { Put(out, x, y, h, h, h); continue; }
                    const float grain = 0.85f + 0.3f * Fbm(u * 32.0f, v * 32.0f, 32);
                    const float r = (0.55f + 0.15f * tone) * grain, g = (0.25f + 0.06f * tone) * grain, b = (0.18f + 0.04f * tone) * grain;
                    const float m = 0.62f * (0.9f + 0.2f * Fbm(u * 64.0f, v * 64.0f, 64));
                    Put(out, x, y, m + (r - m) * h, m + (g - m) * h, m + (b - m) * h);
                }
            return true;
        }
        if (name == "bricks-normal")
        {
            std::vector<float> height(static_cast<size_t>(size) * size);
            for (uint32_t y = 0; y < size; ++y)
                for (uint32_t x = 0; x < size; ++x)
                    height[static_cast<size_t>(y) * size + x] = BrickHeight((x + 0.5f) * inv, (y + 0.5f) * inv, nullptr);
            auto h = [&](int x, int y) {
                x = (x + static_cast<int>(size)) % static_cast<int>(size);
                y = (y + static_cast<int>(size)) % static_cast<int>(size);
                return height[static_cast<size_t>(y) * size + x];
            };
            const float strength = 2.0f; // yükseklik / texel ölçeği
            for (uint32_t y = 0; y < size; ++y)
                for (uint32_t x = 0; x < size; ++x)
                {
                    const float dhdu = (h(x + 1, y) - h(x - 1, y)) * 0.5f * strength;
                    const float dhdv = (h(x, y + 1) - h(x, y - 1)) * 0.5f * strength;
                    // v aşağı doğru arttığından, +Y (yukarı) yönündeki eğim −∂h/∂v'dir.
                    float nx = -dhdu, ny = dhdv, nz = 1.0f;
                    const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                    nx /= len; ny /= len; nz /= len;
                    Put(out, x, y, nx * 0.5f + 0.5f, ny * 0.5f + 0.5f, nz * 0.5f + 0.5f);
                }
            return true;
        }
        if (name == "noise")
        {
            for (uint32_t y = 0; y < size; ++y)
                for (uint32_t x = 0; x < size; ++x)
                {
                    const float n = Fbm((x + 0.5f) * inv * 8.0f, (y + 0.5f) * inv * 8.0f, 8);
                    Put(out, x, y, n, n, n);
                }
            return true;
        }
        if (name == "regolith")
        {
            std::vector<float> height, albedo;
            RegolithFields(size, height, albedo);
            double mean = 0.0;
            for (float a : albedo) mean += a;
            const float albedoMean = static_cast<float>(mean / static_cast<double>(albedo.size()));
            auto h = [&](uint32_t x, uint32_t y) { return height[static_cast<size_t>(y % size) * size + x % size]; };
            const float scale = 0.5f * static_cast<float>(size);   // merkezi fark: (h₊ − h₋) / (2 / size)
            auto slope = [](float s) { return (128.0f + 127.0f * std::clamp(s / RegolithSlopeMax, -1.0f, 1.0f)) / 255.0f; };
            for (uint32_t y = 0; y < size; ++y)
                for (uint32_t x = 0; x < size; ++x)
                    Put(out, x, y, slope((h(x + 1, y) - h(x + size - 1, y)) * scale), slope((h(x, y + 1) - h(x, y + size - 1)) * scale),
                        0.5f + albedo[static_cast<size_t>(y) * size + x] - albedoMean);
            return true;
        }
        if (name == "flat-normal")
        {
            for (uint32_t y = 0; y < size; ++y)
                for (uint32_t x = 0; x < size; ++x) Put(out, x, y, 0.5f, 0.5f, 1.0f);
            return true;
        }
        out = Image{};
        return false;
    }
}
