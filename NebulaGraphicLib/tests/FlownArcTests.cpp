// Kaynak: NebulaTests (flown). Artemis II'nin gerçek uçuş yolu ↔ motorun kuvvet modeli, itkisiz yaylarda.
//   Veri: NASA/JPL NAIF, JSC "best estimated trajectory" rev. F (Assets/Ephemerides/ArtemisII/README.md): yer merkezli J2000,
//   30 s aralıklı konum. Uçuş verisi yalnız burada kullanılır; oyunda rota fizikten gelir.
//   Yöntem: yayın başındaki konum ve ondan türetilen hız (sekizinci derece merkezi fark; Fornberg 1988, Math. Comp. 51, 699)
//   yayılır, sonraki kayıtlarla karşılaştırılır. Hiçbir değer uçuşa uydurulmaz. Modelde olmayanlar: Güneş ışınımı basıncı,
//   tutum iticileri ve gaz atımları.
//   NebulaTests flown --scan: her saat başından 6 saatlik sapma (manevraların yerini bulmak için).
#include "TestRegistry.h"
#define NOMINMAX
#include <windows.h>
#include "Engine/Orbital/NBodyPropagator.h"
#include "Engine/Physics/Ephemeris.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace
{
    using namespace Nebula;
    using Body = Ephemeris::Body;
    int g_fail = 0;
    constexpr double Step = 30.0;
    // İlk kayıt: 2026-04-02T01:58:21.397 UTC
    constexpr double EpochJd = 2461132.5 + (1.0 * 3600.0 + 58.0 * 60.0 + 21.397) / 86400.0;

    void Check(bool ok, const char* what, double got, double limit)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, got, limit);
        if (!ok) ++g_fail;
    }

    struct Sample { int segment; double t, r[3]; };

    std::vector<Sample> Load()
    {
        std::vector<Sample> out;
        std::ifstream in("Assets/Ephemerides/ArtemisII/artemis-ii-as-flown.csv");
        std::string line;
        std::getline(in, line);
        while (std::getline(in, line))
        {
            Sample s{};
            const char* p = line.c_str();
            char* end = nullptr;
            s.segment = static_cast<int>(std::strtol(p, &end, 10));
            double* fields[] = { &s.t, &s.r[0], &s.r[1], &s.r[2] };
            bool ok = true;
            for (double* f : fields)
            {
                if (*end != ',') { ok = false; break; }
                *f = std::strtod(end + 1, &end);
            }
            if (ok) out.push_back(s);
        }
        return out;
    }

    // t'ye en yakın, iki yanında 4'er eşit aralıklı kayıt olan dizin; yoksa −1.
    int IndexAt(const std::vector<Sample>& s, double t)
    {
        for (size_t i = 4; i + 4 < s.size(); ++i)
        {
            if (s[i].t < t) continue;
            if (std::fabs(s[i + 4].t - s[i - 4].t - 8.0 * Step) < 1e-3) return static_cast<int>(i);
        }
        return -1;
    }

    Orbital::CartesianState StateAt(const std::vector<Sample>& s, int i)
    {
        Orbital::CartesianState out;
        const double c[4] = { 4.0 / 5.0, -1.0 / 5.0, 4.0 / 105.0, -1.0 / 280.0 };
        for (int k = 0; k < 3; ++k)
        {
            out.r[k] = s[static_cast<size_t>(i)].r[k];
            for (int j = 1; j <= 4; ++j) out.v[k] += c[j - 1] * (s[static_cast<size_t>(i + j)].r[k] - s[static_cast<size_t>(i - j)].r[k]) / Step;
        }
        return out;
    }

    // Yayın sonunda konum sapması (m); < 0: veri yok.
    double Deviation(const std::vector<Sample>& s, const Orbital::NBodyPropagator& p, double hoursFrom, double hours, double* speed = nullptr)
    {
        const int i = IndexAt(s, hoursFrom * 3600.0), j = IndexAt(s, (hoursFrom + hours) * 3600.0);
        if (i < 0 || j < 0 || j <= i) return -1.0;
        const Sample& a = s[static_cast<size_t>(i)];
        const Sample& b = s[static_cast<size_t>(j)];
        Orbital::CartesianState x = StateAt(s, i);
        if (!p.PropagateSeconds(EpochJd + a.t / 86400.0, x, b.t - a.t)) return -1.0;
        double d2 = 0.0, v2 = 0.0;
        const Orbital::CartesianState e = StateAt(s, j);
        for (int k = 0; k < 3; ++k) { d2 += (x.r[k] - b.r[k]) * (x.r[k] - b.r[k]); v2 += (x.v[k] - e.v[k]) * (x.v[k] - e.v[k]); }
        if (speed) *speed = std::sqrt(v2);
        return std::sqrt(d2);
    }

    int Run(int argc, char** argv)
    {
        SetConsoleOutputCP(CP_UTF8);
        const std::vector<Sample> flown = Load();
        Check(flown.size() > 25000, "uçuş kaydı okundu (satır)", static_cast<double>(flown.size()), 25000);
        std::string error;
        if (flown.empty() || !Ephemeris::Use("Assets/Ephemerides/de440_1968_2040.neph", &error)) { std::printf("  HATA: %s\n", error.c_str()); return 1; }
        Orbital::NBodyPropagator full(Body::Earth, { Body::Moon, Body::Sun, Body::Venus, Body::Mars, Body::Jupiter });
        full.SetOblateness(true);
        if (argc >= 3 && std::string(argv[2]) == "--scan")
        {
            for (double h = 0.0; h < 214.0; h += 1.0)
            {
                double dv = 0.0;
                const double d = Deviation(flown, full, h, 1.0, &dv), d6 = Deviation(flown, full, h, 6.0);
                // Kalan ivme: 1 saatlik yayda hız farkı / süre; J2000 eksenlerinde, ayrıca Güneş ve Dünya yönündeki bileşen.
                double acc[3] = { 0, 0, 0 }, sun = 0.0, radial = 0.0;
                const int i = IndexAt(flown, h * 3600.0), j = IndexAt(flown, (h + 1.0) * 3600.0);
                if (i >= 0 && j > i)
                {
                    const Sample& a = flown[static_cast<size_t>(i)];
                    const double T = flown[static_cast<size_t>(j)].t - a.t;
                    Orbital::CartesianState x = StateAt(flown, i);
                    full.PropagateSeconds(EpochJd + a.t / 86400.0, x, T);
                    const Orbital::CartesianState e = StateAt(flown, j);
                    double toSun[3], sl = 0.0, rl = 0.0;
                    Ephemeris::Centric(Body::Earth, Body::Sun, EpochJd + a.t / 86400.0, toSun);
                    for (int k = 0; k < 3; ++k) { acc[k] = (e.v[k] - x.v[k]) / T; sl += toSun[k] * toSun[k]; rl += a.r[k] * a.r[k]; }
                    for (int k = 0; k < 3; ++k) { sun += acc[k] * toSun[k] / std::sqrt(sl); radial += acc[k] * a.r[k] / std::sqrt(rl); }
                }
                std::printf("%5.0f sa  1 sa %12.1f m %9.4f m/s   6 sa %12.1f m   ivme %8.2f %8.2f %8.2f  Güneş'e %8.2f  radyal %8.2f nm/s²\n", h, d, dv, d6,
                    acc[0] * 1e9, acc[1] * 1e9, acc[2] * 1e9, sun * 1e9, radial * 1e9);
            }
            return 0;
        }
        // Modelde olmayan ivme: 1 saatlik yaylarda ≤ 5 µm/s² ölçüldü (~26 t araçta ~0,1 N). Yönü eylemsiz uzayda saatlerce
        // sabit kalıp aniden değişir; kütleçekim hatası konumla yumuşak değişirdi. Bu yüzden araç kaynaklı itme (gaz atımı,
        // tutum iticileri) sayılır. Sınır bu ivmenin yapabileceği en büyük sapmadır: ½ a T².
        constexpr double Unmodelled = 5e-6;
        Orbital::NBodyPropagator plain(Body::Earth, { Body::Moon, Body::Sun });
        struct Arc { const char* name; double from, hours; };
        const Arc arcs[] = { { "gidiş, 24 saat", 24, 24 }, { "gidiş, 24 saat (2)", 40, 24 }, { "Ay'a yaklaşma, 18 saat", 99, 18 },
            { "Ay geçişi içinde, 43 saat", 98, 43 }, { "Ay'dan ayrılış, 22 saat", 119, 22 }, { "dönüş, 24 saat", 144, 24 },
            { "dönüş, 24 saat (2)", 160, 24 }, { "girişe yaklaşma, 13 saat", 194, 13 } };
        std::printf("[1] Uçulan yoldan sapma (yayın sonunda)\n");
        double flybyFull = 0.0, flybyPlain = 0.0;
        for (const Arc& arc : arcs)
        {
            const double a = Deviation(flown, full, arc.from, arc.hours);
            Ephemeris::Use("");
            const double b = Deviation(flown, plain, arc.from, arc.hours);
            Ephemeris::Use("Assets/Ephemerides/de440_1968_2040.neph");
            const double T = arc.hours * 3600.0, limit = 0.5 * Unmodelled * T * T;
            std::printf("    %s: DE440 + J2 %.1f km, düşük duyarlıklı formüller %.1f km\n", arc.name, a / 1000.0, b / 1000.0);
            Check(a >= 0.0 && a < limit, arc.name, a, limit);
            if (arc.from == 119) { flybyFull = a; flybyPlain = b; }
        }
        Check(flybyPlain > 50.0 * flybyFull, "Ay yakınında DE440'ın kazancı (kat)", flybyPlain / flybyFull, 50.0);
        Ephemeris::Use("");
        return g_fail ? 1 : 0;
    }
}

NEBULA_TEST(flown, "Artemis II gerçek uçuş yolu ↔ kuvvet modeli, itkisiz yaylar", Run, false)
