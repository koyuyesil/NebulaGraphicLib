#include "MissionTimelineHud.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace NebulaApp
{
    namespace
    {
        void FormatMet(double met, char* out, size_t n, const char* prefix)
        {
            const double a = std::fabs(met);
            const long long s = static_cast<long long>(a);
            std::snprintf(out, n, "%s%02lld:%02lld:%02lld", prefix, s / 3600, (s / 60) % 60, s % 60);
        }
    }

    float DrawMissionTimeline(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::MissionTimeline& timeline, double met,
        MissionTimelineView& view, float dt, float dpiScale)
    {
        using Status = Nebula::TimelineEvent::Status;
        const auto& events = timeline.Events();
        if (!timeline.Valid() || events.empty()) return origin.y + size.y;

        // Kapsam: geçmişten %25, gelecekten %75; sıradaki üç aşama görünsün (5 dk – 30 saat), yumuşak geçiş.
        constexpr double PastShare = 0.25;
        double horizon = 0.0;
        int upcoming = 0;
        for (const auto& e : events)
            if (e.plannedMet > met && upcoming < 3) { horizon = e.plannedMet - met; ++upcoming; }
        if (upcoming == 0) horizon = 600.0;
        const double target = std::clamp(horizon * 1.15 / (1.0 - PastShare), 300.0, 30.0 * 3600.0);
        if (view.span <= 0.0) view.span = target;
        view.span = std::exp(std::log(view.span) + (std::log(target) - std::log(view.span)) * std::min(1.0, double(dt) * 1.5));
        const double t0 = met - PastShare * view.span, t1 = t0 + view.span;

        // Yay: genişlik ekranın %62'si, sehim 34 px; çemberin merkezi ekranın altında. Dar alanda (kokpit ekran birimi) yay
        // genişliğin %88'i, alt yazılar üç satır alt alta.
        const bool narrow = size.x < 700.0f * dpiScale;
        const float w = narrow ? size.x * 0.88f : std::min(size.x * 0.62f, 1400.0f * dpiScale);
        const float sag = 34.0f * dpiScale;
        const float R = (w * w / 4.0f + sag * sag) / (2.0f * sag);
        const float baseY = origin.y + size.y - (narrow ? 84.0f : 46.0f) * dpiScale;   // yay uçlarının yüksekliği
        const ImVec2 C(origin.x + 0.5f * size.x, baseY - sag + R);
        const float half = std::asin(std::min(1.0f, 0.5f * w / R));
        auto at = [&](double u) {   // u ∈ [0,1] → yay üzerindeki nokta
            const float a = float(-half + 2.0 * half * u);
            return ImVec2(C.x + R * std::sin(a), C.y - R * std::cos(a));
        };
        auto uOf = [&](double t) { return (t - t0) / (t1 - t0); };

        const ImU32 dim = IM_COL32(170, 185, 210, 110), bright = IM_COL32(235, 242, 255, 230);
        const ImU32 green = IM_COL32(80, 220, 120, 255), amber = IM_COL32(240, 190, 60, 255), red = IM_COL32(240, 80, 70, 255),
                    gray = IM_COL32(170, 180, 195, 220);
        // Altlık: yayın altında hafif koyu şerit (okunurluk).
        list->AddRectFilledMultiColor(ImVec2(origin.x, baseY - sag - 70.0f * dpiScale), ImVec2(origin.x + size.x, origin.y + size.y),
            IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0), IM_COL32(4, 8, 16, 150), IM_COL32(4, 8, 16, 150));
        constexpr int Segments = 96;
        const double uNow = PastShare;
        for (int i = 0; i < Segments; ++i)
        {
            const double ua = double(i) / Segments, ub = double(i + 1) / Segments;
            list->AddLine(at(ua), at(ub), ub <= uNow ? bright : dim, (ub <= uNow ? 3.0f : 2.0f) * dpiScale);
        }

        // Aşamalar
        const Nebula::TimelineEvent* next = nullptr;
        float labelRight = -1e9f;   // üst üste binmeyi önle: etiketler soldan sağa, sığmayan kısalır
        for (const auto& e : events)
        {
            if (!next && e.status == Status::Pending && e.plannedMet >= met) next = &e;
            const double u = uOf(e.plannedMet);
            if (u < -0.02 || u > 1.02) continue;
            const ImVec2 p = at(std::clamp(u, 0.0, 1.0));
            const float r = 6.0f * dpiScale;
            const bool timeOnly = e.detect.empty() && e.task.empty();
            ImU32 col = dim;
            switch (e.status)
            {
            case Status::Done: col = timeOnly ? gray : green; break;
            case Status::Off: col = amber; break;
            case Status::Missed: col = red; break;
            default: break;
            }
            if (e.status == Status::Pending)
            {
                list->AddCircleFilled(p, r, IM_COL32(8, 14, 26, 230));
                list->AddCircle(p, r, &e == next ? bright : dim, 20, 1.8f * dpiScale);
            }
            else
            {
                list->AddCircleFilled(p, r, col);
                if (e.status == Status::Done && !timeOnly)
                {
                    list->AddLine(ImVec2(p.x - 3.0f * dpiScale, p.y), ImVec2(p.x - 0.8f * dpiScale, p.y + 2.6f * dpiScale), IM_COL32(10, 30, 15, 255), 1.8f * dpiScale);
                    list->AddLine(ImVec2(p.x - 0.8f * dpiScale, p.y + 2.6f * dpiScale), ImVec2(p.x + 3.4f * dpiScale, p.y - 2.8f * dpiScale), IM_COL32(10, 30, 15, 255), 1.8f * dpiScale);
                }
                else if (e.status == Status::Missed)
                {
                    const float k = 2.8f * dpiScale;
                    list->AddLine(ImVec2(p.x - k, p.y - k), ImVec2(p.x + k, p.y + k), IM_COL32(40, 5, 5, 255), 1.8f * dpiScale);
                    list->AddLine(ImVec2(p.x - k, p.y + k), ImVec2(p.x + k, p.y - k), IM_COL32(40, 5, 5, 255), 1.8f * dpiScale);
                }
            }
            // Etiket: noktanın üstünde, yayın normaline yakın; sığmazsa yazılmaz (sıradaki her zaman yazılır).
            const ImVec2 ts = ImGui::CalcTextSize(e.label.c_str());
            const float lx = p.x - 0.5f * ts.x, ly = p.y - r - ts.y - 6.0f * dpiScale;
            if (lx > labelRight + 6.0f * dpiScale || &e == next)
            {
                const ImU32 tc = &e == next ? bright : (e.status == Status::Pending ? IM_COL32(200, 210, 230, 170) : col);
                list->AddText(ImVec2(lx, ly), tc, e.label.c_str());
                labelRight = lx + ts.x;
            }
        }

        // Şimdi: yay üzerinde parlak çentik
        {
            const ImVec2 p = at(uNow);
            list->AddCircleFilled(p, 4.0f * dpiScale, bright);
            list->AddLine(ImVec2(p.x, p.y - 10.0f * dpiScale), ImVec2(p.x, p.y + 10.0f * dpiScale), bright, 2.0f * dpiScale);
        }
        // Alt: T+ ve sıradaki aşamaya kalan
        char metText[48], nextText[160];
        FormatMet(met, metText, sizeof(metText), met < 0.0 ? "T- " : "T+ ");
        const ImVec2 ms = ImGui::CalcTextSize(metText);
        const float y = baseY + 8.0f * dpiScale;
        list->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 1.35f, ImVec2(C.x - 0.675f * ms.x, y), bright, metText);
        if (next)
        {
            char left[32];
            FormatMet(next->plannedMet - met, left, sizeof(left), "T- ");
            std::snprintf(nextText, sizeof(nextText), "Sıradaki: %s  %s", next->label.c_str(), left);
            const ImVec2 ns = ImGui::CalcTextSize(nextText);
            const ImVec2 np = narrow ? ImVec2(C.x - 0.5f * ns.x, y + 28.0f * dpiScale) : ImVec2(C.x + 0.5f * w - ns.x, y + 4.0f * dpiScale);
            list->AddText(np, IM_COL32(200, 210, 230, 200), nextText);
        }
        // Sol: sayım (başarılı / toplam algılanan)
        int done = 0, total = 0, missed = 0;
        for (const auto& e : events)
        {
            if (e.detect.empty()) continue;
            ++total;
            if (e.status == Status::Done) ++done;
            if (e.status == Status::Missed) ++missed;
        }
        char countText[64];
        std::snprintf(countText, sizeof(countText), missed ? "Aşamalar %d/%d  · kaçırılan %d" : "Aşamalar %d/%d", done, total, missed);
        const ImVec2 cs = ImGui::CalcTextSize(countText);
        const ImVec2 cp = narrow ? ImVec2(C.x - 0.5f * cs.x, y + 48.0f * dpiScale) : ImVec2(C.x - 0.5f * w, y + 4.0f * dpiScale);
        list->AddText(cp, missed ? red : IM_COL32(200, 210, 230, 200), countText);
        return baseY - sag - 40.0f * dpiScale;
    }

    float MissionTimelineTop(ImVec2 origin, ImVec2 size, float dpiScale)
    {
        return origin.y + size.y - 46.0f * dpiScale - 34.0f * dpiScale - 40.0f * dpiScale;   // DrawMissionTimeline dönüşüyle aynı
    }
}
