// NebulaTests (capsule): kapsül çarpışması ve dönmeli darbe (Engine/Physics/CapsuleContact).
//   - En yakın noktalar (Ericson §5.1.9): çapraz, paralel ve uç-uç durumlar.
//   - Darbe: doğrusal ve açısal momentum korunur (temas noktasına göre), e = 1'de kinetik enerji korunur, e = 0'da
//     temas normalinde bağıl hız sıfırlanır; merkezden kaçık çarpma dönme verir.
#include "TestRegistry.h"
#include "Engine/Physics/CapsuleContact.h"
#include <cmath>
#include <cstdio>

namespace
{
    using namespace Nebula::CapsuleContact;
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }

    Body Rod(double mass, double length, const double x[3], const double v[3])
    {
        // Y ekseninde ince çubuk: I = m L² / 12 enine, eksende küçük.
        Body b;
        for (int k = 0; k < 3; ++k) { b.x[k] = x[k]; b.v[k] = v[k]; }
        b.invMass = 1.0 / mass;
        const double R[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
        const double I[3] = { mass * length * length / 12.0, 0.01 * mass, mass * length * length / 12.0 };
        WorldInverseInertia(R, I, b.invInertia);
        return b;
    }

    void Momentum(const Body& b, double mass, const double I[3], const double about[3], double p[3], double L[3])
    {
        const double r[3] = { b.x[0] - about[0], b.x[1] - about[1], b.x[2] - about[2] };
        for (int k = 0; k < 3; ++k) p[k] = mass * b.v[k];
        L[0] = r[1] * p[2] - r[2] * p[1] + I[0] * b.w[0];
        L[1] = r[2] * p[0] - r[0] * p[2] + I[1] * b.w[1];
        L[2] = r[0] * p[1] - r[1] * p[0] + I[2] * b.w[2];
    }

    int Run(int, char**)
    {
        fails = 0;
        std::printf("===== capsule: kapsül çarpışması ve dönmeli darbe\n");
        {
            double s, t, c1[3], c2[3];
            const double p1[3] = { -1, 0, 0 }, q1[3] = { 1, 0, 0 }, p2[3] = { 0, -1, 2 }, q2[3] = { 0, 1, 2 };
            const double d2 = ClosestSegments(p1, q1, p2, q2, s, t, c1, c2);
            Check(std::fabs(d2 - 4.0) < 1e-12 && std::fabs(s - 0.5) < 1e-12 && std::fabs(t - 0.5) < 1e-12, "çapraz parçalar: uzaklık² 4, orta noktalar", d2, 4);
            const double a2[3] = { 3, 0, 0 }, b2[3] = { 5, 0, 0 };
            const double e2 = ClosestSegments(p1, q1, a2, b2, s, t, c1, c2);
            Check(std::fabs(e2 - 4.0) < 1e-12 && s == 1.0 && t == 0.0, "aynı doğrudaki parçalar: uç-uç", e2, 4);
            const double a3[3] = { -0.5, 1, 0 }, b3[3] = { 0.5, 1, 0 };
            const double e3 = ClosestSegments(p1, q1, a3, b3, s, t, c1, c2);
            Check(std::fabs(e3 - 1.0) < 1e-12, "paralel parçalar: uzaklık² 1", e3, 1);
        }
        {
            // İki çubuk (kapsül) yan yana, b a'ya doğru ucundan (kaçık) çarpıyor.
            const double xa[3] = { 0, 0, 0 }, va[3] = { 0, 0, 0 }, xb[3] = { 1.9, 4.0, 0 }, vb[3] = { -3.0, 0, 0 };
            const double ma = 1000.0, mb = 300.0, La = 10.0, Lb = 4.0;
            const double Ia[3] = { ma * La * La / 12.0, 0.01 * ma, ma * La * La / 12.0 }, Ib[3] = { mb * Lb * Lb / 12.0, 0.01 * mb, mb * Lb * Lb / 12.0 };
            Capsule A{ { 0, -4, 0 }, { 0, 4, 0 }, 1.0 }, B{ { 1.9, 3, 0 }, { 1.9, 5, 0 }, 1.0 };
            const Contact c = Test(A, B);
            Check(c.hit && std::fabs(c.depth - 0.1) < 1e-9 && std::fabs(c.normal[0] - 1.0) < 1e-12, "kapsül teması: derinlik 0,1 m, normal +X", c.depth, 0.1);
            for (double e : { 1.0, 0.0 })
            {
                Body a = Rod(ma, La, xa, va), b = Rod(mb, Lb, xb, vb);
                double pa[3], La0[3], pb[3], Lb0[3];
                Momentum(a, ma, Ia, c.point, pa, La0);
                Momentum(b, mb, Ib, c.point, pb, Lb0);
                const double ke0 = 0.5 * mb * 9.0;
                const double j = ResolveImpulse(a, b, c, e, 0.0);
                double pa1[3], La1[3], pb1[3], Lb1[3];
                Momentum(a, ma, Ia, c.point, pa1, La1);
                Momentum(b, mb, Ib, c.point, pb1, Lb1);
                double dp = 0.0, dL = 0.0;
                for (int k = 0; k < 3; ++k)
                {
                    dp = std::fmax(dp, std::fabs(pa1[k] + pb1[k] - pa[k] - pb[k]));
                    dL = std::fmax(dL, std::fabs(La1[k] + Lb1[k] - La0[k] - Lb0[k]));
                }
                const double ke1 = 0.5 * ma * (a.v[0] * a.v[0] + a.v[1] * a.v[1]) + 0.5 * mb * (b.v[0] * b.v[0] + b.v[1] * b.v[1]) +
                    0.5 * (Ia[2] * a.w[2] * a.w[2] + Ib[2] * b.w[2] * b.w[2]);
                std::printf("  e = %.0f: darbe %.1f N·s, a: v %.3f m/s ω %.4f rad/s; b: v %.3f m/s ω %.4f rad/s\n", e, j, a.v[0], a.w[2], b.v[0], b.w[2]);
                Check(j > 0.0 && dp < 1e-9 && dL < 1e-9, e == 1.0 ? "e = 1: doğrusal ve açısal momentum korunur" : "e = 0: doğrusal ve açısal momentum korunur", std::fmax(dp, dL), 1e-9);
                Check(std::fabs(a.w[2]) > 1e-4, "kaçık çarpma çubuğu döndürür (rad/s)", std::fabs(a.w[2]), 1e-4);
                if (e == 1.0) Check(std::fabs(ke1 / ke0 - 1.0) < 1e-9, "e = 1: kinetik enerji korunur (oran)", ke1 / ke0, 1);
                else
                {
                    // Temas noktasında normal bağıl hız 0.
                    const double ra[3] = { c.point[0] - a.x[0], c.point[1] - a.x[1], 0 }, rb[3] = { c.point[0] - b.x[0], c.point[1] - b.x[1], 0 };
                    const double vna = a.v[0] - a.w[2] * ra[1], vnb = b.v[0] - b.w[2] * rb[1];
                    Check(std::fabs(vnb - vna) < 1e-9, "e = 0: temas normalinde bağıl hız 0 (m/s)", vnb - vna, 0);
                    Check(ke1 < ke0, "e = 0: enerji kaybolur", ke1 / ke0, 1);
                }
                double da[3], db[3];
                SeparationShift(a, b, c, 0.0, da, db);
                Check(std::fabs((db[0] - da[0]) - 0.1) < 1e-12 && std::fabs(ma * da[0] + mb * db[0]) < 1e-9, "sızma kütle oranında giderilir (m)", db[0] - da[0], 0.1);
            }
        }
        std::printf("\nSonuç: %s (%d hata)\n", fails == 0 ? "TAMAM" : "BAŞARISIZ", fails);
        return fails == 0 ? 0 : 1;
    }
}

NEBULA_TEST(capsule, "Kapsül çarpışması: en yakın noktalar, dönmeli darbe, momentum korunumu", Run, false)
