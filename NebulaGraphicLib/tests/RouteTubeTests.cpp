// NebulaTests (routetube): rota tüneli çerçeveleri ve sapma ölçümü (Engine/Orbital/RouteTube.h).
// Doğrulama: dönmesi en az çerçevenin (RMF) Frenet çerçevesine göre dönme açısı θ(s) = −∫τ ds'dir (Bishop 1975; Wang ve ark.
// 2008 §2). Helis r(t) = (a cos t, a sin t, b t) için burulma τ = b/(a² + b²) sabit, yay s = t√(a² + b²): θ = −τ s.
#include "TestRegistry.h"
#include "Engine/Orbital/RouteTube.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
    using Nebula::Math::DVec3;
    namespace RT = Nebula::RouteTube;

    int failures = 0;
    void Check(bool ok, const char* what, double measured, double limit)
    {
        std::printf("  %s: %s  (ölçülen %.3g, sınır %.3g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }
    double Dot(const DVec3& a, const DVec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

    int Run(int, char**)
    {
        failures = 0;
        std::printf("[1] Doğru: çerçeve dönmez, sapma kesin\n");
        {
            std::vector<DVec3> line;
            for (int i = 0; i <= 10; ++i) line.push_back({ 100.0 * i, 0.0, 0.0 });
            const auto f = RT::Frames(line, { 0, 1, 0 });
            double worst = 0.0;
            for (const RT::Frame& fr : f) worst = std::max(worst, std::fabs(1.0 - fr.normal.y));
            Check(f.size() == 11 && worst < 1e-15, "normal sabit (+Y)", worst, 1e-15);
            const RT::Offset o = RT::Project(f, { 450.0, 3.0, -2.0 });
            Check(std::fabs(o.u - 3.0) < 1e-12 && std::fabs(o.v + 2.0) < 1e-12 && std::fabs(o.along - 450.0) < 1e-9, "u = 3, v = −2, yol 450 m",
                std::fabs(o.u - 3.0) + std::fabs(o.v + 2.0), 1e-12);
            Check(RT::Inside(o, 3.0) && !RT::Inside(o, 2.5), "kare kesit: |u|, |v| ≤ w", 0, 0);
            Check(RT::Project(f, { -5.0, 0.0, 0.0 }).beyondEnd && RT::Project(f, { 1005.0, 0.0, 0.0 }).beyondEnd, "uçların ötesi işaretlenir", 0, 0);
        }
        std::printf("[2] Düzlemsel çember: düzlem normali başlangıç normaliyse sabit kalır\n");
        {
            std::vector<DVec3> c;
            const double R = 1737400.0;   // Ay yarıçapı ölçeğinde (yörünge yolu)
            for (int i = 0; i <= 400; ++i) { const double t = 2.0 * 3.14159265358979323846 * i / 400; c.push_back({ R * std::cos(t), 0.0, R * std::sin(t) }); }
            const auto f = RT::Frames(c, { 0, 1, 0 });
            double worst = 0.0;
            for (const RT::Frame& fr : f) worst = std::max(worst, std::fabs(1.0 - fr.normal.y));
            Check(worst < 1e-12, "normal düzlem dışı kalır", worst, 1e-12);
            // Yarıçap yönünde 120 m dışarıda bir nokta: sapma v'de (binormal = teğet × normal, düzlem içinde).
            const double t = 1.0;
            const DVec3 p{ (R + 120.0) * std::cos(t), 40.0, (R + 120.0) * std::sin(t) };
            const RT::Offset o = RT::Project(f, p);
            // Kiriş hatası: segment ortasında R(1 − cos(Δ/2)) ≈ R Δ²/8.
            const double dt = 2.0 * 3.14159265358979323846 / 400, sagitta = R * dt * dt / 8.0;
            Check(std::fabs(o.u - 40.0) < 1e-6 && std::fabs(std::fabs(o.v) - 120.0) < sagitta + 1e-6, "radyal 120 m, düzlem dışı 40 m (kiriş payı)",
                std::fabs(std::fabs(o.v) - 120.0), sagitta);
        }
        std::printf("[3] Helis: RMF, Frenet çerçevesine göre −τ s döner (çift yansıma, O(h⁴))\n");
        {
            const double a = 1.0, b = 0.5, T = 2.0;
            const int N = 2000;
            std::vector<DVec3> h;
            for (int i = 0; i <= N; ++i) { const double t = T * i / N; h.push_back({ a * std::cos(t), a * std::sin(t), b * t }); }
            const DVec3 frenet0{ -1.0, 0.0, 0.0 };   // N(0) = (−cos 0, −sin 0, 0)
            const auto f = RT::Frames(h, frenet0);
            const DVec3 frenetEnd{ -std::cos(T), -std::sin(T), 0.0 };
            const double angle = std::acos(std::min(1.0, Dot(f.back().normal, frenetEnd)));
            const double tau = b / (a * a + b * b), s = T * std::sqrt(a * a + b * b);
            Check(std::fabs(angle - tau * s) < 1e-6, "|θ| = τ s", std::fabs(angle - tau * s), 1e-6);
            Check(std::fabs(f.back().arcLength - s) < 1e-6 * s, "yay uzunluğu", std::fabs(f.back().arcLength - s), 1e-6 * s);
        }
        std::printf("[4] Köşe işaretleri\n");
        {
            std::vector<DVec3> line = { { 0, 0, 0 }, { 0, 0, 1000 } };
            const auto f = RT::Frames(line, { 1, 0, 0 });
            std::vector<DVec3> seg;
            RT::CornerMarks(f, 10.0, 100.0, 0.25, seg);
            Check(seg.size() == 11 * 4 * 4, "11 kesit × 4 köşe × 2 kol", double(seg.size()), 11 * 16);
            double worst = 0.0;
            for (size_t i = 0; i < seg.size(); i += 4) worst = std::max(worst, std::fabs(std::max(std::fabs(seg[i].x), std::fabs(seg[i].y)) - 10.0));
            Check(worst < 1e-12, "köşeler ±w'de", worst, 1e-12);
        }
        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(routetube, "Rota tüneli: dönmesi en az çerçeveler, sapma ve köşe işaretleri", Run, false)
