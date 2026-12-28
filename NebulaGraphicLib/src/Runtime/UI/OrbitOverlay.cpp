#include "OrbitOverlay.h"
#include "OverlayProjection.h"

#include "../../Engine/Orbital/OrbitPath.h"
#include "../../Engine/Physics/CelestialFrame.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace NebulaApp
{
    namespace
    {
        constexpr float HiddenLineAlpha = OverlayProjection::HiddenLineAlpha;
        constexpr double Pi = 3.14159265358979323846;

        // Yükseklik etiketi: 10 000 km altında "185 km", üstünde binlik ayırıcıyla "384 400 km", çok uzakta AU.
        std::string FormatDistance(double m)
        {
            char b[48];
            if (std::fabs(m) >= 0.1 * Nebula::OrbitSelection::AstronomicalUnit) { std::snprintf(b, sizeof b, "%.2f AU", m / Nebula::OrbitSelection::AstronomicalUnit); return b; }
            if (std::fabs(m) < 1.0e4) { std::snprintf(b, sizeof b, "%.0f m", m); return b; }
            const long long km = static_cast<long long>(std::llround(m / 1000.0));
            std::string t = std::to_string(km < 0 ? -km : km);
            for (int i = int(t.size()) - 3; i > 0; i -= 3) t.insert(size_t(i), " ");
            return (km < 0 ? "-" : "") + t + " km";
        }

        ImU32 Color(const float c[4], float alpha)
        {
            auto b = [](float v) { return int(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
            return IM_COL32(b(c[0]), b(c[1]), b(c[2]), b(alpha));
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

        const OverlayProjection view(origin, size, frame, scene);
        const double* eye = view.eye;
        const double* V = view.V;

        const double jd = CF::JulianDate(scene.environment, simulationTime);
        // Oyuncunun aracının yerberi/yeröte ekran noktaları (etiketlerini PilotHud yazar): hedefin apsisi bunlara
        // ApsisClearPx'ten yakınsa hedefinkinin yalnız işareti çizilir (aynı yörüngedeki iki etiket üst üste binmesin).
        std::vector<ImVec2> ownApsides;
        auto projectWorld = [&](const double w[3], ImVec2& sp) { return view.Point(w, sp); };
        if (const Nebula::Entity* own = scene.Find(query.own))
        {
            OS::Orbit o;
            if (OS::Compute(scene, *own, jd, o))
            {
                const double v2 = o.v[0] * o.v[0] + o.v[1] * o.v[1] + o.v[2] * o.v[2];
                const double rn = std::sqrt(o.r[0] * o.r[0] + o.r[1] * o.r[1] + o.r[2] * o.r[2]);
                const double rv = o.r[0] * o.v[0] + o.r[1] * o.v[1] + o.r[2] * o.v[2];
                const double hx = o.r[1] * o.v[2] - o.r[2] * o.v[1], hy = o.r[2] * o.v[0] - o.r[0] * o.v[2], hz = o.r[0] * o.v[1] - o.r[1] * o.v[0];
                double ev[3];
                for (int j = 0; j < 3; ++j) ev[j] = ((v2 - o.gm / rn) * o.r[j] - rv * o.v[j]) / o.gm;
                const double e = std::sqrt(ev[0] * ev[0] + ev[1] * ev[1] + ev[2] * ev[2]);
                if (e > 1e-4)
                {
                    const double p = (hx * hx + hy * hy + hz * hz) / o.gm;
                    for (int side = 0; side < (e < 1.0 ? 2 : 1); ++side)
                    {
                        const double radius = side == 0 ? p / (1.0 + e) : p / (1.0 - e), sign = side == 0 ? 1.0 : -1.0;
                        const double w[3] = { o.primaryPosition.x + sign * radius * ev[0] / e, o.primaryPosition.y + sign * radius * ev[1] / e,
                            o.primaryPosition.z + sign * radius * ev[2] / e };
                        ImVec2 sp;
                        if (projectWorld(w, sp)) ownApsides.push_back(sp);
                    }
                }
            }
        }
        const float ApsisClearPx = 60.0f * dpi;

        list->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
        std::vector<Nebula::OrbitPath::Point> conic;
        for (const Nebula::Entity* target : targets)
        {
            if (!target->active) continue;
            OS::Orbit orbit;
            if (!OS::Compute(scene, *target, jd, orbit)) continue;
            // Vurgu (KSP, SpaceEngine): oyuncunun seçtiği hedef (Tab) kalın ve parlak; diğerleri ince ve soluk.
            const bool highlighted = target->id == query.explicitTarget && target->id != query.own;
            // Kamera cismin etki küresindeyse cismin kendi yörüngesi çizilmez (seçili değilse; OS::SphereOfInfluence).
            if (!highlighted)
            {
                const double soi = OS::SphereOfInfluence(scene, *target, orbit);
                const double dx = eye[0] - target->transform.position.x, dy = eye[1] - target->transform.position.y,
                    dz = eye[2] - target->transform.position.z;
                if (soi > 0.0 && dx * dx + dy * dy + dz * dz < soi * soi) continue;
            }
            const double P[3] = { orbit.primaryPosition.x, orbit.primaryPosition.y, orbit.primaryPosition.z };
            const double cameraRel[3] = { eye[0] - P[0], eye[1] - P[1], eye[2] - P[2] };
            const int segments = target->orbitLine ? std::max(target->orbitLine->segments, 8) : 256;
            conic.clear();
            if (!Nebula::OrbitPath::AdaptiveConic(orbit.gm, orbit.r, orbit.v, segments, orbit.maxRadius, cameraRel, view.Tolerance(), conic)) continue;
            float color[4];
            OS::LineColor(*target, orbit.kind, color);
            const bool own = target->id == query.own;
            const float alpha = highlighted || own ? std::max(color[3], 0.9f) : 0.45f;
            const float thickness = (highlighted ? 2.2f : own ? 1.6f : 1.1f) * dpi;

            // Hareket yönü (Celestia, SpaceEngine yörünge izi): kapalı yörüngede çizgi nesnenin hemen arkasında en parlak,
            // önüne doğru soluklaşır. θ: nesneden hareket yönünde ölçülen açı (yörünge düzleminde, h = r × v ekseni çevresinde).
            const double* r0 = orbit.r;
            const double h[3] = { r0[1] * orbit.v[2] - r0[2] * orbit.v[1], r0[2] * orbit.v[0] - r0[0] * orbit.v[2], r0[0] * orbit.v[1] - r0[1] * orbit.v[0] };
            const double hn = std::sqrt(h[0] * h[0] + h[1] * h[1] + h[2] * h[2]);
            const bool closed = orbit.maxRadius <= 0.0 && hn > 0.0;
            auto phase = [&](const Nebula::OrbitPath::Point& q) {
                const double c[3] = { r0[1] * q.z - r0[2] * q.y, r0[2] * q.x - r0[0] * q.z, r0[0] * q.y - r0[1] * q.x };
                double th = std::atan2((h[0] * c[0] + h[1] * c[1] + h[2] * c[2]) / hn, r0[0] * q.x + r0[1] * q.y + r0[2] * q.z);
                if (th < 0.0) th += 2.0 * Pi;
                return th;
            };
            auto shade = [&](size_t i) {
                if (!closed) return 1.0f;
                double a = phase(conic[i - 1]), b = phase(conic[i]);
                if (std::fabs(a - b) > Pi) a = b = std::max(a, b);   // nesnenin üstünden geçen parça: arkası (parlak)
                return float(0.3 + 0.7 * (0.5 * (a + b)) / (2.0 * Pi));
            };

            const double zn = OverlayProjection::Near;
            auto toNdc = [&](const double c[3], double n[2]) { view.ToNdc(c, n); };
            auto toScreen = [&](const double n[2]) { return view.NdcToScreen(n); };
            for (size_t i = 1; i < conic.size(); ++i)
            {
                const double a[3] = { P[0] + conic[i - 1].x, P[1] + conic[i - 1].y, P[2] + conic[i - 1].z }, b[3] = { P[0] + conic[i].x, P[1] + conic[i].y, P[2] + conic[i].z };
                ImVec2 sa, sb;
                if (!view.Segment(a, b, sa, sb)) continue;
                const float k = shade(i);
                view.SplitHidden(a, b, [&](const double p[3], const double q[3], double, double, bool hidden) {
                    ImVec2 s0, s1;
                    if (view.Segment(p, q, s0, s1)) list->AddLine(s0, s1, Color(color, alpha * k * (hidden ? HiddenLineAlpha : 1.0f)), thickness);
                });
            }
            if (!highlighted) continue;

            // Yerberi / yeröte (Curtis §2.5: e = ((v² − μ/r) r − (r·v) v) / μ, r_p = h²/μ/(1 + e), r_a = h²/μ/(1 − e)).
            const double rn = std::sqrt(r0[0] * r0[0] + r0[1] * r0[1] + r0[2] * r0[2]);
            const double v2 = orbit.v[0] * orbit.v[0] + orbit.v[1] * orbit.v[1] + orbit.v[2] * orbit.v[2];
            const double rv = r0[0] * orbit.v[0] + r0[1] * orbit.v[1] + r0[2] * orbit.v[2];
            double ev[3];
            for (int j = 0; j < 3; ++j) ev[j] = ((v2 - orbit.gm / rn) * r0[j] - rv * orbit.v[j]) / orbit.gm;
            const double e = std::sqrt(ev[0] * ev[0] + ev[1] * ev[1] + ev[2] * ev[2]);
            double bodyR = orbit.primaryRadius;
            if (const Nebula::Entity* pe = scene.Find(orbit.primaryEntity)) if (pe->marker && pe->marker->bodyRadius > 0.0) bodyR = pe->marker->bodyRadius;
            const ImU32 apsisColor = Color(color, 1.0f);
            // Apsisin ekran noktası (önünde ve ekranda değilse false).
            auto apsisPoint = [&](double radius, double sign, double w[3], ImVec2& sp) {
                for (int j = 0; j < 3; ++j) w[j] = P[j] + sign * radius * ev[j] / e;
                double c[3];
                const double d[3] = { w[0] - eye[0], w[1] - eye[1], w[2] - eye[2] };
                for (int j = 0; j < 3; ++j) c[j] = V[j * 3] * d[0] + V[j * 3 + 1] * d[1] + V[j * 3 + 2] * d[2];
                if (c[2] >= -zn) return false;
                double n[2];
                toNdc(c, n);
                if (std::fabs(n[0]) > 1.0 || std::fabs(n[1]) > 1.0) return false;
                sp = toScreen(n);
                return true;
            };
            // Ayrıntı uzaklığa bağlı (PilotHud ile aynı kural): yerberi–yeröte ekranda 160 px'ten yakınsa yalnız işaret,
            // 24 px'ten yakınsa hiçbiri.
            int detail = 2;
            if (e > 1e-4 && hn > 0.0 && e < 1.0)
            {
                const double p = hn * hn / orbit.gm;
                double w[3];
                ImVec2 a, b;
                if (apsisPoint(p / (1.0 + e), 1.0, w, a) && apsisPoint(p / (1.0 - e), -1.0, w, b))
                {
                    const float extent = std::hypot(a.x - b.x, a.y - b.y);
                    detail = extent < 24.0f * dpi ? 0 : (extent < 160.0f * dpi ? 1 : 2);
                }
            }
            auto apsis = [&](double radius, double sign, const char* name) {
                double w[3];
                ImVec2 sp;
                if (detail == 0 || !apsisPoint(radius, sign, w, sp)) return;
                const float q = 5.0f * dpi;
                const ImU32 col = view.Occluded(w) ? Color(color, HiddenLineAlpha) : apsisColor;
                list->AddQuadFilled(ImVec2(sp.x, sp.y - q), ImVec2(sp.x + q, sp.y), ImVec2(sp.x, sp.y + q), ImVec2(sp.x - q, sp.y), IM_COL32(0, 0, 0, 160));
                list->AddQuad(ImVec2(sp.x, sp.y - q), ImVec2(sp.x + q, sp.y), ImVec2(sp.x, sp.y + q), ImVec2(sp.x - q, sp.y), col, 1.5f * dpi);
                if (detail < 2) return;
                for (const ImVec2& o : ownApsides)
                    if (target->id != query.own && std::hypot(o.x - sp.x, o.y - sp.y) < ApsisClearPx) return;
                // Nesne apsisin üstündeyse yazıyı nesnenin adı taşır.
                {
                    const double x[3] = { target->transform.position.x, target->transform.position.y, target->transform.position.z };
                    ImVec2 ts;
                    if (projectWorld(x, ts) && std::hypot(ts.x - sp.x, ts.y - sp.y) < ApsisClearPx) return;
                }
                const std::string text = std::string(name) + " " + FormatDistance(radius - bodyR);
                list->AddText(ImVec2(sp.x + q + 4.0f * dpi, sp.y - 0.5f * ImGui::GetTextLineHeight()), col, text.c_str());
            };
            if (e > 1e-4 && hn > 0.0)
            {
                const double p = hn * hn / orbit.gm;
                apsis(p / (1.0 + e), 1.0, "Pe");
                if (e < 1.0) apsis(p / (1.0 - e), -1.0, "Ap");
            }

            // Hız vektörü (KSP gidiş yönü işareti): nesnenin üstünde ana cisme göre hız yönünde ok ve büyüklüğü; ok kameraya
            // doğru ya da kameradan uzağa bakıyorsa ⊙ / ⊗.
            const double x0[3] = { target->transform.position.x, target->transform.position.y, target->transform.position.z };
            double c0[3];
            {
                const double d[3] = { x0[0] - eye[0], x0[1] - eye[1], x0[2] - eye[2] };
                for (int j = 0; j < 3; ++j) c0[j] = V[j * 3] * d[0] + V[j * 3 + 1] * d[1] + V[j * 3 + 2] * d[2];
            }
            const double vn = std::sqrt(v2);
            if (c0[2] < -zn && vn > 0.0)
            {
                double n0[2];
                toNdc(c0, n0);
                if (std::fabs(n0[0]) <= 1.0 && std::fabs(n0[1]) <= 1.0)
                {
                    const ImVec2 s0 = toScreen(n0);
                    double vc[3];   // hız yönü kamera uzayında
                    for (int j = 0; j < 3; ++j) vc[j] = (V[j * 3] * orbit.v[0] + V[j * 3 + 1] * orbit.v[1] + V[j * 3 + 2] * orbit.v[2]) / vn;
                    // Ekrandaki yön: izdüşümün türevi (nokta + küçük adım).
                    const double step = 1e-3 * std::sqrt(c0[0] * c0[0] + c0[1] * c0[1] + c0[2] * c0[2]);
                    const double c1[3] = { c0[0] + step * vc[0], c0[1] + step * vc[1], c0[2] + step * vc[2] };
                    double n1[2];
                    toNdc(c1, n1);
                    const ImVec2 s1 = toScreen(n1);
                    const float dx = s1.x - s0.x, dy = s1.y - s0.y, len = std::sqrt(dx * dx + dy * dy);
                    const float arrow = 56.0f * dpi;
                    const ImU32 col = Color(color, 1.0f);
                    // Görüş doğrultusuyla açı: ekrandaki boy, adımın ekrana dik kalan kısmı.
                    const double sideways = std::sqrt(std::max(0.0, 1.0 - vc[2] * vc[2]));
                    ImVec2 labelAt(s0.x + 10.0f * dpi, s0.y + 8.0f * dpi);
                    if (sideways < 0.15 || len < 1e-3f)
                    {
                        // Doğrudan kameraya (−z kameraya göre +z: vc[2] > 0) ya da kameradan uzağa.
                        const float R = 9.0f * dpi;
                        list->AddCircle(s0, R, col, 24, 1.8f * dpi);
                        if (vc[2] > 0.0) list->AddCircleFilled(s0, 2.5f * dpi, col);
                        else
                        {
                            list->AddLine(ImVec2(s0.x - 0.7f * R, s0.y - 0.7f * R), ImVec2(s0.x + 0.7f * R, s0.y + 0.7f * R), col, 1.8f * dpi);
                            list->AddLine(ImVec2(s0.x - 0.7f * R, s0.y + 0.7f * R), ImVec2(s0.x + 0.7f * R, s0.y - 0.7f * R), col, 1.8f * dpi);
                        }
                        labelAt = ImVec2(s0.x + R + 4.0f * dpi, s0.y + 4.0f * dpi);
                    }
                    else
                    {
                        const float ux = dx / len, uy = dy / len;
                        const float L = arrow * float(std::clamp(sideways, 0.35, 1.0));   // kısalma: ok kameraya eğikse
                        const ImVec2 tip(s0.x + ux * L, s0.y + uy * L);
                        list->AddLine(ImVec2(s0.x + 1.0f, s0.y + 1.0f), ImVec2(tip.x + 1.0f, tip.y + 1.0f), IM_COL32(0, 0, 0, 140), 2.6f * dpi);
                        list->AddLine(s0, tip, col, 2.0f * dpi);
                        const float hl = 9.0f * dpi, hw = 5.0f * dpi;
                        list->AddTriangleFilled(tip, ImVec2(tip.x - ux * hl - uy * hw, tip.y - uy * hl + ux * hw),
                            ImVec2(tip.x - ux * hl + uy * hw, tip.y - uy * hl - ux * hw), col);
                        labelAt = ImVec2(tip.x + (ux >= 0.0f ? 6.0f * dpi : -6.0f * dpi - ImGui::CalcTextSize("0000.00 km/s").x), tip.y - 0.5f * ImGui::GetTextLineHeight());
                    }
                    char sp[48];
                    if (vn >= 1000.0) std::snprintf(sp, sizeof sp, "%.2f km/s", vn / 1000.0);
                    else std::snprintf(sp, sizeof sp, "%.1f m/s", vn);
                    list->AddText(ImVec2(labelAt.x + 1.0f, labelAt.y + 1.0f), IM_COL32(0, 0, 0, 180), sp);
                    list->AddText(labelAt, col, sp);
                }
            }
        }
        list->PopClipRect();
    }
}
