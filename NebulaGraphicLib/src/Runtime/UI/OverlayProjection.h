#pragma once

// Harita göstergelerinin ortak izdüşümü (yörünge çizgisi, rota öngörüsü): çift duyarlıkla kameraya göreli perspektif, yakın düzlemde ve
// ekranda kırpma (Liang–Barsky; Foley ve ark., "Computer Graphics: Principles and Practice" §3.12.4, §6.5.3), küre arkasında kalan
// parçanın bulunması (doğru parçası–küre kesişimi; Ericson, "Real-Time Collision Detection" §5.3.2).

#include "imgui.h"

#include "../../Engine/Scene/Scene.h"
#include "../Rendering/ViewerRendering.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace NebulaApp
{
    class OverlayProjection
    {
    public:
        static constexpr float HiddenLineAlpha = 0.3f;   // gizli çizgi oranı (SceneView ile aynı)
        static constexpr double Near = 1.0;              // m

        OverlayProjection(ImVec2 origin, ImVec2 size, const FrameContext& frame, const Nebula::Scene& scene) : m_origin(origin), m_size(size)
        {
            eye[0] = frame.origin.x; eye[1] = frame.origin.y; eye[2] = frame.origin.z;
            tanY = std::tan(0.5 * frame.fovYRadians);
            tanX = tanY * frame.aspect;
            for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) V[r * 3 + c] = frame.view.At(r, c);
            for (const Nebula::Entity& e : scene.Entities())
                if (e.active && e.marker && e.marker->bodyRadius > 0.0)
                    m_spheres.push_back({ { e.transform.position.x, e.transform.position.y, e.transform.position.z }, e.marker->bodyRadius });
        }

        void ToCamera(const double w[3], double c[3]) const
        {
            const double d[3] = { w[0] - eye[0], w[1] - eye[1], w[2] - eye[2] };
            for (int r = 0; r < 3; ++r) c[r] = V[r * 3] * d[0] + V[r * 3 + 1] * d[1] + V[r * 3 + 2] * d[2];
        }
        void ToNdc(const double c[3], double n[2]) const { n[0] = c[0] / (-c[2]) / tanX; n[1] = c[1] / (-c[2]) / tanY; }
        ImVec2 NdcToScreen(const double n[2]) const
        {
            return ImVec2(m_origin.x + float(0.5 + 0.5 * n[0]) * m_size.x, m_origin.y + float(0.5 - 0.5 * n[1]) * m_size.y);
        }
        // Noktanın ekran yeri; kameranın arkasındaysa ya da onScreenOnly iken ekran dışındaysa false.
        bool Point(const double w[3], ImVec2& out, bool onScreenOnly = false) const
        {
            double c[3], n[2];
            ToCamera(w, c);
            if (c[2] >= -Near) return false;
            ToNdc(c, n);
            if (onScreenOnly && (std::fabs(n[0]) > 1.0 || std::fabs(n[1]) > 1.0)) return false;
            out = NdcToScreen(n);
            return true;
        }
        // Doğru parçasının ekranda görünen kısmı.
        bool Segment(const double wa[3], const double wb[3], ImVec2& sa, ImVec2& sb) const
        {
            double a[3], b[3];
            ToCamera(wa, a);
            ToCamera(wb, b);
            const bool aFront = a[2] < -Near, bFront = b[2] < -Near;
            if (!aFront && !bFront) return false;
            if (aFront != bFront)   // yakın düzlemde kırpma (z = −Near)
            {
                double* back = aFront ? b : a;
                const double* front = aFront ? a : b;
                const double t = (-Near - front[2]) / (back[2] - front[2]);
                for (int k = 0; k < 3; ++k) back[k] = front[k] + t * (back[k] - front[k]);
            }
            double na[2], nb[2];
            ToNdc(a, na);
            ToNdc(b, nb);
            double t0 = 0.0, t1 = 1.0;
            const double dx = nb[0] - na[0], dy = nb[1] - na[1], lim = 1.05;   // biraz genişletilmiş ekran
            const double pp[4] = { -dx, dx, -dy, dy }, qq[4] = { na[0] + lim, lim - na[0], na[1] + lim, lim - na[1] };
            for (int k = 0; k < 4; ++k)
            {
                if (pp[k] == 0.0) { if (qq[k] < 0.0) return false; continue; }
                const double r = qq[k] / pp[k];
                if (pp[k] < 0.0) t0 = std::max(t0, r); else t1 = std::min(t1, r);
                if (t0 > t1) return false;
            }
            const double ca[2] = { na[0] + t0 * dx, na[1] + t0 * dy }, cb[2] = { na[0] + t1 * dx, na[1] + t1 * dy };
            sa = NdcToScreen(ca);
            sb = NdcToScreen(cb);
            return true;
        }
        // Çizgi inceltme payı: ekran ortasında çeyrek piksellik açı. Görüş açısı daralınca ya da pencere büyüyünce çizgi de incelir.
        double Tolerance() const { return 0.25 * 2.0 * tanY / std::max(double(m_size.y), 1.0); }
        // Doğru parçasını bir gök cisminin kenarında böler (ikiye bölmeyle): f(a, b, ua, ub, gizli); u ∈ [0, 1] parçadaki oran.
        template <class F> void SplitHidden(const double a[3], const double b[3], const F& f) const
        {
            const auto at = [&](double u, double p[3]) { for (int k = 0; k < 3; ++k) p[k] = a[k] + u * (b[k] - a[k]); };
            const bool ha = Occluded(a);
            double m[3];
            if (ha == Occluded(b)) { at(0.5, m); f(a, b, 0.0, 1.0, Occluded(m)); return; }
            double lo = 0.0, hi = 1.0;
            for (int i = 0; i < 16; ++i)
            {
                const double u = 0.5 * (lo + hi);
                at(u, m);
                (Occluded(m) == ha ? lo : hi) = u;
            }
            at(hi, m);
            f(a, m, 0.0, hi, ha);
            f(m, b, hi, 1.0, !ha);
        }
        // Gözden p'ye giden doğru parçası bir gök cismini kesiyor mu (p cismin arkasında)?
        bool Occluded(const double p[3]) const
        {
            const double d[3] = { p[0] - eye[0], p[1] - eye[1], p[2] - eye[2] };
            const double L = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (!(L > 0.0)) return false;
            const double u[3] = { d[0] / L, d[1] / L, d[2] / L };
            for (const Sphere& s : m_spheres)
            {
                const double m[3] = { s.c[0] - eye[0], s.c[1] - eye[1], s.c[2] - eye[2] };
                const double tc = m[0] * u[0] + m[1] * u[1] + m[2] * u[2];
                const double m2 = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
                if (m2 <= s.r * s.r) continue;                // göz kürenin içinde (yüzeyde araç): örtme sayılmaz
                if (tc <= 0.0) continue;                      // küre gözün arkasında
                const double h2 = m2 - tc * tc;               // merkezin doğruya uzaklığının karesi
                if (h2 >= s.r * s.r) continue;
                if (tc - std::sqrt(s.r * s.r - h2) < L) return true;   // ilk kesişim p'den önce
            }
            return false;
        }

        double eye[3] = {}, V[9] = {}, tanX = 1.0, tanY = 1.0;   // V: görüş matrisinin dönme kısmı (satır r, sütun c)

    private:
        struct Sphere { double c[3]; double r; };
        ImVec2 m_origin, m_size;
        std::vector<Sphere> m_spheres;
    };
}
