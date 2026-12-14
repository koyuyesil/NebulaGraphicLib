// Kaynak: NebulaTests (orbitpath). Oskülatör konik örnekleme ve iz sadeleştirme (OrbitPath, Trail)
#include "TestRegistry.h"
#include "Engine/Orbital/OrbitPath.h"
#include "Engine/Scene/Scene.h"
#include <cmath>
#include <cstdio>
#include <algorithm>

namespace
{
using namespace Nebula;
static int fails = 0;
static void Check(bool ok, const char* what, double measured, double expected)
{
    std::printf("  %s: %s  (ölçülen %.6g, beklenen %.6g)\n", ok ? "tamam" : "HATA", what, measured, expected);
    if (!ok) ++fails;
}
int Run(int, char**)
{
    const double mu = 4.9028e12, R = 1837.4e3;
    std::vector<OrbitPath::Point> pts;
    // [1] Daire
    {
        const double r[3] = { R, 0, 0 }, v[3] = { 0, 0, -std::sqrt(mu / R) };
        OrbitPath::SampleConic(mu, r, v, 256, 0.0, pts);
        double worst = 0;
        for (auto& p : pts) worst = std::max(worst, std::fabs(std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z) - R) / R);
        Check(worst < 1e-12 && pts.size() == 257, "daire: |r| = R (bağıl)", worst, 0);
        const auto& a = pts.front(); const auto& b = pts.back();
        Check(std::hypot(a.x - b.x, a.y - b.y, a.z - b.z) < 1e-6, "daire kapalı", std::hypot(a.x - b.x, a.y - b.y, a.z - b.z), 0);
    }
    // [2] Elips e = 0,5, eğik düzlem: yeriberi a(1−e), yeröte a(1+e), düzlemde
    {
        const double rp = R, e = 0.5, a = rp / (1 - e), vp = std::sqrt(mu * (1 + e) / rp);
        const double c = std::cos(0.7), s = std::sin(0.7);
        const double r[3] = { rp, 0, 0 }, v[3] = { 0, vp * s, vp * c };
        OrbitPath::SampleConic(mu, r, v, 512, 0.0, pts);
        double mn = 1e300, mx = 0, plane = 0;
        const double n[3] = { 0, -c, s };   // h yönü (r × v ∝ (0, −c, s))
        for (auto& p : pts)
        {
            const double l = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
            mn = std::min(mn, l); mx = std::max(mx, l);
            plane = std::max(plane, std::fabs(p.x * n[0] + p.y * n[1] + p.z * n[2]) / l);
        }
        Check(std::fabs(mn - a * (1 - e)) / a < 1e-12, "elips yeriberi", mn, a * (1 - e));
        Check(std::fabs(mx - a * (1 + e)) / a < 1e-12, "elips yeröte", mx, a * (1 + e));
        Check(plane < 1e-12, "elips düzlemde", plane, 0);
    }
    // [3] Hiperbol (v = 1,2 v_kaçış), etki alanında kesilir
    {
        const double vesc = std::sqrt(2 * mu / R), soi = 66.1e6;
        const double r[3] = { R, 0, 0 }, v[3] = { 0, 0, -1.2 * vesc };
        const bool ok = OrbitPath::SampleConic(mu, r, v, 256, soi, pts);
        double mx = 0;
        for (auto& p : pts) mx = std::max(mx, std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z));
        Check(ok && mx <= soi * (1 + 1e-9) && mx > 0.99 * soi, "hiperbol etki alanı sınırına kadar", mx, soi);
    }
    // [4] Düz düşüş: koni yok
    {
        const double r[3] = { R, 0, 0 }, v[3] = { -10, 0, 0 };
        Check(!OrbitPath::SampleConic(mu, r, v, 256, 0.0, pts), "radyal yörünge: çizgi yok", 0, 0);
    }
    // [5] İz: dönen çerçevede (Ay dönmesi ω) 100 km dairesel yörünge, 3 tur, ε = 5e-6 r
    {
        Scene scene;
        scene.CreateEntity("Ay");
        scene.CreateEntity("Araç");
        Entity& moon = scene.Entities()[0];
        moon.transform.position = Geometry::DVec3{ 0, -R, 0 };
        Entity& craft = scene.Entities()[1];
        craft.trail = TrailComponent{};
        craft.trail->maxPoints = 100000;
        craft.trail->minSpacing = 0.5f;
        craft.trail->curveTolerance = 5e-6f;
        craft.trail->reference = "Ay";
        const double rr = R + 100e3, n = std::sqrt(mu / (rr * rr * rr)), T = 2 * 3.14159265358979 / n;
        const double w = 2 * 3.14159265358979 / (27.321661 * 86400.0);
        const double dt = 1.0 / 60.0;
        std::vector<Geometry::DVec3> truth;
        const int steps = int(3 * T / dt);
        for (int i = 0; i <= steps; ++i)
        {
            const double t = i * dt;
            // eylemsiz: x–z düzleminde daire; çerçeve y ekseni etrafında ω ile döner → yerel = R_y(−ωt) r_i
            const double xi = rr * std::cos(n * t), zi = rr * std::sin(n * t);
            const double c = std::cos(-w * t), s = std::sin(-w * t);
            const Geometry::DVec3 local{ c * xi + s * zi, 0.0, -s * xi + c * zi };
            if (i % 30 == 0) truth.push_back(local);
            craft.transform.position = Geometry::DVec3{ local.x + moon.transform.position.x, local.y + moon.transform.position.y, local.z + moon.transform.position.z };
            UpdateTrails(scene);
        }
        const auto& pts2 = craft.trail->points;
        for (size_t k = 0; k < 4 && k < pts2.size(); ++k) std::printf("    nokta %zu: %.1f %.1f %.1f\n", k, pts2[k].x, pts2[k].y, pts2[k].z);
        std::printf("    doğru ilk: %.1f %.1f %.1f; ay %.1f\n", truth[0].x, truth[0].y, truth[0].z, scene.Entities()[0].transform.position.y);
        // gerçek yolun her örneğinin polyline'a uzaklığı ≤ ε (biraz pay: ε örnek noktalara göre tanımlı)
        double worst = 0;
        for (const auto& q : truth)
        {
            double best = 1e300;
            for (size_t k = 0; k + 1 < pts2.size(); ++k)
            {
                const auto& a = pts2[k]; const auto& b = pts2[k + 1];
                const double abx = b.x - a.x, aby = b.y - a.y, abz = b.z - a.z, apx = q.x - a.x, apy = q.y - a.y, apz = q.z - a.z;
                const double l2 = abx * abx + aby * aby + abz * abz;
                double u = l2 > 0 ? (apx * abx + apy * aby + apz * abz) / l2 : 0; u = std::clamp(u, 0.0, 1.0);
                const double d = std::sqrt((apx - u * abx) * (apx - u * abx) + (apy - u * aby) * (apy - u * aby) + (apz - u * abz) * (apz - u * abz));
                if (d < best) best = d;
            }
            if (best < 1e299) worst = std::max(worst, best);
        }
        const double eps = 5e-6 * rr;
        const double perOrbit = pts2.size() / 3.0;
        const double expected = 2 * 3.14159265358979 / std::sqrt(8 * 5e-6);   // sagitta rθ²/8 = ε
        Check(worst <= 1.05 * eps, "iz: gerçek yoldan sapma ≤ ε", worst, eps);
        Check(perOrbit > 0.7 * expected && perOrbit < 1.5 * expected, "iz: tur başına nokta ≈ 2π/√(8ε)", perOrbit, expected);
        // dönen çerçevede tur başına kayma ωT (rad): 3 tur sonra son nokta başlangıçtan ≈ ω·3T·r uzakta
        const auto& f = pts2.front(); const Geometry::DVec3 h = craft.trail->head;
        std::printf("    ilk (%.0f %.0f %.0f) baş (%.0f %.0f %.0f) son tutulan (%.0f %.0f %.0f) %zu nokta, atlanan %zu\n", f.x, f.y, f.z, h.x, h.y, h.z, pts2.back().x, pts2.back().y, pts2.back().z, pts2.size(), craft.trail->skipped.size());
        const double shift = std::hypot(h.x - f.x, h.y - f.y, h.z - f.z), shiftExpected = rr * w * 3 * T;
        Check(std::fabs(shift - shiftExpected) / shiftExpected < 0.02, "iz: dönen çerçevede 3 turda kayma r·ω·3T", shift, shiftExpected);
    }
    // [A] Uyarlamalı, yörüngeye sabitlenmiş örnekleme (AdaptiveConic): tek model, titremez
    {
        const double muE = 3.986004418e14, Re = 6378137.0, rc = Re + 420e3, vc = std::sqrt(muE / rc);
        // Aynı yörüngede iki farklı cisim konumu (θ = 0 ve θ = 37°), aynı kamera: köşeler aynı olmalı.
        const double th = 37.0 * 3.14159265358979 / 180.0;
        const double r1[3] = { rc, 0, 0 }, v1[3] = { 0, 0, -vc };
        const double r2[3] = { rc * std::cos(th), 0, -rc * std::sin(th) }, v2[3] = { -vc * std::sin(th), 0, -vc * std::cos(th) };
        const double cam[3] = { rc + 15.0, 3.0, -8.0 };   // aracın 18 m yakınında
        std::vector<OrbitPath::Point> a, b;
        OrbitPath::AdaptiveConic(muE, r1, v1, 256, 0.0, cam, 4e-4, a);
        OrbitPath::AdaptiveConic(muE, r2, v2, 256, 0.0, cam, 4e-4, b);
        double diff = a.size() == b.size() ? 0.0 : 1e9;
        for (size_t i = 0; i < a.size() && i < b.size(); ++i) diff = std::max(diff, std::hypot(a[i].x - b[i].x, a[i].y - b[i].y, a[i].z - b[i].z));
        std::printf("    %zu nokta\n", a.size());
        Check(diff < 1e-6, "cisim yörüngede ilerleyince köşeler yerinde (m)", diff, 0);
        // Kamera 1 m kayınca: eski köşelerin hepsi yeni çizgide de var (yalnız sıklık değişir).
        const double cam2[3] = { cam[0] + 1.0, cam[1], cam[2] };
        OrbitPath::AdaptiveConic(muE, r1, v1, 256, 0.0, cam2, 4e-4, b);
        size_t shared = 0, j = 0;
        for (const auto& p : a)
        {
            while (j < b.size() && std::hypot(b[j].x - p.x, b[j].y - p.y, b[j].z - p.z) > 1e-6 && j < b.size()) ++j;
            if (j < b.size()) { ++shared; } else j = 0;
        }
        Check(shared >= a.size() * 9 / 10, "kamera kayınca köşelerin çoğu ortak (oran)", double(shared) / a.size(), 0.9);
        // Sehim ölçütü: her parçanın orta noktası kirişten ≤ ε·d (konik üzerindeki gerçek orta nokta).
        double worst = 0.0;
        for (size_t i = 1; i < a.size(); ++i)
        {
            const double ta = std::atan2(-a[i - 1].z, a[i - 1].x), tb = std::atan2(-a[i].z, a[i].x);
            double dt = tb - ta;
            while (dt < -3.2) dt += 2 * 3.14159265358979;
            const double tm = ta + 0.5 * dt;
            const double m[3] = { rc * std::cos(tm), 0, -rc * std::sin(tm) };
            const double mid[3] = { 0.5 * (a[i - 1].x + a[i].x), 0.5 * (a[i - 1].y + a[i].y), 0.5 * (a[i - 1].z + a[i].z) };
            const double sag = std::hypot(m[0] - mid[0], m[1] - mid[1], m[2] - mid[2]);
            // kirişin kameraya en yakın uzaklığı
            const double sg[3] = { a[i].x - a[i - 1].x, a[i].y - a[i - 1].y, a[i].z - a[i - 1].z };
            const double cc[3] = { cam[0] - a[i - 1].x, cam[1] - a[i - 1].y, cam[2] - a[i - 1].z };
            const double sl = sg[0] * sg[0] + sg[1] * sg[1] + sg[2] * sg[2];
            const double u = std::clamp((cc[0] * sg[0] + cc[1] * sg[1] + cc[2] * sg[2]) / sl, 0.0, 1.0);
            const double d = std::hypot(cc[0] - u * sg[0], cc[1] - u * sg[1], cc[2] - u * sg[2]);
            worst = std::max(worst, sag / d);
        }
        Check(worst <= 4.4e-4, "sehim / kameraya uzaklık ≤ 4·10⁻⁴ (+%10)", worst, 4e-4);
        // Hiperbol etki alanında kesilir: uçlar tam sınırda.
        const double rh[3] = { rc, 0, 0 }, vh[3] = { 0, 0, -1.2 * std::sqrt(2 * muE / rc) };
        OrbitPath::AdaptiveConic(muE, rh, vh, 256, 9.25e8, cam, 4e-4, a);
        const double r0 = std::hypot(a.front().x, a.front().y, a.front().z), rN = std::hypot(a.back().x, a.back().y, a.back().z);
        Check(a.size() > 10 && std::fabs(r0 - 9.25e8) < 1.0 && std::fabs(rN - 9.25e8) < 1.0, "hiperbol uçları etki alanı sınırında (m)",
            std::max(std::fabs(r0 - 9.25e8), std::fabs(rN - 9.25e8)), 0);
    }
    std::printf("Sonuç: %s (%d hata)\n", fails ? "BAŞARISIZ" : "TAMAM", fails);
    return fails;
}
}

NEBULA_TEST(orbitpath, "Oskülatör konik örnekleme ve iz sadeleştirme (OrbitPath, Trail)", Run, false)
