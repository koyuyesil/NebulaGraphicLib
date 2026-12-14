// NebulaTests (orbittunnel): yörünge tüneli (Engine/Orbital/OrbitTunnel). Sapma ölçümü bilinen kaydırmaları geri bulur;
// kameraya uyarlanmış çizgi sehim sınırını tutar ve cismin içinden geçer; kesitler kamerayla kaymaz.
#include "TestRegistry.h"
#include "Engine/Orbital/OrbitTunnel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
    using namespace Nebula;
    int failures = 0;
    void Check(bool ok, const char* what, double measured = 0, double limit = 0)
    {
        std::printf("  %s: %s  (ölçülen %.3g, sınır %.3g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }
    double Len(const double a[3]) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

    int Run(int, char**)
    {
        failures = 0;
        const double mu = 4.9028e12, R = 1737400.0;
        std::printf("[1] Sapma: elipste (e = 0,3, eğik) bilinen kaydırmalar geri bulunur\n");
        OrbitTunnel::Tunnel t;
        {
            // Yerberi R + 100 km, e = 0,3; düzlem eğik (i ≈ 40°).
            const double rp = R + 100e3, e = 0.3, a = rp / (1.0 - e);
            const double vp = std::sqrt(mu * (2.0 / rp - 1.0 / a));
            const double ci = std::cos(0.7), si = std::sin(0.7);
            const double r[3] = { rp, 0.0, 0.0 }, v[3] = { 0.0, vp * ci, vp * si };
            Check(OrbitTunnel::Build(mu, r, v, 0.0, 30.0, t) && std::fabs(t.a - a) < 1e-6 * a && std::fabs(t.e - e) < 1e-9, "elips kuruldu", t.e, e);
            double worstUV = 0.0, worstE = 0.0;
            for (int i = 0; i < 64; ++i)
            {
                const double E = -3.0 + 6.0 * i / 63.0, du = -25.0 + 50.0 * ((i * 37) % 64) / 63.0, dv = -25.0 + 50.0 * ((i * 11) % 64) / 63.0;
                double p[3], tan[3], n[3], q[3];
                OrbitTunnel::Frame(t, E, p, tan, n);
                for (int k = 0; k < 3; ++k) q[k] = p[k] + du * n[k] + dv * t.W[k];
                const OrbitTunnel::Offset o = OrbitTunnel::Project(t, q);
                worstUV = std::max({ worstUV, std::fabs(o.u - du), std::fabs(o.v - dv) });
                worstE = std::max(worstE, std::fabs(std::remainder(o.E - E, 2.0 * 3.14159265358979323846)));
            }
            Check(worstUV < 1e-6, "u ve v (m)", worstUV, 1e-6);
            Check(worstE < 1e-9, "en yakın noktanın E'si (rad)", worstE, 1e-9);
        }
        std::printf("[2] Kameraya uyarlanmış çizgi: sehim / uzaklık ≤ ε, cismin konumundan başlar\n");
        {
            const double tol = 4e-4;
            double p0[3], tan[3], n[3];
            const double E0 = 1.1;
            OrbitTunnel::Frame(t, E0, p0, tan, n);
            const double camera[3] = { p0[0] + 12.0 * n[0] - 6.0 * tan[0], p0[1] + 12.0 * n[1] - 6.0 * tan[1], p0[2] + 12.0 * n[2] - 6.0 * tan[2] };
            std::vector<double> pts;
            OrbitTunnel::AdaptivePolyline(t, E0, camera, tol, pts);
            const double start[3] = { pts[0] - p0[0], pts[1] - p0[1], pts[2] - p0[2] };
            Check(Len(start) < 1e-6, "ilk nokta cismin konumu (m)", Len(start), 1e-6);
            // Her parçanın orta noktasında gerçek eğriye uzaklık (Project) / kameraya uzaklık.
            double worst = 0.0, nearStep = 1e30;
            for (size_t i = 3; i + 2 < pts.size(); i += 3)
            {
                const double m[3] = { 0.5 * (pts[i - 3] + pts[i]), 0.5 * (pts[i - 2] + pts[i + 1]), 0.5 * (pts[i - 1] + pts[i + 2]) };
                const OrbitTunnel::Offset o = OrbitTunnel::Project(t, m);
                const double rel[3] = { m[0] - camera[0], m[1] - camera[1], m[2] - camera[2] };
                worst = std::max(worst, o.distance / Len(rel));
                const double seg[3] = { pts[i] - pts[i - 3], pts[i + 1] - pts[i - 2], pts[i + 2] - pts[i - 1] };
                if (i == 3) nearStep = Len(seg);
            }
            std::printf("    %zu nokta, kameranın yanındaki adım %.2f m\n", pts.size() / 3, nearStep);
            Check(worst <= 1.05 * tol, "sehim / uzaklık", worst, tol);
            Check(pts.size() / 3 < 5000, "nokta sayısı makul (< 5000)", double(pts.size() / 3), 5000);
        }
        std::printf("[3] Tünel geometrisi: köşeler eksenden w√2, kesitler kamera kıpırdayınca yerinde\n");
        {
            OrbitTunnel::Settings s;
            double p0[3], tan[3], n[3];
            OrbitTunnel::Frame(t, 0.5, p0, tan, n);
            const double cam1[3] = { p0[0] + 5.0, p0[1], p0[2] };
            const double cam2[3] = { p0[0] + 5.3, p0[1] - 0.2, p0[2] + 0.1 };
            std::vector<double> beams1, marks1, beams2, marks2;
            OrbitTunnel::Geometry(t, s, cam1, beams1, marks1);
            OrbitTunnel::Geometry(t, s, cam2, beams2, marks2);
            double worst = 0.0;
            for (size_t i = 0; i + 2 < marks1.size(); i += 12)   // her L'nin köşe noktası
            {
                const double q[3] = { marks1[i], marks1[i + 1], marks1[i + 2] };
                const OrbitTunnel::Offset o = OrbitTunnel::Project(t, q);
                worst = std::max({ worst, std::fabs(std::fabs(o.u) - t.halfWidth), std::fabs(std::fabs(o.v) - t.halfWidth) });
            }
            std::printf("    %zu L işareti, %zu ışın parçası\n", marks1.size() / 12, beams1.size() / 6);
            Check(!marks1.empty() && worst < 1e-6, "L köşeleri (±w, ±w)'de (m)", worst, 1e-6);
            Check(marks1 == marks2, "kamera biraz kıpırdayınca kesitler aynı yerde");
            // Kameranın yanındaki kesit aralığı en sık aralık (minSection) mertebesinde.
            double nearest = 1e30;
            for (size_t i = 0; i + 2 < marks1.size(); i += 12)
            {
                const double d[3] = { marks1[i] - cam1[0], marks1[i + 1] - cam1[1], marks1[i + 2] - cam1[2] };
                nearest = std::min(nearest, Len(d));
            }
            Check(nearest < 2.0 * s.minSection, "kameraya en yakın kesit (m)", nearest, 2.0 * s.minSection);
        }
        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(orbittunnel, "Yörünge tüneli: sapma ölçümü, uyarlanır çizgi, kesitler", Run, false)
