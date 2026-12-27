#include "CloudNoise.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <thread>

namespace Nebula::Pbr
{
    namespace
    {
        uint32_t Hash(uint32_t x, uint32_t y, uint32_t z, uint32_t seed)
        {
            uint32_t h = x * 0x8da6b343u ^ y * 0xd8163841u ^ z * 0xcb1ab31fu ^ seed * 0x9e3779b9u;
            h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
            return h;
        }
        float Unit(uint32_t h) { return float(h >> 8) / 16777216.0f; }
        int Wrap(int v, int n) { return ((v % n) + n) % n; }

        float Gradient(uint32_t h, float x, float y, float z)
        {
            h &= 15u;
            const float u = h < 8u ? x : y, v = h < 4u ? y : (h == 12u || h == 14u ? x : z);
            return ((h & 1u) ? -u : u) + ((h & 2u) ? -v : v);
        }

        // Dönemli Perlin gürültüsü (dönem: n hücre), yaklaşık [−1, 1].
        float Perlin(float x, float y, float z, int n, uint32_t seed)
        {
            const int xi = int(std::floor(x)), yi = int(std::floor(y)), zi = int(std::floor(z));
            const float fx = x - xi, fy = y - yi, fz = z - zi;
            const auto fade = [](float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); };
            const auto mix = [](float a, float b, float t) { return a + (b - a) * t; };
            const float u = fade(fx), v = fade(fy), w = fade(fz);
            const auto corner = [&](int i, int j, int k) {
                return Gradient(Hash(uint32_t(Wrap(xi + i, n)), uint32_t(Wrap(yi + j, n)), uint32_t(Wrap(zi + k, n)), seed), fx - i, fy - j, fz - k);
            };
            return mix(mix(mix(corner(0, 0, 0), corner(1, 0, 0), u), mix(corner(0, 1, 0), corner(1, 1, 0), u), v),
                mix(mix(corner(0, 0, 1), corner(1, 0, 1), u), mix(corner(0, 1, 1), corner(1, 1, 1), u), v), w);
        }

        // 1 − en yakın özellik noktasına uzaklık (hücre birimi).
        float Worley(float x, float y, float z, int n, uint32_t seed)
        {
            const int xi = int(std::floor(x)), yi = int(std::floor(y)), zi = int(std::floor(z));
            float best = 4.0f;
            for (int k = -1; k <= 1; ++k)
                for (int j = -1; j <= 1; ++j)
                    for (int i = -1; i <= 1; ++i)
                    {
                        const uint32_t h = Hash(uint32_t(Wrap(xi + i, n)), uint32_t(Wrap(yi + j, n)), uint32_t(Wrap(zi + k, n)), seed);
                        const float dx = float(xi + i) + Unit(h) - x, dy = float(yi + j) + Unit(h * 0x9e3779b1u + 7u) - y, dz = float(zi + k) + Unit(h * 0x85ebca77u + 13u) - z;
                        best = std::min(best, dx * dx + dy * dy + dz * dz);
                    }
            return 1.0f - std::min(std::sqrt(best), 1.0f);
        }
    }

    CloudNoiseVolume GenerateCloudNoise(int size)
    {
        CloudNoiseVolume out;
        out.size = size;
        const size_t slice = size_t(size) * size, count = slice * size;
        std::vector<float> shape(count);
        out.shape.resize(count);
        out.detail.resize(count);
        const auto work = [&](int z0, int z1) {
            for (int z = z0; z < z1; ++z)
                for (int y = 0; y < size; ++y)
                    for (int x = 0; x < size; ++x)
                    {
                        const float u = (x + 0.5f) / size, v = (y + 0.5f) / size, w = (z + 0.5f) / size;
                        float perlin = 0.0f, amplitude = 1.0f;
                        for (int n = 4, o = 0; o < 2; ++o, n *= 2, amplitude *= 0.5f) perlin += amplitude * Perlin(u * n, v * n, w * n, n, 11u + o);
                        const float cells = 0.75f * Worley(u * 5, v * 5, w * 5, 5, 21u) + 0.25f * Worley(u * 10, v * 10, w * 10, 10, 22u);
                        const size_t i = size_t(x) + size_t(size) * y + slice * z;
                        shape[i] = 0.45f * perlin + cells;
                        const float d = 0.625f * Worley(u * 8, v * 8, w * 8, 8, 31u) + 0.25f * Worley(u * 16, v * 16, w * 16, 16, 32u) + 0.125f * Worley(u * 32, v * 32, w * 32, 32, 33u);
                        out.detail[i] = uint8_t(std::clamp(d * 1.3f, 0.0f, 1.0f) * 255.0f + 0.5f);
                    }
        };
        const int threads = std::clamp(int(std::thread::hardware_concurrency()), 1, 16);
        std::vector<std::thread> pool;
        for (int t = 0; t < threads; ++t) pool.emplace_back(work, size * t / threads, size * (t + 1) / threads);
        for (std::thread& t : pool) t.join();

        // Histogram eşitleme (65 536 kutu).
        const auto [lo, hi] = std::minmax_element(shape.begin(), shape.end());
        const float base = *lo, scale = 65535.0f / std::max(*hi - *lo, 1e-6f);
        std::vector<uint32_t> histogram(65536, 0);
        for (float s : shape) ++histogram[size_t((s - base) * scale)];
        std::vector<uint8_t> rank(65536);
        uint64_t below = 0;
        for (size_t b = 0; b < histogram.size(); ++b)
        {
            rank[b] = uint8_t((double(below) + 0.5 * histogram[b]) / double(count) * 255.0 + 0.5);
            below += histogram[b];
        }
        for (size_t i = 0; i < count; ++i) out.shape[i] = rank[size_t((shape[i] - base) * scale)];
        return out;
    }

    std::vector<uint8_t> PackCloudNoiseAtlas(const CloudNoiseVolume& v, int columns, int& width, int& height)
    {
        const int n = v.size, tile = n + 2, rows = (n + columns - 1) / columns;
        width = columns * tile;
        height = rows * tile;
        std::vector<uint8_t> out(size_t(width) * height * 4, 0);
        const auto at = [&](int x, int y, int z) { return size_t(Wrap(x, n)) + size_t(n) * (size_t(Wrap(y, n)) + size_t(n) * Wrap(z, n)); };
        for (int z = 0; z < n; ++z)
            for (int y = 0; y < tile; ++y)
                for (int x = 0; x < tile; ++x)
                {
                    uint8_t* p = &out[(size_t((z / columns) * tile + y) * width + (z % columns) * tile + x) * 4];
                    const size_t a = at(x - 1, y - 1, z), b = at(x - 1, y - 1, z + 1);
                    p[0] = v.shape[a]; p[1] = v.shape[b]; p[2] = v.detail[a]; p[3] = v.detail[b];
                }
        return out;
    }
}
