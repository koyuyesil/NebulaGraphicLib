#include "PilotHud.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace NebulaApp
{
    namespace
    {
        struct Projector
        {
            ImVec2 origin, size;
            const FrameContext* frame;
            double tanX = 1.0, tanY = 1.0;

            // Dünya yönünden (göze göre) ekran noktası; arkadaysa false.
            bool Direction(const double d[3], ImVec2& out) const
            {
                double c[3];
                for (int r = 0; r < 3; ++r) c[r] = frame->view.At(r, 0) * d[0] + frame->view.At(r, 1) * d[1] + frame->view.At(r, 2) * d[2];
                if (c[2] >= -1e-9) return false;
                const double sx = c[0] / (-c[2]) / tanX, sy = c[1] / (-c[2]) / tanY;
                out = ImVec2(origin.x + float(0.5 + 0.5 * sx) * size.x, origin.y + float(0.5 - 0.5 * sy) * size.y);
                return std::fabs(sx) < 4.0 && std::fabs(sy) < 4.0;
            }
            bool Point(const Nebula::Geometry::DVec3& p, ImVec2& out) const
            {
                const double d[3] = { p.x - frame->origin.x, p.y - frame->origin.y, p.z - frame->origin.z };
                return Direction(d, out);
            }
        };

        std::string Distance(double m)
        {
            char b[48];
            if (m < 10000.0) std::snprintf(b, sizeof(b), "%.0f m", m);
            else std::snprintf(b, sizeof(b), "%.1f km", m / 1000.0);
            return b;
        }

        std::string Clock(double s)
        {
            char b[32];
            if (s < 0.0) s = 0.0;
            const int t = static_cast<int>(s + 0.5);
            if (t >= 3600) std::snprintf(b, sizeof(b), "%d:%02d:%02d", t / 3600, (t / 60) % 60, t % 60);
            else std::snprintf(b, sizeof(b), "%d:%02d", t / 60, t % 60);
            return b;
        }

        void DirectionMarker(ImDrawList* list, const Projector& pr, const double dir[3], ImU32 color, int style, float dpi)
        {
            ImVec2 p;
            if (!pr.Direction(dir, p)) return;
            const float r = 8.0f * dpi;
            if (style == 0)   // ileri: daire + üç çizgi
            {
                list->AddCircle(p, r, color, 20, 2.0f * dpi);
                list->AddLine(ImVec2(p.x - 2.0f * r, p.y), ImVec2(p.x - r, p.y), color, 2.0f * dpi);
                list->AddLine(ImVec2(p.x + r, p.y), ImVec2(p.x + 2.0f * r, p.y), color, 2.0f * dpi);
                list->AddLine(ImVec2(p.x, p.y - r), ImVec2(p.x, p.y - 2.0f * r), color, 2.0f * dpi);
            }
            else if (style == 1)   // geri: daire + çarpı
            {
                list->AddCircle(p, r, color, 20, 2.0f * dpi);
                const float k = r * 0.7f;
                list->AddLine(ImVec2(p.x - k, p.y - k), ImVec2(p.x + k, p.y + k), color, 2.0f * dpi);
                list->AddLine(ImVec2(p.x - k, p.y + k), ImVec2(p.x + k, p.y - k), color, 2.0f * dpi);
            }
            else   // manevra: kare içinde nokta
            {
                list->AddRect(ImVec2(p.x - r, p.y - r), ImVec2(p.x + r, p.y + r), color, 2.0f * dpi, 0, 2.0f * dpi);
                list->AddCircleFilled(p, 2.5f * dpi, color);
            }
        }
    }

    void DrawPilotHud(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        const Nebula::PilotAssist& pilot, double physicsTime, float dpi)
    {
        using namespace Nebula;
        const Entity* vehicle = scene.Find(pilot.vehicle);
        if (!vehicle || !pilot.Orbit().valid || size.x < 2.0f || size.y < 2.0f) return;
        const ImU32 cyan = IM_COL32(110, 210, 255, 235), yellow = IM_COL32(255, 220, 90, 240), violet = IM_COL32(210, 140, 255, 240);
        const ImU32 text = IM_COL32(235, 238, 242, 255), muted = IM_COL32(170, 180, 195, 230);
        list->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);

        if (!frame.orthographic)
        {
            Projector pr{ origin, size, &frame };
            pr.tanY = std::tan(0.5 * frame.fovYRadians);
            pr.tanX = pr.tanY * frame.aspect;
            // Planlı rota
            const TransferPlan& plan = pilot.Plan();
            if (plan.route.size() > 1)
            {
                ImVec2 prev;
                bool havePrev = false;
                for (const Geometry::DVec3& p : plan.route)
                {
                    ImVec2 s;
                    const bool ok = pr.Point(p, s);
                    if (ok && havePrev) list->AddLine(prev, s, cyan, 2.0f * dpi);
                    prev = s;
                    havePrev = ok;
                }
                ImVec2 a;
                if (pr.Point(plan.arrivalPoint, a))
                {
                    const float r = 6.0f * dpi;
                    list->AddLine(ImVec2(a.x - r, a.y - r), ImVec2(a.x + r, a.y + r), cyan, 2.0f * dpi);
                    list->AddLine(ImVec2(a.x - r, a.y + r), ImVec2(a.x + r, a.y - r), cyan, 2.0f * dpi);
                }
            }
            // Hedef çerçevesi
            if (const Entity* t = scene.Find(pilot.target))
            {
                ImVec2 s;
                if (pr.Point(t->transform.position, s))
                {
                    const float r = 16.0f * dpi, l = 6.0f * dpi, w = 2.0f * dpi;
                    const ImVec2 c[4] = { ImVec2(s.x - r, s.y - r), ImVec2(s.x + r, s.y - r), ImVec2(s.x + r, s.y + r), ImVec2(s.x - r, s.y + r) };
                    const float sx[4] = { 1, -1, -1, 1 }, sy[4] = { 1, 1, -1, -1 };
                    for (int i = 0; i < 4; ++i)
                    {
                        list->AddLine(c[i], ImVec2(c[i].x + sx[i] * l, c[i].y), violet, w);
                        list->AddLine(c[i], ImVec2(c[i].x, c[i].y + sy[i] * l), violet, w);
                    }
                }
            }
            // Yön işaretleri
            double d[3];
            if (pilot.VelocityDirection(d))
            {
                DirectionMarker(list, pr, d, yellow, 0, dpi);
                const double back[3] = { -d[0], -d[1], -d[2] };
                DirectionMarker(list, pr, back, yellow, 1, dpi);
            }
            if (pilot.Relative().valid && pilot.Relative().speed > 0.01)
            {
                const double* v = pilot.Relative().v;
                const double kill[3] = { v[0], v[1], v[2] };   // göreli hızı sıfırlama yönü
                DirectionMarker(list, pr, kill, violet, 1, dpi);
            }
            if (plan.phase == PlanPhase::Transfer)
            {
                const double* v = plan.dv;
                if (v[0] * v[0] + v[1] * v[1] + v[2] * v[2] > 1e-4) DirectionMarker(list, pr, v, cyan, 2, dpi);
            }
        }

        // Panel
        std::vector<std::pair<std::string, ImU32>> lines;
        char b[160];
        std::snprintf(b, sizeof(b), "Yönelim: %s", AttitudeModeName(pilot.mode));
        lines.emplace_back(b, yellow);
        const OrbitSummary& o = pilot.Orbit();
        if (o.altitude > 1000.0)
        {
            std::snprintf(b, sizeof(b), "Yörünge (%s): Pe %s  Ap %s  i %.1f°", o.body.c_str(), Distance(o.periapsisAltitude).c_str(),
                o.apoapsisAltitude == HUGE_VAL ? "kaçış" : Distance(o.apoapsisAltitude).c_str(), o.inclinationDeg);
            lines.emplace_back(b, text);
            std::snprintf(b, sizeof(b), "Hız: yörünge %.1f m/s  yüzey %.1f m/s (%s)", o.orbitalSpeed, o.surfaceSpeed,
                o.surfaceFrame ? "ileri/geri yüzeye göre" : "ileri/geri yörüngeye göre");
            lines.emplace_back(b, muted);
        }
        if (const Entity* t = scene.Find(pilot.target))
        {
            const RelativeState& r = pilot.Relative();
            std::snprintf(b, sizeof(b), "Hedef: %s", t->marker && !t->marker->label.empty() ? t->marker->label.c_str() : t->name.c_str());
            lines.emplace_back(b, violet);
            if (r.valid)
            {
                std::snprintf(b, sizeof(b), "Uzaklık %s  göreli hız %.2f m/s  yaklaşma %+.2f m/s", Distance(r.distance).c_str(), r.speed, r.closingSpeed);
                lines.emplace_back(b, text);
                if (r.closingSpeed > 0.0 && r.distance < 50000.0)
                {
                    std::snprintf(b, sizeof(b), "En yakın geçiş %s, %s sonra (doğrusal)", Distance(r.closestDistance).c_str(), Clock(r.closestTime).c_str());
                    lines.emplace_back(b, muted);
                }
            }
            const TransferPlan& p = pilot.Plan();
            const double dv = std::sqrt(p.dv[0] * p.dv[0] + p.dv[1] * p.dv[1] + p.dv[2] * p.dv[2]);
            if (p.phase == PlanPhase::Transfer)
            {
                const double da = std::sqrt(p.arrivalDv[0] * p.arrivalDv[0] + p.arrivalDv[1] * p.arrivalDv[1] + p.arrivalDv[2] * p.arrivalDv[2]);
                std::snprintf(b, sizeof(b), "Plan: Δv %.1f m/s (0: manevra yönü)  varış %s  varışta Δv %.1f m/s", dv,
                    Clock(p.arrivalTime - physicsTime).c_str(), da);
                lines.emplace_back(b, cyan);
            }
            else if (p.phase == PlanPhase::Approach)
            {
                std::snprintf(b, sizeof(b), "Yanaşma: göreli hızı sıfırla %.2f m/s (9)  hedefe dön (7)", dv);
                lines.emplace_back(b, cyan);
            }
            else lines.emplace_back("P: hedefe aktarım planı kur", muted);
        }
        else lines.emplace_back("Tab: hedef seç", muted);
        if (!pilot.Notice().empty()) lines.emplace_back(pilot.Notice(), IM_COL32(255, 150, 110, 255));
        lines.emplace_back("T SAS  1 ileri 2 geri 3 normal 4 ters normal 5 radyal+ 6 radyal−", muted);
        lines.emplace_back("7 hedefe 8 hedeften 9 göreli hız 0 manevra  Shift+P planı sil", muted);

        const float pad = 8.0f * dpi, lineHeight = ImGui::GetTextLineHeightWithSpacing();
        float width = 0.0f;
        for (const auto& l : lines) width = std::max(width, ImGui::CalcTextSize(l.first.c_str()).x);
        const ImVec2 a(origin.x + size.x - width - 2.0f * pad - 12.0f * dpi, origin.y + 48.0f * dpi);
        const ImVec2 bb(a.x + width + 2.0f * pad, a.y + lines.size() * lineHeight + 2.0f * pad);
        list->AddRectFilled(a, bb, IM_COL32(0, 0, 0, 150), 6.0f * dpi);
        for (size_t i = 0; i < lines.size(); ++i) list->AddText(ImVec2(a.x + pad, a.y + pad + i * lineHeight), lines[i].second, lines[i].first.c_str());
        list->PopClipRect();
    }
}
