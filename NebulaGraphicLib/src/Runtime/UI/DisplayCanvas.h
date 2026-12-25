#pragma once

// Sahne içindeki ekranlar (kokpit göstergeleri) için küçük yazılım çizicisi: RGBA8 görüntüye kenarı yumuşatılmış dikdörtgen, çizgi,
// çember, yay ve metin. Görüntü doku olarak ekran yüzeyinin yayılım haritasına konur (malzemede "display:<sayfa>").
//
//  - Kenar yumuşatma: işaretli uzaklıktan örtme oranı, α = clamp(½ − d, 0, 1) (piksel; Real-Time Rendering 4. bs. §15.5, işaretli
//    uzaklık alanıyla yumuşatma). Karıştırma sRGB değerlerde "over" (arayüz kuralı).
//  - Metin: TrueType dış çizgisi stb_truetype ile taranır (Segoe UI Semibold; yoksa Segoe UI). Font yoksa metin çizilmez.

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace NebulaApp
{
    struct DisplayColor { float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f; };

    class DisplayFont
    {
    public:
        struct Glyph { int width = 0, height = 0, left = 0, top = 0; float advance = 0.0f; std::vector<uint8_t> coverage; };
        DisplayFont();
        ~DisplayFont();
        DisplayFont(const DisplayFont&) = delete;
        DisplayFont& operator=(const DisplayFont&) = delete;
        bool Ready() const;
        const Glyph& Get(uint32_t codepoint, int pixels);
        float Ascent(int pixels) const;

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
        std::map<std::pair<uint32_t, int>, Glyph> m_cache;
    };

    class DisplayCanvas
    {
    public:
        DisplayCanvas(int width, int height, DisplayFont& font);
        int Width() const { return m_width; }
        int Height() const { return m_height; }
        const std::vector<uint8_t>& Pixels() const { return m_pixels; }

        void Clear(DisplayColor c);
        void Rect(float x0, float y0, float x1, float y1, DisplayColor c, float radius = 0.0f);
        void Frame(float x0, float y0, float x1, float y1, DisplayColor c, float thickness = 1.5f, float radius = 0.0f);
        void Line(float x0, float y0, float x1, float y1, DisplayColor c, float thickness = 1.5f);
        void Disc(float x, float y, float radius, DisplayColor c);
        void Circle(float x, float y, float radius, DisplayColor c, float thickness = 1.5f);
        // Yay: açı saat yönünde, 0 yukarı (tur).
        void Arc(float x, float y, float radius, float from, float to, DisplayColor c, float thickness);
        // align: 0 sol, 0,5 orta, 1 sağ. y: yazının üst kenarı. Çizilen genişliği döndürür.
        float Text(float x, float y, int pixels, DisplayColor c, const std::string& utf8, float align = 0.0f);

    private:
        void Blend(int x, int y, DisplayColor c, float coverage);
        template <class Distance> void Shape(float x0, float y0, float x1, float y1, DisplayColor c, Distance&& distance);
        int m_width, m_height;
        std::vector<uint8_t> m_pixels;
        DisplayFont& m_font;
    };
}
