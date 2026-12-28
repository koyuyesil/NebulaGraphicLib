#include "RoutePanel.h"

#include "../../Engine/Physics/Ephemeris.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace NebulaApp
{
    namespace
    {
        constexpr ImU32 Text = IM_COL32(225, 232, 242, 255), Muted = IM_COL32(150, 170, 192, 255), Good = IM_COL32(120, 230, 150, 255),
            Warn = IM_COL32(255, 205, 90, 255), Bad = IM_COL32(255, 110, 95, 255);
        constexpr float NoticeSeconds = 12.0f;

        std::string Kilometres(double m)
        {
            const long long km = std::llround(m / 1000.0);
            std::string t = std::to_string(km < 0 ? -km : km);
            for (int i = int(t.size()) - 3; i > 0; i -= 3) t.insert(size_t(i), " ");
            return (km < 0 ? "−" : "") + t + " km";
        }
        std::string Days(double s)
        {
            char b[48];
            const long long t = std::llround(std::max(0.0, s));
            if (t >= 86400) std::snprintf(b, sizeof b, "%lld gün %lld sa", t / 86400, t / 3600 % 24);
            else std::snprintf(b, sizeof b, "%lld sa %lld dk", t / 3600, t / 60 % 60);
            return b;
        }
    }

    void DrawRouteNotice(ImDrawList* list, ImVec2 size, const Nebula::RouteMonitor::Notice& notice, RouteNoticeView& view, float dt, float dpi)
    {
        if (notice.serial != view.serial) { view.serial = notice.serial; view.left = notice.serial > 0 ? NoticeSeconds : 0.0f; }
        if (view.left <= 0.0f || notice.text.empty()) return;
        view.left -= dt;
        const float alpha = std::clamp(view.left, 0.0f, 1.0f), pad = 10.0f * dpi;
        const std::string text = (notice.bad ? "UYARI  " : "ROTA  ") + notice.text;
        const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
        const ImVec2 a(0.5f * (size.x - ts.x) - pad, 100.0f * dpi), b(a.x + ts.x + 2.0f * pad, a.y + ts.y + 1.4f * pad);
        const auto fade = [alpha](ImU32 c) { return (c & 0x00FFFFFFu) | (ImU32(float(c >> 24) * alpha) << 24); };
        list->AddRectFilled(a, b, fade(IM_COL32(6, 12, 20, 215)), 6.0f * dpi);
        list->AddRect(a, b, fade(notice.bad ? Warn : Good), 6.0f * dpi, 0, 1.4f * dpi);
        list->AddText(ImVec2(a.x + pad, a.y + 0.7f * pad), fade(notice.bad ? Warn : Good), text.c_str());
    }

    int DrawRoutePanel(ImDrawList* list, ImVec2 at, const RoutePanelInput& in, float dpi, bool interactive, bool& hovering)
    {
        using Kind = Nebula::Orbital::RescueOption::Kind;
        struct Line { std::string text; ImU32 color; int action; };
        std::vector<Line> lines;
        char b[240];
        const Nebula::RouteStatus& r = *in.route;
        if (r.tracked)
        {
            const std::string body = Nebula::Ephemeris::Info(static_cast<Nebula::Ephemeris::Body>(r.body)).name;
            if (r.impact) lines.push_back({ body + " geçişi başarısız: yüzeye çarpıyor", Bad, 0 });
            else if (!r.passes) lines.push_back({ body + " geçişi başarısız", Bad, 0 });
            else
            {
                const double off = r.altitude - r.targetAltitude;
                const bool onTarget = std::fabs(off) < Nebula::RouteMonitor::ReportStep;
                lines.push_back({ body + " geçişi: irtifa " + Kilometres(r.altitude) + " (hedef " + Kilometres(r.targetAltitude) + ")", Text, 0 });
                if (r.planned) lines.push_back({ "Planlanan yanma yapılırsa", Muted, 0 });
                else lines.push_back({ onTarget ? "Hedefte" : "Sapma " + Kilometres(off), onTarget ? Good : Warn, 0 });
                if (r.returns && r.returnAltitude < 0.0) lines.push_back({ "Dönüş dik: yerberi yüzeyin " + Kilometres(-r.returnAltitude) + " altında", Warn, 0 });
                else if (r.returns) lines.push_back({ "Dönüş yerberisi: Dünya yüzeyinden " + Kilometres(r.returnAltitude), Muted, 0 });
                else lines.push_back({ "Geçişten sonra dönüş yok", Bad, 0 });
            }
        }
        std::snprintf(b, sizeof b, "Kalan hız değişimi (Δv): %.0f m/s", in.availableDv);
        lines.push_back({ b, Muted, 0 });
        lines.push_back({ in.optionsTime < 0.0 ? "Kurtarma seçeneklerini hesapla" : "Seçenekleri yeniden hesapla", Text, 3 });
        if (in.optionsTime >= 0.0) lines.push_back({ "Seçenekleri kapat", Muted, 4 });
        if (in.optionsTime >= 0.0 && in.options->empty()) lines.push_back({ "Bu konumda seçenek hesaplanamıyor", Muted, 0 });
        if (in.optionsTime >= 0.0)
            for (const Nebula::Orbital::RescueOption& o : *in.options)
            {
                const std::string body = Nebula::Ephemeris::Info(o.body).name;
                if (o.kind == Kind::Planet)
                {
                    const bool short_ = o.requiredDv > in.availableDv;
                    std::snprintf(b, sizeof b, "%s: en az %.0f m/s gerekir, %s", body.c_str(), o.requiredDv, short_ ? "yakıt yetmez" : "yakıt yetebilir (rota çözülmedi)");
                    lines.push_back({ b, short_ ? Muted : Warn, 0 });
                    continue;
                }
                const std::string name = o.kind == Kind::FlybyReturn ? body + " geçişiyle dönüş" : "Geçiş hedefini bırakıp Dünya'ya dönüş";
                if (!o.solved) { lines.push_back({ name + ": yol bulunamadı", Muted, 0 }); continue; }
                std::snprintf(b, sizeof b, "%s: %.1f m/s, varış %s%s", name.c_str(), o.requiredDv, Days((o.jdReturn - in.jd) * 86400.0).c_str(), o.feasible ? "" : ", yakıt yetmez");
                lines.push_back({ b, o.feasible ? Good : Bad, o.feasible ? (o.kind == Kind::FlybyReturn ? 1 : 2) : 0 });
            }

        const char* title = "ROTA VE KURTARMA";
        const float pad = 9.0f * dpi, h = ImGui::GetTextLineHeight() + 8.0f * dpi;
        float w = ImGui::CalcTextSize(title).x;
        for (const Line& l : lines) w = std::max(w, ImGui::CalcTextSize(l.text.c_str()).x);
        const ImVec2 end(at.x + w + 4.0f * pad, at.y + 2.0f * pad + h * float(lines.size() + 1));
        list->AddRectFilled(at, end, IM_COL32(4, 10, 18, 185), 8.0f * dpi);
        list->AddText(ImVec2(at.x + pad, at.y + pad), Muted, title);
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        hovering = mouse.x >= at.x && mouse.x <= end.x && mouse.y >= at.y && mouse.y <= end.y;
        int chosen = 0;
        float y = at.y + pad + h;
        for (const Line& l : lines)
        {
            if (l.action != 0)
            {
                const ImVec2 p(at.x + pad, y), q(end.x - pad, y + h - 3.0f * dpi);
                const bool over = interactive && mouse.x >= p.x && mouse.x <= q.x && mouse.y >= p.y && mouse.y <= q.y;
                list->AddRectFilled(p, q, over ? IM_COL32(50, 80, 108, 235) : IM_COL32(22, 36, 52, 225), 5.0f * dpi);
                list->AddRect(p, q, IM_COL32(90, 130, 165, 170), 5.0f * dpi);
                if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) chosen = l.action;
            }
            list->AddText(ImVec2(at.x + 2.0f * pad, y + 2.5f * dpi), l.color, l.text.c_str());
            y += h;
        }
        return chosen;
    }
}
