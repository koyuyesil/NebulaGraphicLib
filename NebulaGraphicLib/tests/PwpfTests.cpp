// NebulaTests (pwpf): RCS darbe modülatörü (Engine/Vehicle/Pwpf.h). Doğrulama: ölü bölgede ateşleme yok, doğrusal bölgede
// darbe doluluk oranı ve en kısa darbe durgun hâl çözümüyle (T_on, T_off; Pwpf.h) karşılaştırılır.
#include "TestRegistry.h"
#include "Engine/Vehicle/Pwpf.h"

#include <cmath>
#include <cstdio>

namespace
{
    using namespace Nebula;
    int failures = 0;
    void Check(bool ok, const char* what, double measured, double limit)
    {
        std::printf("  %s: %s  (ölçülen %.4g, sınır %.4g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }

    // Sabit komutla 60 s koşturup ortalama çıkışı ve en kısa darbe süresini döndürür.
    double Average(double u, double dt, double* shortest = nullptr)
    {
        const Pwpf::Settings s;
        Pwpf::State st;
        double sum = 0.0, onTime = 0.0, minPulse = 1e9;
        const int n = int(60.0 / dt);
        for (int i = 0; i < n; ++i)
        {
            const int y = Pwpf::Step(s, st, u, dt);
            sum += y * dt;
            if (y != 0) onTime += dt;
            else if (onTime > 0.0) { if (onTime < minPulse) minPulse = onTime; onTime = 0.0; }
        }
        if (shortest) *shortest = minPulse;
        return sum / (n * dt);
    }

    int Run(int, char**)
    {
        failures = 0;
        const Pwpf::Settings s;
        const double dead = s.onThreshold / s.gain;
        Check(Average(0.9 * dead, 1e-3) == 0.0, "ölü bölgede (u < U_on/K) ateşleme yok", Average(0.9 * dead, 1e-3), 0.0);
        const double K = s.gain, tau = s.timeConstant, on = s.onThreshold, off = s.offThreshold;
        auto duty = [&](double u) {
            const double tOn = tau * std::log((on - K * (u - 1.0)) / (off - K * (u - 1.0)));
            const double tOff = tau * std::log((K * u - off) / (K * u - on));
            return tOn / (tOn + tOff);
        };
        for (double u : { 0.2, 0.5, 0.8 })
        {
            const double avg = Average(u, 1e-4);
            Check(std::fabs(avg - duty(u)) < 0.01, "doluluk oranı = T_on / (T_on + T_off)", avg, duty(u));
            Check(std::fabs(avg - u) < 0.1, "doluluk oranı komuta yakın", avg, u);
            const double neg = Average(-u, 1e-4);
            Check(std::fabs(neg + avg) < 1e-9, "simetri: u ve −u", neg, -avg);
        }
        double shortest = 0.0;
        Average(1.05 * dead, 1e-4, &shortest);
        const double expected = -tau * std::log(1.0 - (on - off) / K);
        Check(std::fabs(shortest - expected) < 0.15 * expected, "en kısa darbe −τ ln(1 − h/K)", shortest, expected);
        // Kare adımıyla (1/60 s) darbeler kareye yuvarlanır; ortalama yine komuta yakın.
        const double frame = Average(0.5, 1.0 / 60.0);
        Check(std::fabs(frame - 0.5) < 0.1, "kare adımında doluluk oranı komuta yakın", frame, 0.5);
        return failures == 0 ? 0 : 1;
    }
}

NEBULA_TEST(pwpf, "RCS darbe modülatörü (PWPF): ölü bölge, doluluk oranı, en kısa darbe", Run, false)
