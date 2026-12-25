#include "DisplayCanvas.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#pragma warning(disable : 4505 6001 6011 6262 6385 6386 28182 26451)
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace NebulaApp
{
    struct DisplayFont::Impl
    {
        std::vector<unsigned char> file;
        stbtt_fontinfo info{};
        bool ready = false;
    };

    DisplayFont::DisplayFont() : m_impl(std::make_unique<Impl>())
    {
        for (const char* path : { "C:\\Windows\\Fonts\\seguisb.ttf", "C:\\Windows\\Fonts\\segoeui.ttf" })
        {
            std::ifstream in(path, std::ios::binary);
            if (!in) continue;
            m_impl->file.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            if (m_impl->file.size() < 12) continue;
            const int offset = stbtt_GetFontOffsetForIndex(m_impl->file.data(), 0);
            if (offset >= 0 && stbtt_InitFont(&m_impl->info, m_impl->file.data(), offset)) { m_impl->ready = true; break; }
        }
    }
    DisplayFont::~DisplayFont() = default;
    bool DisplayFont::Ready() const { return m_impl->ready; }

    float DisplayFont::Ascent(int pixels) const
    {
        if (!m_impl->ready) return 0.0f;
        int ascent = 0, descent = 0, gap = 0;
        stbtt_GetFontVMetrics(&m_impl->info, &ascent, &descent, &gap);
        return static_cast<float>(ascent) * stbtt_ScaleForPixelHeight(&m_impl->info, static_cast<float>(pixels));
    }

    const DisplayFont::Glyph& DisplayFont::Get(uint32_t codepoint, int pixels)
    {
        const std::pair<uint32_t, int> key{ codepoint, pixels };
        if (const auto it = m_cache.find(key); it != m_cache.end()) return it->second;
        Glyph g;
        if (m_impl->ready && pixels > 0)
        {
            const float scale = stbtt_ScaleForPixelHeight(&m_impl->info, static_cast<float>(pixels));
            int advance = 0, bearing = 0;
            stbtt_GetCodepointHMetrics(&m_impl->info, static_cast<int>(codepoint), &advance, &bearing);
            g.advance = static_cast<float>(advance) * scale;
            unsigned char* bitmap = stbtt_GetCodepointBitmap(&m_impl->info, scale, scale, static_cast<int>(codepoint), &g.width, &g.height, &g.left, &g.top);
            if (bitmap)
            {
                g.coverage.assign(bitmap, bitmap + static_cast<size_t>(g.width) * static_cast<size_t>(g.height));
                stbtt_FreeBitmap(bitmap, nullptr);
            }
            else g.width = g.height = 0;
        }
        return m_cache.emplace(key, std::move(g)).first->second;
    }

    DisplayCanvas::DisplayCanvas(int width, int height, DisplayFont& font) : m_width(width), m_height(height), m_font(font)
    {
        if (width <= 0 || height <= 0 || width > 4096 || height > 4096) throw std::invalid_argument("DisplayCanvas: ölçü");
        m_pixels.assign(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u, 0);
    }

    void DisplayCanvas::Clear(DisplayColor c)
    {
        const uint8_t v[4] = { uint8_t(std::clamp(c.r, 0.0f, 1.0f) * 255.0f + 0.5f), uint8_t(std::clamp(c.g, 0.0f, 1.0f) * 255.0f + 0.5f),
            uint8_t(std::clamp(c.b, 0.0f, 1.0f) * 255.0f + 0.5f), 255 };
        for (size_t i = 0; i < m_pixels.size(); ++i) m_pixels[i] = v[i & 3u];
    }

    void DisplayCanvas::Blend(int x, int y, DisplayColor c, float coverage)
    {
        if (x < 0 || y < 0 || x >= m_width || y >= m_height) return;
        const float a = std::clamp(c.a * coverage, 0.0f, 1.0f);
        if (a <= 0.0f) return;
        uint8_t* p = &m_pixels[(static_cast<size_t>(y) * static_cast<size_t>(m_width) + static_cast<size_t>(x)) * 4u];
        const float src[3] = { c.r, c.g, c.b };
        for (int k = 0; k < 3; ++k)
            p[k] = static_cast<uint8_t>(std::clamp(p[k] * (1.0f - a) + src[k] * 255.0f * a + 0.5f, 0.0f, 255.0f));
    }

    template <class Distance> void DisplayCanvas::Shape(float x0, float y0, float x1, float y1, DisplayColor c, Distance&& distance)
    {
        // Sınırlar önce tuvale kırpılır: tamsayıya çevirme taşmaz (NaN kırpmada alt sınıra düşmez, erken çıkılır).
        if (!(x0 <= x1) || !(y0 <= y1)) return;
        const int ax = static_cast<int>(std::floor(std::clamp(x0 - 1.0f, 0.0f, float(m_width)))), bx = static_cast<int>(std::ceil(std::clamp(x1 + 1.0f, 0.0f, float(m_width))));
        const int ay = static_cast<int>(std::floor(std::clamp(y0 - 1.0f, 0.0f, float(m_height)))), by = static_cast<int>(std::ceil(std::clamp(y1 + 1.0f, 0.0f, float(m_height))));
        for (int y = ay; y < by; ++y)
            for (int x = ax; x < bx; ++x)
            {
                const float d = distance(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
                if (d < 0.5f) Blend(x, y, c, std::clamp(0.5f - d, 0.0f, 1.0f));
            }
    }

    namespace
    {
        // Yuvarlatılmış dikdörtgenin işaretli uzaklığı (Quilez, "2D distance functions").
        float RoundBox(float px, float py, float x0, float y0, float x1, float y1, float r)
        {
            const float hx = 0.5f * (x1 - x0), hy = 0.5f * (y1 - y0);
            r = std::min({ r, hx, hy });
            const float qx = std::fabs(px - 0.5f * (x0 + x1)) - hx + r, qy = std::fabs(py - 0.5f * (y0 + y1)) - hy + r;
            const float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
            return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
        }
    }

    void DisplayCanvas::Rect(float x0, float y0, float x1, float y1, DisplayColor c, float radius)
    {
        Shape(x0, y0, x1, y1, c, [&](float x, float y) { return RoundBox(x, y, x0, y0, x1, y1, radius); });
    }
    void DisplayCanvas::Frame(float x0, float y0, float x1, float y1, DisplayColor c, float t, float radius)
    {
        Shape(x0 - t, y0 - t, x1 + t, y1 + t, c, [&](float x, float y) { return std::fabs(RoundBox(x, y, x0, y0, x1, y1, radius)) - 0.5f * t; });
    }
    void DisplayCanvas::Line(float x0, float y0, float x1, float y1, DisplayColor c, float t)
    {
        const float dx = x1 - x0, dy = y1 - y0, l2 = std::max(dx * dx + dy * dy, 1e-6f);
        Shape(std::min(x0, x1) - t, std::min(y0, y1) - t, std::max(x0, x1) + t, std::max(y0, y1) + t, c, [&](float x, float y) {
            const float u = std::clamp(((x - x0) * dx + (y - y0) * dy) / l2, 0.0f, 1.0f), ex = x - x0 - u * dx, ey = y - y0 - u * dy;
            return std::sqrt(ex * ex + ey * ey) - 0.5f * t;
        });
    }
    void DisplayCanvas::Disc(float cx, float cy, float r, DisplayColor c)
    {
        Shape(cx - r, cy - r, cx + r, cy + r, c, [&](float x, float y) { return std::hypot(x - cx, y - cy) - r; });
    }
    void DisplayCanvas::Circle(float cx, float cy, float r, DisplayColor c, float t)
    {
        Shape(cx - r - t, cy - r - t, cx + r + t, cy + r + t, c, [&](float x, float y) { return std::fabs(std::hypot(x - cx, y - cy) - r) - 0.5f * t; });
    }
    void DisplayCanvas::Arc(float cx, float cy, float r, float from, float to, DisplayColor c, float t)
    {
        if (to <= from) return;
        Shape(cx - r - t, cy - r - t, cx + r + t, cy + r + t, c, [&](float x, float y) {
            float a = std::atan2(x - cx, cy - y) / 6.2831853f;   // yukarıdan saat yönünde, tur
            a -= std::floor(a - from);                            // a ∈ [from, from + 1)
            if (a > to) return 1.0f;
            return std::fabs(std::hypot(x - cx, y - cy) - r) - 0.5f * t;
        });
    }

    float DisplayCanvas::Text(float x, float y, int pixels, DisplayColor c, const std::string& s, float align)
    {
        if (!m_font.Ready()) return 0.0f;
        std::vector<uint32_t> cps;
        for (size_t i = 0; i < s.size();)
        {
            const unsigned char b = static_cast<unsigned char>(s[i]);
            const int n = b < 0x80 ? 1 : (b >> 5) == 6 ? 2 : (b >> 4) == 14 ? 3 : (b >> 3) == 30 ? 4 : 0;
            if (n == 0 || i + static_cast<size_t>(n) > s.size()) { ++i; continue; }   // bozuk UTF-8 baytı atlanır
            uint32_t cp = n == 1 ? b : b & (0x7Fu >> n);
            for (int k = 1; k < n; ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + static_cast<size_t>(k)]) & 0x3Fu);
            cps.push_back(cp);
            i += static_cast<size_t>(n);
        }
        float width = 0.0f;
        for (uint32_t cp : cps) width += m_font.Get(cp, pixels).advance;
        float pen = x - align * width;
        const float base = y + m_font.Ascent(pixels);
        for (uint32_t cp : cps)
        {
            const DisplayFont::Glyph& g = m_font.Get(cp, pixels);
            const int gx = static_cast<int>(std::lround(pen)) + g.left, gy = static_cast<int>(std::lround(base)) + g.top;
            for (int j = 0; j < g.height; ++j)
                for (int i = 0; i < g.width; ++i)
                    Blend(gx + i, gy + j, c, g.coverage[static_cast<size_t>(j) * static_cast<size_t>(g.width) + static_cast<size_t>(i)] / 255.0f);
            pen += g.advance;
        }
        return width;
    }
}
