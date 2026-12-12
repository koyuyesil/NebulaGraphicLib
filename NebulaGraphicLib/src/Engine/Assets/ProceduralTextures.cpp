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

    std::vector<std::string> ProceduralTextureNames()
    {
        return { "checker", "grid", "bricks", "bricks-height", "bricks-normal", "noise", "flat-normal" };
    }

    bool GenerateProceduralTexture(const std::string& name, Image& out, uint32_t size)
    {
        size = std::max(8u, size);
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
