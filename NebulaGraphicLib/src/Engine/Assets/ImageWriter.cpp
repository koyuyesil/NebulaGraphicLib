#include "ImageWriter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace Nebula
{
    namespace ImageWriter
    {
        namespace
        {
            // ---- deflate (RFC 1951), sabit Huffman kodları (§3.2.6) ----
            struct BitWriter
            {
                std::vector<uint8_t>& out;
                uint32_t buffer = 0;
                int count = 0;
                // Veri öğeleri en düşük anlamlı bitten başlar (§3.1.1).
                void Bits(uint32_t value, int n)
                {
                    buffer |= value << count;
                    count += n;
                    while (count >= 8) { out.push_back(static_cast<uint8_t>(buffer & 0xFFu)); buffer >>= 8; count -= 8; }
                }
                // Huffman kodları en anlamlı bitten başlar.
                void Code(uint32_t code, int n)
                {
                    uint32_t r = 0;
                    for (int i = 0; i < n; ++i) r |= ((code >> i) & 1u) << (n - 1 - i);
                    Bits(r, n);
                }
                void Flush() { if (count > 0) out.push_back(static_cast<uint8_t>(buffer & 0xFFu)); buffer = 0; count = 0; }
            };

            void Literal(BitWriter& w, int v)
            {
                if (v < 144) w.Code(0x30u + v, 8);
                else if (v < 256) w.Code(0x190u + (v - 144), 9);
                else if (v < 280) w.Code(static_cast<uint32_t>(v - 256), 7);
                else w.Code(0xC0u + (v - 280), 8);
            }

            constexpr int LengthBase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
            constexpr int LengthExtra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
            constexpr int DistBase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073,
                4097, 6145, 8193, 12289, 16385, 24577 };
            constexpr int DistExtra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

            void Match(BitWriter& w, int length, int distance)
            {
                int li = 28;
                while (LengthBase[li] > length) --li;
                Literal(w, 257 + li);
                if (LengthExtra[li]) w.Bits(static_cast<uint32_t>(length - LengthBase[li]), LengthExtra[li]);
                int di = 29;
                while (DistBase[di] > distance) --di;
                w.Code(static_cast<uint32_t>(di), 5);
                if (DistExtra[di]) w.Bits(static_cast<uint32_t>(distance - DistBase[di]), DistExtra[di]);
            }

            uint32_t Adler32(const uint8_t* d, size_t n)
            {
                uint32_t a = 1, b = 0;
                for (size_t i = 0; i < n; ++i) { a = (a + d[i]) % 65521u; b = (b + a) % 65521u; }
                return (b << 16) | a;
            }

            uint32_t Crc32(const uint8_t* d, size_t n, uint32_t crc = 0)
            {
                static uint32_t table[256];
                static bool ready = false;
                if (!ready)
                {
                    for (uint32_t i = 0; i < 256; ++i)
                    {
                        uint32_t c = i;
                        for (int k = 0; k < 8; ++k) c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                        table[i] = c;
                    }
                    ready = true;
                }
                crc = ~crc;
                for (size_t i = 0; i < n; ++i) crc = table[(crc ^ d[i]) & 0xFFu] ^ (crc >> 8);
                return ~crc;
            }

            void Put32(std::vector<uint8_t>& o, uint32_t v)
            {
                o.push_back(uint8_t(v >> 24)); o.push_back(uint8_t(v >> 16)); o.push_back(uint8_t(v >> 8)); o.push_back(uint8_t(v));
            }

            void Chunk(std::vector<uint8_t>& o, const char type[4], const std::vector<uint8_t>& data)
            {
                Put32(o, static_cast<uint32_t>(data.size()));
                const size_t start = o.size();
                o.insert(o.end(), type, type + 4);
                o.insert(o.end(), data.begin(), data.end());
                Put32(o, Crc32(o.data() + start, o.size() - start));
            }

            uint8_t Paeth(int a, int b, int c)
            {
                const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
                return static_cast<uint8_t>(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
            }

            bool WriteFile(const std::string& utf8Path, const std::vector<uint8_t>& bytes, std::string* error)
            {
                const std::filesystem::path p = std::filesystem::u8path(utf8Path);
                std::error_code ec;
                if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path(), ec);
                std::ofstream f(p, std::ios::binary);
                if (!f) { if (error) *error = "yazılamadı: " + utf8Path; return false; }
                f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                return static_cast<bool>(f);
            }
        }

        std::vector<uint8_t> ZlibCompress(const uint8_t* data, size_t size)
        {
            std::vector<uint8_t> out;
            out.push_back(0x78);   // CMF: deflate, 32 KiB pencere
            out.push_back(0x01);   // FLG: (0x7801 % 31 == 0), en hızlı düzey
            BitWriter w{ out };
            w.Bits(1, 1);          // BFINAL
            w.Bits(1, 2);          // BTYPE = 01 (sabit Huffman)
            constexpr int Window = 32768, HashSize = 1 << 15, MaxChain = 48, MaxLength = 258;
            std::vector<int> head(HashSize, -1), prev(Window, -1);
            auto hash = [&](size_t i) { return ((uint32_t(data[i]) << 10) ^ (uint32_t(data[i + 1]) << 5) ^ data[i + 2]) & (HashSize - 1); };
            size_t i = 0;
            while (i < size)
            {
                int bestLength = 0, bestDistance = 0;
                if (i + 3 <= size)
                {
                    const uint32_t h = hash(i);
                    int candidate = head[h];
                    const int limit = static_cast<int>(std::min<size_t>(MaxLength, size - i));
                    for (int chain = 0; candidate >= 0 && chain < MaxChain; ++chain)
                    {
                        const int distance = static_cast<int>(i) - candidate;
                        if (distance > Window - 1) break;
                        int length = 0;
                        while (length < limit && data[candidate + length] == data[i + length]) ++length;
                        if (length > bestLength) { bestLength = length; bestDistance = distance; if (length == limit) break; }
                        candidate = prev[candidate & (Window - 1)];
                    }
                }
                const size_t advance = bestLength >= 3 ? static_cast<size_t>(bestLength) : 1;
                if (bestLength >= 3) Match(w, bestLength, bestDistance);
                else Literal(w, data[i]);
                for (size_t k = 0; k < advance; ++k, ++i)
                {
                    if (i + 3 > size) continue;
                    const uint32_t h = hash(i);
                    prev[i & (Window - 1)] = head[h];
                    head[h] = static_cast<int>(i);
                }
            }
            Literal(w, 256);       // blok sonu
            w.Flush();
            Put32(out, Adler32(data, size));
            return out;
        }

        std::vector<uint8_t> EncodePng8(const uint8_t* pixels, uint32_t width, uint32_t height, int channels)
        {
            const size_t stride = size_t(width) * channels;
            // Süzgeçli satırlar: her satır, beş süzgeçten mutlak işaretli toplamı en küçük olanla (PNG §12.8).
            std::vector<uint8_t> filtered;
            filtered.reserve((stride + 1) * height);
            std::vector<uint8_t> candidate(stride), best(stride);
            for (uint32_t y = 0; y < height; ++y)
            {
                const uint8_t* row = pixels + y * stride;
                const uint8_t* up = y > 0 ? pixels + (y - 1) * stride : nullptr;
                long bestScore = -1;
                uint8_t bestType = 0;
                for (uint8_t type = 0; type < 5; ++type)
                {
                    long score = 0;
                    for (size_t x = 0; x < stride; ++x)
                    {
                        const int a = x >= size_t(channels) ? row[x - channels] : 0;
                        const int b = up ? up[x] : 0;
                        const int c = (up && x >= size_t(channels)) ? up[x - channels] : 0;
                        int predicted = 0;
                        switch (type)
                        {
                        case 1: predicted = a; break;
                        case 2: predicted = b; break;
                        case 3: predicted = (a + b) / 2; break;
                        case 4: predicted = Paeth(a, b, c); break;
                        default: break;
                        }
                        const uint8_t v = static_cast<uint8_t>(row[x] - predicted);
                        candidate[x] = v;
                        score += v < 128 ? v : 256 - v;
                    }
                    if (bestScore < 0 || score < bestScore) { bestScore = score; bestType = type; best.swap(candidate); }
                }
                filtered.push_back(bestType);
                filtered.insert(filtered.end(), best.begin(), best.end());
            }

            std::vector<uint8_t> png = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
            std::vector<uint8_t> ihdr;
            Put32(ihdr, width);
            Put32(ihdr, height);
            ihdr.push_back(8);                               // bit derinliği
            ihdr.push_back(channels == 4 ? 6 : 2);           // renk türü: RGBA / RGB
            ihdr.push_back(0); ihdr.push_back(0); ihdr.push_back(0);   // sıkıştırma, süzgeç, taramasız
            Chunk(png, "IHDR", ihdr);
            Chunk(png, "IDAT", ZlibCompress(filtered.data(), filtered.size()));
            Chunk(png, "IEND", {});
            return png;
        }

        bool WritePng8(const std::string& utf8Path, const uint8_t* pixels, uint32_t width, uint32_t height, int channels, std::string* error)
        {
            if (!pixels || width == 0 || height == 0 || (channels != 3 && channels != 4)) { if (error) *error = "geçersiz görüntü"; return false; }
            return WriteFile(utf8Path, EncodePng8(pixels, width, height, channels), error);
        }

        bool WritePng(const std::string& utf8Path, const std::vector<float>& rgba, uint32_t width, uint32_t height, bool alpha, std::string* error)
        {
            if (rgba.size() < size_t(width) * height * 4) { if (error) *error = "eksik piksel verisi"; return false; }
            const int channels = alpha ? 4 : 3;
            std::vector<uint8_t> bytes(size_t(width) * height * channels);
            for (size_t p = 0, n = size_t(width) * height; p < n; ++p)
                for (int c = 0; c < channels; ++c)
                    bytes[p * channels + c] = static_cast<uint8_t>(std::lround(std::clamp(rgba[p * 4 + c], 0.0f, 1.0f) * 255.0f));
            return WritePng8(utf8Path, bytes.data(), width, height, channels, error);
        }

        bool WritePfm(const std::string& utf8Path, const std::vector<float>& rgba, uint32_t width, uint32_t height, std::string* error)
        {
            if (rgba.size() < size_t(width) * height * 4) { if (error) *error = "eksik piksel verisi"; return false; }
            char header[64];
            const int n = std::snprintf(header, sizeof(header), "PF\n%u %u\n-1.0\n", width, height);
            std::vector<uint8_t> bytes(header, header + n);
            bytes.reserve(bytes.size() + size_t(width) * height * 12);
            for (uint32_t y = height; y-- > 0;)   // PFM: alttan üste
                for (uint32_t x = 0; x < width; ++x)
                {
                    const float* p = rgba.data() + (size_t(y) * width + x) * 4;
                    const uint8_t* b = reinterpret_cast<const uint8_t*>(p);
                    bytes.insert(bytes.end(), b, b + 12);
                }
            return WriteFile(utf8Path, bytes, error);
        }
    }
}
