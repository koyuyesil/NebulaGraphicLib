// Kaynak: NebulaTests (ephemeris). JPL DE440 kesiti ↔ JPL Horizons; düşük duyarlıklı formüllerin ölçülen hatası.
#include "TestRegistry.h"
#define NOMINMAX
#include <windows.h>
#include "Engine/Physics/CelestialFrame.h"
#include "Engine/Physics/Ephemeris.h"
#include "Engine/Physics/EphemerisKernel.h"
#include "Engine/Scene/SceneSerializer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace
{
    using namespace Nebula;
    using Body = Ephemeris::Body;
    int g_fail = 0;
    const char* const KernelPath = "Assets/Ephemerides/de440_1968_2040.neph";

    void Check(bool ok, const char* what, double got, double limit)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, got, limit);
        if (!ok) ++g_fail;
    }

    // JPL Horizons API 1.2, 22 Aralık 2026: yer merkezli geometrik konum (km), ICRF; zaman TDB Jülyen günü. Mars ve Jüpiter
    // sistem kütle merkezidir (hedef 4 ve 5). Horizons DE441 kullanır; Ay için DE440'tan
    // farkı 1968–72'de milimetre, 2020–37'de 2–3 m ölçüldü (iki çözümün Ay çekirdeği sürtünme modeli ayrıdır).
    struct Reference { Body body; double jdTdb; double km[3]; };
    const Reference References[] = {
            { Body::Moon, 2440000.5, { 3.590522352038171E+05, 1.681235463191681E+05, 7.902951584107152E+04 } },
            { Body::Moon, 2441658.75, { 5.722129075150487E+03, -3.665617286381335E+05, -1.703675433544834E+05 } },
            { Body::Moon, 2459169.5, { -1.529782770310535E+05, -3.022961262985509E+05, -1.217900829647941E+05 } },
            { Body::Moon, 2461132.5, { -3.858338066617213E+05, -6.003852669098664E+04, -4.689071727532970E+04 } },
            { Body::Moon, 2461137.25, { -1.457449212694137E+05, -3.303671066808862E+05, -1.828975964876503E+05 } },
            { Body::Moon, 2461397.0, { 1.340290944894742E+05, 2.930870304225690E+05, 1.605545315482775E+05 } },
            { Body::Moon, 2465000.5, { 3.417857077032271E+05, 1.809769228627828E+05, 4.257059729801829E+04 } },
            { Body::Sun, 2440000.5, { 6.801234601273094E+07, 1.242198152488732E+08, 5.386689621380971E+07 } },
            { Body::Sun, 2441658.75, { -3.659877142598125E+07, -1.309651235982127E+08, -5.679038776837718E+07 } },
            { Body::Sun, 2459169.5, { -8.737028513700177E+07, -1.095410800694801E+08, -4.748538816848791E+07 } },
            { Body::Sun, 2461132.5, { 1.462917792988771E+08, 2.828331638679378E+07, 1.225916222512291E+07 } },
            { Body::Sun, 2461137.25, { 1.434868156139726E+08, 3.919111170356755E+07, 1.698728035433921E+07 } },
            { Body::Sun, 2461397.0, { 6.898644194771162E+05, -1.350168435229057E+08, -5.852652316613039E+07 } },
            { Body::Sun, 2465000.5, { -1.126060834996122E+08, -8.868945665739316E+07, -3.844234636563282E+07 } },
            { Body::Venus, 2440000.5, { 1.438440972874755E+08, 1.962356138543814E+08, 8.145716921980029E+07 } },
            { Body::Venus, 2441658.75, { -1.439678514845819E+08, -1.395186479564571E+08, -5.383997903815807E+07 } },
            { Body::Venus, 2459169.5, { -1.867385195293177E+08, -7.474489809586889E+07, -2.554145599485289E+07 } },
            { Body::Venus, 2461132.5, { 1.974617873878716E+08, 1.161347148844313E+08, 4.855251187447330E+07 } },
            { Body::Venus, 2461137.25, { 1.815387245596030E+08, 1.321086819025802E+08, 5.639019278104791E+07 } },
            { Body::Venus, 2461397.0, { -6.248708284925847E+07, -5.728457938493402E+07, -1.955182844387891E+07 } },
            { Body::Venus, 2465000.5, { -1.942352715244908E+08, -2.700339934599398E+07, -5.519258919318333E+06 } },
            { Body::Mars, 2440000.5, { 1.220833065326339E+08, 3.278507380709223E+08, 1.457975247843240E+08 } },
            { Body::Mars, 2441658.75, { -2.523345126485126E+08, -2.293302495005432E+08, -9.605992562761322E+07 } },
            { Body::Mars, 2459169.5, { 7.828713455593853E+07, 1.965415862281595E+07, 7.303526660865881E+06 } },
            { Body::Mars, 2461132.5, { 3.408688732874262E+08, -3.292683922797437E+07, -2.106450102087332E+07 } },
            { Body::Mars, 2461137.25, { 3.415379030776968E+08, -1.262136819295375E+07, -1.211958434420862E+07 } },
            { Body::Mars, 2461397.0, { -1.372940642889832E+08, 4.802154168380675E+07, 2.915033024373337E+07 } },
            { Body::Mars, 2465000.5, { -3.420655597615061E+08, -1.624551999177647E+08, -6.609406330179174E+07 } },
            { Body::Jupiter, 2440000.5, { -6.841137006453545E+08, 3.891280608887179E+08, 1.857605256646093E+08 } },
            { Body::Jupiter, 2441658.75, { 1.965351832973527E+08, -8.076430204898136E+08, -3.525478728053452E+08 } },
            { Body::Jupiter, 2459169.5, { 3.255062709971292E+08, -6.974137246620543E+08, -3.095141265777100E+08 } },
            { Body::Jupiter, 2461132.5, { -2.031016377992440E+08, 6.708517591869121E+08, 2.961863365122683E+08 } },
            { Body::Jupiter, 2461137.25, { -2.107662606661188E+08, 6.797350896209041E+08, 3.001650097224575E+08 } },
            { Body::Jupiter, 2461397.0, { -5.891081357603307E+08, 3.534118976029499E+08, 1.651842310786743E+08 } },
            { Body::Jupiter, 2465000.5, { 5.569433861947523E+07, 5.938029535077126E+08, 2.499941314757949E+08 } },
    };

    double UtcOf(double jdTdb) { return jdTdb - EphemerisKernel::TdbMinusUtc(jdTdb) / 86400.0; }

    double Error(const Reference& r, double* angleArcsec = nullptr)
    {
        double p[3], d2 = 0.0, n2 = 0.0;
        Ephemeris::Centric(Body::Earth, r.body, UtcOf(r.jdTdb), p);
        for (int k = 0; k < 3; ++k) { d2 += std::pow(p[k] - r.km[k] * 1000.0, 2); n2 += std::pow(r.km[k] * 1000.0, 2); }
        if (angleArcsec) *angleArcsec = std::sqrt(d2 / n2) * 206264.806;
        return std::sqrt(d2);
    }

    int Run(int, char**)
    {
        SetConsoleOutputCP(CP_UTF8);
        std::printf("[1] Artık saniyeler: TDB − UTC\n");
        Check(std::fabs(EphemerisKernel::TdbMinusUtc(2441658.5) - 43.184) < 1e-9, "Apollo 17, Aralık 1972 (s)", EphemerisKernel::TdbMinusUtc(2441658.5), 43.184);
        Check(std::fabs(EphemerisKernel::TdbMinusUtc(2461132.5) - 69.184) < 1e-9, "Artemis II, Nisan 2026 (s)", EphemerisKernel::TdbMinusUtc(2461132.5), 69.184);

        std::printf("[2] DE440 kesiti ↔ Horizons\n");
        std::string error;
        const bool loaded = Ephemeris::Use(KernelPath, &error);
        Check(loaded, loaded ? "kesit yüklendi" : error.c_str(), loaded, 1);
        if (!loaded) return 1;
        double moon = 0.0, planets = 0.0;
        for (const Reference& r : References) (r.body == Body::Moon ? moon : planets) = std::max(r.body == Body::Moon ? moon : planets, Error(r));
        Check(moon < 1000.0, "Ay, en büyük fark (m)", moon, 1000.0);
        Check(moon < 5.0, "Ay: zaman yuvarlaması düzeyinde (m)", moon, 5.0);
        Check(planets < 1000.0, "Güneş, Venüs, Mars, Jüpiter, en büyük fark (m)", planets, 1000.0);

        std::printf("[3] Tutarlılık\n");
        double a[3], b[3], c[3], loop = 0.0;
        const double jd = 2461137.3;
        Ephemeris::Centric(Body::Earth, Body::Moon, jd, a);
        Ephemeris::Centric(Body::Moon, Body::Sun, jd, b);
        Ephemeris::Centric(Body::Sun, Body::Earth, jd, c);
        for (int k = 0; k < 3; ++k) loop = std::max(loop, std::fabs(a[k] + b[k] + c[k]));
        Check(loop < 1e-3, "Dünya→Ay→Güneş→Dünya kapanışı (m)", loop, 1e-3);
        // Kayıt sınırlarında süreklilik: Ay ~1 km/s, 1 s aralıklı örneklerin ikinci farkı ivme (≤ 0,01 m/s²) düzeyinde kalır.
        double jump = 0.0;
        for (int day = 0; day < 40; ++day)
        {
            const double edge = 2461000.5 + day - 69.184 / 86400.0;
            double p[3][3];
            for (int i = 0; i < 3; ++i) Ephemeris::Centric(Body::Earth, Body::Moon, edge + (i - 1) * 10.0 / 86400.0, p[i]);
            for (int k = 0; k < 3; ++k) jump = std::max(jump, std::fabs(p[0][k] - 2.0 * p[1][k] + p[2][k]));
        }
        Check(jump < 1.0, "gün sınırlarında ±10 s ikinci fark (m)", jump, 1.0);

        std::printf("[4] Düşük duyarlıklı formüllerin hatası (belgelenen: Ay ~0,3°)\n");
        Ephemeris::Use("");
        double worst = 0.0, worstKm = 0.0;
        for (const Reference& r : References)
        {
            double angle = 0.0;
            const double e = Error(r, &angle);
            if (r.body == Body::Moon) { worst = std::max(worst, angle / 3600.0); worstKm = std::max(worstKm, e / 1000.0); }
        }
        std::printf("    Ay: en çok %.0f km\n", worstKm);
        Check(worst < 1.0, "Ay (konum farkı / uzaklık, derece)", worst, 1.0);

        std::printf("[5] Sahne ayarı: kaydet, yükle, uygula; aralık dışı ve eksik dosya\n");
        {
            Scene s;
            s.environment.celestialFrame = true;
            s.environment.ephemeris = KernelPath;
            s.environment.oblateness = true;
            s.environment.gravityFrame = "Dünya";
            s.CreateEntity("Dünya");
            Scene t;
            const bool ok = SceneSerializer::FromText(t, SceneSerializer::ToText(s), &error);
            Check(ok && t.environment.ephemeris == KernelPath && t.environment.oblateness, "gidiş dönüş", ok, 1);
            CelestialFrame::Update(t, 2461137.5);
            Check(Ephemeris::ActiveKernel() != nullptr, "Update kesiti etkinleştirir", Ephemeris::ActiveKernel() != nullptr, 1);
            double far1[3], far2[3];
            Ephemeris::Centric(Body::Earth, Body::Moon, 2480000.5, far1);
            Ephemeris::Use("");
            Ephemeris::Centric(Body::Earth, Body::Moon, 2480000.5, far2);
            Check(far1[0] == far2[0] && far1[1] == far2[1] && far1[2] == far2[2], "aralık dışında formüller", far1[0] - far2[0], 0);
            Check(!Ephemeris::Use("yok.neph", &error) && !error.empty() && !Ephemeris::ActiveKernel(), "eksik dosya bildirilir", 1, 1);
            Ephemeris::Use("");
        }
        std::printf("\nSonuç: %s (%d hata)\n", g_fail == 0 ? "TAMAM" : "BAŞARISIZ", g_fail);
        return g_fail ? 1 : 0;
    }
}

NEBULA_TEST(ephemeris, "JPL DE440 kesiti ↔ Horizons, düşük duyarlıklı formüllerin hatası", Run, false)
