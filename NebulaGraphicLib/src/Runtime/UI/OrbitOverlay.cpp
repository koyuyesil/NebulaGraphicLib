#include "OrbitOverlay.h"

#include "../../Engine/Orbital/OrbitPath.h"
#include "../../Engine/Physics/CelestialFrame.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace NebulaApp
{
    namespace
    {
        constexpr float HiddenLineAlpha = 0.3f;   // sahnedeki gizli çizgi oranıyla aynı (SceneView)

        struct Sphere { double c[3]; double r; };

        ImU32 Color(const float c[4], float alpha)
        {
            auto b = [](float v) { return int(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
            return IM_COL32(b(c[0]), b(c[1]), b(c[2]), b(alpha));
        }

        // Gözden p'ye giden doğru parçası küreyi kesiyor mu (p kürenin arkasında)? Ericson §5.3.2.
        bool Occluded(const double eye[3], const double p[3], const std::vector<Sphere>& spheres)
        {
            const double d[3] = { p[0] - eye[0], p[1] - eye[1], p[2] - eye[2] };
            const double L = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (!(L > 0.0)) return false;
            const double u[3] = { d[0] / L, d[1] / L, d[2] / L };
            for (const Sphere& s : spheres)
            {
                const double m[3] = { s.c[0] - eye[0], s.c[1] - eye[1], s.c[2] - eye[2] };
                const double tc = m[0] * u[0] + m[1] * u[1] + m[2] * u[2];
                const double m2 = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
                if (m2 <= s.r * s.r) continue;                // göz kürenin içinde (yüzeyde araç): örtme sayılmaz
                if (tc <= 0.0) continue;                      // küre gözün arkasında
                const double h2 = m2 - tc * tc;               // merkezin doğruya uzaklığının karesi
                if (h2 >= s.r * s.r) continue;
                const double tIn = tc - std::sqrt(s.r * s.r - h2);   // ilk kesişim
                if (tIn < L) return true;
            }
            return false;
        }
    }

    void DrawOrbitOverlay(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        const Nebula::OrbitSelection::TargetQuery& query, double simulationTime, float dpi)
    {
        namespace OS = Nebula::OrbitSelection;
        namespace CF = Nebula::CelestialFrame;
        if (frame.orthographic || size.x < 2.0f || size.y < 2.0f) return;
        const std::vector<const Nebula::Entity*> targets = OS::Targets(scene, query);
        if (targets.empty()) return;

        const double eye[3] = { frame.origin.x, frame.origin.y, frame.origin.z };
        const double tanY = std::tan(0.5 * frame.fovYRadians), tanX = tanY * frame.aspect;
        double V[9];   // görüş matrisinin dönme kısmı (satır r, sütun c)
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) V[r * 3 + c] = frame.view.At(r, c);
        std::vector<Sphere> spheres;
        for (const Nebula::Entity& e : scene.Entities())
            if (e.active && e.marker && e.marker->bodyRadius > 0.0)
                spheres.push_back({ { e.transform.position.x, e.transform.position.y, e.transform.position.z }, e.marker->bodyRadius });

        const double jd = CF::JulianDate(scene.environment, simulationTime);
        const float thickness = 1.6f * dpi;
        list->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
        std::vector<Nebula::OrbitPath::Point> conic;
        for (const Nebula::Entity* target : targets)
        {
            if (!target->active) continue;
            OS::Orbit orbit;
            if (!OS::Compute(scene, *target, jd, orbit)) continue;
            const double P[3] = { orbit.primaryPosition.x, orbit.primaryPosition.y, orbit.primaryPosition.z };
            const double cameraRel[3] = { eye[0] - P[0], eye[1] - P[1], eye[2] - P[2] };
            const int segments = target->orbitLine ? std::max(target->orbitLine->segments, 8) : 256;
            conic.clear();
            if (!Nebula::OrbitPath::AdaptiveConic(orbit.gm, orbit.r, orbit.v, segments, orbit.maxRadius, cameraRel, 4e-4, conic)) continue;
            float color[4];
            OS::LineColor(*target, orbit.kind, color);
            // Çizgi HUD üstünde de seçilebilsin: göstergede biraz daha belirgin (sahnedeki 0,55 yerine en az 0,8).
            const float alpha = std::max(color[3], 0.8f);
            const ImU32 visible = Color(color, alpha), hidden = Color(color, alpha * HiddenLineAlpha);

            // Kamera uzayı (göz orijinde, −Z ileri); yakın düzlem z = −zn.
            const double zn = 1.0;
            auto toCamera = [&](const Nebula::OrbitPath::Point& q, double c[3]) {
                const double d[3] = { P[0] + q.x - eye[0], P[1] + q.y - eye[1], P[2] + q.z - eye[2] };
                for (int r = 0; r < 3; ++r) c[r] = V[r * 3] * d[0] + V[r * 3 + 1] * d[1] + V[r * 3 + 2] * d[2];
            };
            auto toNdc = [&](const double c[3], double n[2]) { n[0] = c[0] / (-c[2]) / tanX; n[1] = c[1] / (-c[2]) / tanY; };
            auto toScreen = [&](const double n[2]) {
                return ImVec2(origin.x + float(0.5 + 0.5 * n[0]) * size.x, origin.y + float(0.5 - 0.5 * n[1]) * size.y);
            };
            for (size_t i = 1; i < conic.size(); ++i)
            {
                double a[3], b[3];
                toCamera(conic[i - 1], a);
                toCamera(conic[i], b);
                const bool aFront = a[2] < -zn, bFront = b[2] < -zn;
                if (!aFront && !bFront) continue;
                // Yakın düzlemde kırpma (doğrusal ara değer, z = −zn).
                if (aFront != bFront)
                {
                    double* back = aFront ? b : a;
                    const double* front = aFront ? a : b;
                    const double t = (-zn - front[2]) / (back[2] - front[2]);
                    for (int k = 0; k < 3; ++k) back[k] = front[k] + t * (back[k] - front[k]);
                }
                // Ekran kırpması (Liang–Barsky; Foley ve ark. §3.12.4), biraz genişletilmiş NDC karesinde, çift duyarlıkla.
                double na[2], nb[2];
                toNdc(a, na);
                toNdc(b, nb);
                double t0 = 0.0, t1 = 1.0;
                const double dx = nb[0] - na[0], dy = nb[1] - na[1], lim = 1.05;
                const double pp[4] = { -dx, dx, -dy, dy }, qq[4] = { na[0] + lim, lim - na[0], na[1] + lim, lim - na[1] };
                bool inside = true;
                for (int k = 0; k < 4 && inside; ++k)
                {
                    if (pp[k] == 0.0) { if (qq[k] < 0.0) inside = false; continue; }
                    const double r = qq[k] / pp[k];
                    if (pp[k] < 0.0) t0 = std::max(t0, r); else t1 = std::min(t1, r);
                    if (t0 > t1) inside = false;
                }
                if (!inside) continue;
                const double ca[2] = { na[0] + t0 * dx, na[1] + t0 * dy }, cb[2] = { na[0] + t1 * dx, na[1] + t1 * dy };
                const ImVec2 sa = toScreen(ca), sb = toScreen(cb);
                const double mid[3] = { P[0] + 0.5 * (conic[i - 1].x + conic[i].x), P[1] + 0.5 * (conic[i - 1].y + conic[i].y),
                    P[2] + 0.5 * (conic[i - 1].z + conic[i].z) };
                list->AddLine(sa, sb, Occluded(eye, mid, spheres) ? hidden : visible, thickness);
            }
        }
        list->PopClipRect();
    }
}
