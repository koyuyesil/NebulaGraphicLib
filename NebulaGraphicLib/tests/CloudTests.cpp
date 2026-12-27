// NebulaTests (clouds): bulut gürültüsü (CloudNoise.h) ve bulut ayarı.
//   - Gürültü tabanı eşit olasılıklıdır: 1 − α eşiğinin üstünde kalan hacim payı α (örtü haritasının değeri korunur).
//   - Hacim dikişsiz döşenir, atlas payları komşu tekselle aynıdır, üretim belirlenimcidir.
//   - Ayar kaydedilip okunur; tanınmayan değer ince örtüye döner.
#include "TestRegistry.h"
#include "Engine/Graphics/Pbr/CloudNoise.h"
#include "Engine/Graphics/Pbr/PbrRenderer.h"
#include "Runtime/Project/GameProject.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }

    int Run(int, char**)
    {
        using namespace Nebula::Pbr;
        fails = 0;
        constexpr int N = 64;
        const CloudNoiseVolume v = GenerateCloudNoise(N), again = GenerateCloudNoise(N);
        Check(v.shape == again.shape && v.detail == again.detail, "üretim belirlenimci", 1, 1);
        double worst = 0.0;
        for (double cover : { 0.1, 0.3, 0.5, 0.8 })
        {
            const auto above = std::count_if(v.shape.begin(), v.shape.end(), [&](uint8_t s) { return s / 255.0 > 1.0 - cover; });
            worst = std::max(worst, std::fabs(double(above) / double(v.shape.size()) - cover));
        }
        Check(worst < 0.01, "eşik üstü hacim payı = örtü (en büyük sapma)", worst, 0.01);

        // Dikiş (x = N−1 → 0): komşu düzlemler arasındaki ortalama fark, içerideki en sert düzlem geçişini aşmaz. Dönemli olmayan bir
        // gürültüde karşı kenarlar ilişkisizdir ve fark birkaç kat büyür (yarım hacim uzaklığındaki düzlemlerin farkı).
        const auto step = [&](int a, int b) {
            double sum = 0.0;
            for (int z = 0; z < N; ++z)
                for (int y = 0; y < N; ++y)
                {
                    const size_t row = size_t(N) * (size_t(y) + size_t(N) * z);
                    sum += std::abs(int(v.shape[row + a]) - int(v.shape[row + b]));
                }
            return sum / (N * N);
        };
        double inside = 0.0;
        for (int x = 1; x < N; ++x) inside = std::max(inside, step(x - 1, x));
        const double seam = step(N - 1, 0), unrelated = step(0, N / 2);
        std::printf("  dikiş %.2f, içeride en çok %.2f, ilişkisiz düzlemler %.2f\n", seam, inside, unrelated);
        Check(seam <= 1.1 * inside && seam < 0.5 * unrelated, "döşeme dikişsiz (dikiş / içerideki en sert geçiş)", seam / inside, 1.1);

        int w = 0, h = 0;
        const std::vector<uint8_t> atlas = PackCloudNoiseAtlas(v, 8, w, h);
        Check(w == 8 * (N + 2) && h == 8 * (N + 2) && atlas.size() == size_t(w) * h * 4, "atlas boyu", w, 8 * (N + 2));
        const auto texel = [&](int x, int y, int c) { return int(atlas[(size_t(y) * w + x) * 4 + c]); };
        Check(texel(0, 5, 0) == texel(N, 5, 0) && texel(N + 1, 5, 0) == texel(1, 5, 0), "döşeme payı sarmalı", 1, 1);
        Check(texel(5, 5, 1) == texel(N + 2 + 5, 5, 0), "G kanalı sonraki dilim", texel(5, 5, 1), texel(N + 2 + 5, 5, 0));

        NebulaApp::PlayerSettings s;
        s.clouds = "volumetric";
        NebulaApp::PlayerSettings back;
        back.FromJson(s.ToJson());
        Check(back.clouds == "volumetric" && ParseCloudMode(back.clouds) == CloudMode::Volumetric, "bulut ayarı kaydedilip okunur", 1, 1);
        s.clouds = "bilinmeyen";
        back.FromJson(s.ToJson());
        Check(back.clouds == "shell" && ParseCloudMode("bilinmeyen") == CloudMode::Shell, "tanınmayan ayar ince örtü", 1, 1);
        std::printf("\nSonuç: %s (%d hata)\n", fails ? "BAŞARISIZ" : "TAMAM", fails);
        return fails ? 1 : 0;
    }
}

NEBULA_TEST(clouds, "Bulutlar: gürültü dağılımı, döşenme, atlas ve oyuncu ayarı", Run, false)
