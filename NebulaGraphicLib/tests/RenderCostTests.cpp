// NebulaTests (rendercost): çizim maliyetinin GPU istemeyen parçaları. Görüş hacmi elemesi görünen hiçbir küreyi elemez ve ekran dışını
// eler (kaba kuvvet karşılaştırması); çok nesneli yapay sahnede çizilen öğe sayısı toplamla değil görünenle ölçeklenir; GpuProfiler
// süreleri etiketlere doğru dağıtır, sıfırlamadan önceki kareleri saymaz. Haritaların gerçek GPU süresi: extras/tools/harita_basarim.py.
#include "TestRegistry.h"
#include "Engine/Graphics/Pbr/PbrRenderer.h"
#include "Engine/Graphics/RenderCore/GpuProfiler.h"

#include <cmath>
#include <cstdio>
#include <random>

namespace
{
    int failures = 0;
    void Check(bool ok, const char* what, double measured = 0, double limit = 0)
    {
        std::printf("  %s: %s  (ölçülen %.4g, sınır %.4g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }

    // Sahte GPU saati: i. damga i² ms (art arda aralıklar 1, 3, 5 …).
    class FakeClock final : public Nebula::GpuTimestampSource
    {
    public:
        bool valid = true;
        int open = 0;
        void BeginSlot(size_t) override { ++open; }
        void Stamp(size_t, size_t) override {}
        void EndSlot(size_t) override { --open; }
        bool Read(size_t, size_t count, std::vector<double>& ms) override
        {
            ms.resize(count);
            for (size_t i = 0; i < count; ++i) ms[i] = double(i * i);
            return valid;
        }
    };

    int Run(int, char**)
    {
        // Kamera orijinde, −z'ye bakar; fov 60°, en/boy 16:9, sütun ana görüş × izdüşüm.
        const double f = 1.0 / std::tan(0.5 * 60.0 * 3.14159265358979 / 180.0), aspect = 16.0 / 9.0, n = 0.1, z = 1000.0;
        float vp[16] = {};
        vp[0] = float(f / aspect); vp[5] = float(f); vp[10] = float((z + n) / (n - z)); vp[11] = -1.0f; vp[14] = float(2.0 * z * n / (n - z));
        std::mt19937 random(7);
        std::uniform_real_distribution<double> place(-1000.0, 1000.0), size(0.5, 40.0), unit(-1.0, 1.0);
        int visible = 0, lost = 0, drawn = 0;
        constexpr int Items = 5000;   // çok sayıda araç ve uydu
        for (int i = 0; i < Items; ++i)
        {
            const float c[3] = { float(place(random)), float(place(random)), float(place(random)) };
            const float r = float(size(random));
            bool inside = false;
            for (int s = 0; s < 400 && !inside; ++s)   // küre içi örnek noktalar
            {
                double d[3] = { unit(random), unit(random), unit(random) };
                if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > 1.0) continue;
                const double p[3] = { c[0] + r * d[0], c[1] + r * d[1], c[2] + r * d[2] };
                inside = p[2] < 0.0 && std::fabs(p[0]) * vp[0] <= -p[2] && std::fabs(p[1]) * vp[5] <= -p[2];
            }
            const bool culled = Nebula::Pbr::OutsideFrustumSides(vp, c, r);
            visible += inside;
            lost += inside && culled;
            drawn += !culled;
        }
        Check(lost == 0, "görünen küre elenmez", lost, 0);
        Check(visible > 200, "sınama kümesinde görünen küre var", visible, 200);
        Check(drawn <= visible * 1.3, "çizilen öğe sayısı görünenle ölçeklenir", drawn, visible * 1.3);
        const float around[3] = { 0, 0, 0 };
        Check(!Nebula::Pbr::OutsideFrustumSides(vp, around, 5.0f), "kamerayı saran küre elenmez");

        FakeClock clock;
        Nebula::GpuProfiler profiler;
        profiler.Mark("model", "a");
        profiler.EndFrame();
        Check(!profiler.Active() && profiler.Result().frames == 0, "kapalıyken ölçmez");
        profiler.SetSource(&clock);
        const auto frame = [&] {
            profiler.Mark("arazi", "Dünya"); profiler.Count(1, 100);
            profiler.Mark("arazi", "Dünya"); profiler.Count(1, 50);
            profiler.Mark("model", "ISS"); profiler.Count(1, 10);
            profiler.Mark("arazi", "Dünya"); profiler.Count(1, 1);
            profiler.EndFrame();
        };
        constexpr size_t Ring = Nebula::GpuProfiler::RingSize;
        for (size_t i = 0; i < Ring + 4; ++i) frame();
        const Nebula::GpuProfile& g = profiler.Result();
        Check(g.frames == 4 && clock.open == 0, "halka dolunca eski kareler okunur", double(g.frames), 4);
        // Damgalar 0, 1, 4, 9 → arazi 1 + 5, model 3.
        Check(g.entries.count("arazi/Dünya") && std::fabs(g.entries.at("arazi/Dünya").milliseconds - 4 * 6.0) < 1e-9, "bölünen etiketin süreleri toplanır");
        Check(g.entries.count("model/ISS") && std::fabs(g.entries.at("model/ISS").milliseconds - 4 * 3.0) < 1e-9, "etiket süresi sonraki damgaya dek");
        Check(g.entries.at("arazi/Dünya").draws == 12 && g.entries.at("arazi/Dünya").triangles == 4 * 151, "çizim ve üçgen sayısı");
        profiler.Reset();
        for (size_t i = 0; i < Ring; ++i) frame();
        Check(profiler.Result().frames == 0, "sıfırlamadan önce gönderilen kareler sayılmaz", double(profiler.Result().frames), 0);
        frame();
        Check(profiler.Result().frames == 1, "sıfırlamadan sonraki kare sayılır", double(profiler.Result().frames), 1);
        clock.valid = false;
        frame();
        Check(profiler.Result().frames == 1, "geçersiz ölçüm atılır", double(profiler.Result().frames), 1);
        profiler.SetSource(nullptr);
        return failures;
    }
}

NEBULA_TEST(rendercost, "görüş hacmi elemesi ve GPU süre ölçümünün dağıtımı", Run, false)
