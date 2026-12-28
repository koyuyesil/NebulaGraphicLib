// NebulaTests (imagery): kademeli Dünya görüntüsü (Engine/Assets/ImageryPyramid, Assets/Earth/Paftalar).
//   - Piramit açılır; en ince düzey z12. Teksel açısı → düzey seçimi (yakında ince, uzakta kaba).
//   - Jeosentrik → jeodezik enlem (WGS 84): LC-39B jeosentrik 28,4529° → jeodezik 28,6272° (tan φ = tan ψ (a/b)²).
//   - Örnekleme: açık okyanusta (yalnız taban düzeyleri) ve kıyı açığında (ortofoto saydam, kaba düzeye inilir) mavi
//     baskın; saha içinde karada mavi baskın değil.
//   - Bütün Dünya 500 m: saha dışındaki kıyılarda da z6 ayrıntısı var (kaba düzeyden belirgin farklı), gündüz ve gece.
//   - Blok sıkıştırma (BC7): gerçek paftada ortalama hata küçük, düz renk korunur, mip zinciri tam; imleçli örnekleme aynı sonucu verir.
#include "TestRegistry.h"
#include "Engine/Assets/ImageryPyramid.h"
#include "Engine/Assets/ImageLoader.h"
#include "Engine/Graphics/RenderCore/BlockCompression.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }
    constexpr double Pi = 3.14159265358979323846, Deg = Pi / 180.0;

    int Run(int, char**)
    {
        fails = 0;
        Nebula::ImageryPyramid p;
        std::string error;
        const bool open = p.Open("Assets/Earth/Paftalar", &error);
        Check(open, "pafta piramidi açılır", open ? 1.0 : 0.0, 1.0);
        if (!open) { std::printf("  %s\n", error.c_str()); return 1; }
        Check(p.MaxLevel() == 12, "en ince düzey z12", p.MaxLevel(), 12);
        // 1 m teksel → en ince; 0,0439° (8192 pikselli harita) → z3; 1° → z0.
        Check(p.LevelFor(1.0 / 6378137.0) == 12, "1 m teksel: z12", p.LevelFor(1.0 / 6378137.0), 12);
        Check(p.LevelFor(360.0 / 8192.0 * Deg) == 3, "8k harita tekseli: z3", p.LevelFor(360.0 / 8192.0 * Deg), 3);
        Check(p.LevelFor(1.0 * Deg) == 0, "1° teksel: z0", p.LevelFor(1.0 * Deg), 0);

        const double psi = std::atan(6356752.314245 * 6356752.314245 / (6378137.0 * 6378137.0) * std::tan(28.6272 * Deg));
        const double phi = p.GeodeticLatitude(psi) / Deg;
        Check(std::fabs(phi - 28.6272) < 1e-9, "jeosentrik → jeodezik (LC-39B)", phi, 28.6272);
        double sineError = 0.0;
        for (int d = -90; d <= 90; ++d)
            sineError = std::fmax(sineError, std::fabs(p.GeodeticLatitudeFromSine(std::sin(d * Deg)) - p.GeodeticLatitude(d * Deg)));
        Check(sineError < 1e-7, "jeodezik enlem sinüsten aynı (rad)", sineError, 0.0);
        const int coast = p.FinestAt(-80.62 * Deg, 28.63 * Deg), ocean = p.FinestAt(-30.0 * Deg, 0.0);
        Check(coast == 12, "LC-39B'de en ince pafta z12", coast, 12);
        Check(ocean < 6, "açık okyanusta ince pafta yok", ocean, 5);

        auto blue = [&](double latDeg, double lonDeg, double texelRad, float out[3]) {
            const bool ok = p.Sample(lonDeg * Deg, latDeg * Deg, texelRad, out);
            std::printf("  (%.4f, %.4f): %.3f %.3f %.3f\n", latDeg, lonDeg, out[0], out[1], out[2]);
            return ok && out[2] > out[0] + 0.02f;
        };
        float c[3];
        const double fine = 10.0 / 6378137.0;
        bool b = blue(0.0, -30.0, fine, c);
        Check(b, "Atlas okyanusu (taban düzeyi) mavi baskın", c[2] - c[0], 0.02);
        b = blue(28.62, -80.35, fine, c);
        Check(b, "LC-39B'nin ~26 km doğusu (kıyı açığı) mavi baskın", c[2] - c[0], 0.02);
        const bool land = p.Sample(-80.6620 * Deg, 28.5800 * Deg, fine, c);
        std::printf("  kara (28,58, −80,662): %.3f %.3f %.3f\n", c[0], c[1], c[2]);
        Check(land && !(c[2] > c[0] + 0.02f), "Merritt Adası iç kesimi mavi baskın değil", c[2] - c[0], 0.02);

        // Saha dışı 500 m ayrıntısı: 0,5° karede z6 ile z3 örneklerinin ortalama farkı.
        Nebula::ImageryPyramid night;
        const bool nightOpen = night.Open("Assets/Earth/Paftalar_gece", &error);
        Check(nightOpen && night.MaxLevel() == 6, "gece piramidi: en ince düzey z6", night.MaxLevel(), 6);
        const double t6 = Pi / (64.0 * 675.0), t3 = Pi / (8.0 * 512.0);
        struct Place { const char* name; double lat, lon; };
        for (const Place& place : { Place{ "İstanbul", 41.0, 29.0 }, Place{ "Nil deltası", 30.8, 31.0 }, Place{ "Tokyo", 35.6, 139.7 }, Place{ "Rio de Janeiro", -22.9, -43.3 } })
        {
            double day = 0.0, light = 0.0, cursorError = 0.0;
            Nebula::ImageryPyramid::Cursor cursor;
            for (int j = 0; j < 40; ++j)
                for (int i = 0; i < 40; ++i)
                {
                    const double lon = (place.lon + (i - 20) * 0.0125) * Deg, lat = (place.lat + (j - 20) * 0.0125) * Deg;
                    float a[3] = {}, k[3] = {}, q[3] = {};
                    p.Sample(lon, lat, t6, a);
                    p.Sample(lon, lat, t6, q, &cursor);
                    p.Sample(lon, lat, t3, k);
                    for (int n = 0; n < 3; ++n) { day += std::fabs(a[n] - k[n]) / 4800.0; cursorError += std::fabs(a[n] - q[n]); }
                    night.Sample(lon, lat, t6, a);
                    night.Sample(lon, lat, t3, k);
                    for (int n = 0; n < 3; ++n) light += std::fabs(a[n] - k[n]) / 4800.0;
                }
            std::printf("  %s\n", place.name);
            Check(day > 0.01, "gündüz 500 m ayrıntısı var", day, 0.01);
            Check(light > 0.01, "gece 500 m ayrıntısı var", light, 0.01);
            Check(cursorError == 0.0, "imleçli örnekleme aynı", cursorError, 0.0);
        }

        // BC7: Nil deltasının z6 paftası (alfa yatay geçiş).
        Nebula::Assets::Image image;
        const int tx = int((31.0 + 180.0) / 2.8125), ty = int((90.0 - 30.8) / 2.8125);
        const bool loaded = Nebula::Assets::LoadImageFile("Assets/Earth/Paftalar/6/" + std::to_string(tx) + "_" + std::to_string(ty) + ".jpg", image);
        Check(loaded && image.width == 675, "z6 paftası kaynak çözünürlüğünde", image.width, 675);
        if (loaded)
        {
            constexpr uint32_t N = 256;
            std::vector<uint8_t> px(N * N * 4);
            for (uint32_t y = 0; y < N; ++y)
                for (uint32_t x = 0; x < N; ++x)
                {
                    std::copy_n(&image.rgba[(size_t(y + 100) * image.width + x + 100) * 4], 3, &px[(size_t(y) * N + x) * 4]);
                    px[(size_t(y) * N + x) * 4 + 3] = uint8_t(x);
                }
            const std::vector<std::byte> bc = Nebula::CompressBC7(px.data(), N, N, true);
            size_t bytes = 0;
            for (uint32_t n = N; n; n /= 2) bytes += Nebula::BC7LevelBytes(n, n);
            Check(bc.size() == bytes, "BC7 mip zinciri boyu", double(bc.size()), double(bytes));
            double square = 0.0;
            for (uint32_t by = 0; by < N / 4; ++by)
                for (uint32_t bx = 0; bx < N / 4; ++bx)
                {
                    uint8_t out[64];
                    Nebula::DecodeBC7Block(reinterpret_cast<const uint8_t*>(bc.data()) + (size_t(by) * (N / 4) + bx) * 16, out);
                    for (int i = 0; i < 64; ++i)
                    {
                        const double d = double(out[i]) - px[(size_t(by * 4 + uint32_t(i / 16)) * N + bx * 4 + uint32_t(i / 4 % 4)) * 4 + uint32_t(i % 4)];
                        square += d * d;
                    }
                }
            const double rms = std::sqrt(square / (N * N * 4));
            Check(rms < 3.0, "BC7 karesel ortalama hata (0–255)", rms, 3.0);
        }
        uint8_t flat[64], back[64];
        for (int i = 0; i < 16; ++i) { flat[i * 4] = 11; flat[i * 4 + 1] = 24; flat[i * 4 + 2] = 53; flat[i * 4 + 3] = 0; }
        const std::vector<std::byte> one = Nebula::CompressBC7(flat, 4, 4, true);
        Nebula::DecodeBC7Block(reinterpret_cast<const uint8_t*>(one.data()), back);
        int flatError = 0;
        for (int i = 0; i < 64; ++i) flatError = std::max(flatError, std::abs(int(back[i]) - int(flat[i])));
        Check(flatError <= 1, "BC7 düz koyu mavi (en çok 1 basamak)", flatError, 1);

        std::printf("\nSonuç: %s (%d hata)\n", fails == 0 ? "TAMAM" : "BAŞARISIZ", fails);
        return fails == 0 ? 0 : 1;
    }
}

NEBULA_TEST(imagery, "Kademeli Dünya görüntüsü: düzey seçimi, jeodezik enlem, kıyı geçişi, bütün Dünya 500 m, BC7", Run, false)
