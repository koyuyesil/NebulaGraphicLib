#include "MapOverlay.h"
#include "OverlayProjection.h"

#include "../../Engine/Control/KeyLayout.h"
#include "../../Engine/Physics/CelestialFrame.h"

#include <cstdio>
#include <string>

namespace NebulaApp
{
    namespace
    {
        std::string Kilometres(double m)
        {
            const long long km = std::llround(m / 1000.0);
            std::string t = std::to_string(km < 0 ? -km : km);
            for (int i = int(t.size()) - 3; i > 0; i -= 3) t.insert(size_t(i), " ");
            return (km < 0 ? "-" : "") + t + " km";
        }
        std::string Duration(double s)
        {
            char b[48];
            const long long t = std::llround(std::max(0.0, s));
            if (t >= 86400) std::snprintf(b, sizeof b, "%lld gün %lld sa", t / 86400, t / 3600 % 24);
            else if (t >= 3600) std::snprintf(b, sizeof b, "%lld sa %lld dk", t / 3600, t / 60 % 60);
            else std::snprintf(b, sizeof b, "%lld dk %02lld s", t / 60, t % 60);
            return b;
        }
        void Label(ImDrawList* list, ImVec2 at, ImU32 color, const std::string& text, float dpi)
        {
            const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
            const float p = 4.0f * dpi;
            list->AddRectFilled(ImVec2(at.x - p, at.y - 0.5f * p), ImVec2(at.x + ts.x + p, at.y + ts.y + 0.5f * p), IM_COL32(4, 8, 14, 190), 4.0f * dpi);
            list->AddText(at, color, text.c_str());
        }
        ImU32 Faded(ImU32 c, float k) { return (c & 0x00FFFFFFu) | (ImU32(float(c >> 24) * k) << 24); }
    }

    void DrawTrajectoryForecast(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        const Nebula::TrajectoryForecast& f, Nebula::EntityId focusBody, double now, float dpi)
    {
        namespace CF = Nebula::CelestialFrame;
        if (!f.valid || f.samples.size() < 2 || frame.orthographic || size.x < 2.0f || size.y < 2.0f) return;
        const Nebula::Entity* center = scene.Find(f.center);
        const Nebula::Entity* body = scene.Find(f.body);
        if (!center || !body) return;
        const bool aroundBody = focusBody == f.body;
        const Nebula::Math::DVec3 base = aroundBody ? body->transform.position : center->transform.position;
        const CF::FrameState frameState = CF::OrientationAt(scene.environment, CF::JulianDate(scene.environment, now));
        const double* R = frameState.toLocal;
        const auto world = [&](const double r[3], double w[3]) {
            w[0] = base.x + R[0] * r[0] + R[1] * r[1] + R[2] * r[2];
            w[1] = base.y + R[3] * r[0] + R[4] * r[1] + R[5] * r[2];
            w[2] = base.z + R[6] * r[0] + R[7] * r[1] + R[8] * r[2];
        };
        const auto at = [&](const Nebula::TrajectoryForecast::Sample& q) { return aroundBody ? q.rel : q.r; };
        const OverlayProjection view(origin, size, frame, scene);
        constexpr ImU32 Before = IM_COL32(200, 205, 215, 150), Departure = IM_COL32(255, 176, 64, 255), Flyby = IM_COL32(90, 215, 255, 255),
            Return = IM_COL32(140, 240, 130, 255), Body = IM_COL32(225, 225, 235, 255);
        const float thick = 2.6f * dpi;
        const std::string bodyName = Nebula::DisplayName(*body), centerName = Nebula::DisplayName(*center);
        list->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);

        // Cismin geçiş anına kadarki yolu (kesikli) ve o andaki yeri.
        if (!aroundBody && !f.closestPassed)
        {
            double a[3], b[3];
            for (size_t i = 1; i < f.bodyTrack.size(); ++i)
            {
                if (i % 2 == 0 || f.bodyTrack[i].time < now) continue;
                world(f.bodyTrack[i - 1].r, a);
                world(f.bodyTrack[i].r, b);
                ImVec2 sa, sb;
                if (view.Segment(a, b, sa, sb)) list->AddLine(sa, sb, IM_COL32(225, 225, 235, 130), 1.4f * dpi);
            }
        }

        // Rota: önce koyu dış çizgi, sonra renk (aydınlık yüzeyin önünde de seçilsin).
        const auto colorOf = [&](size_t i) {
            if (f.planned && f.samples[i].time <= f.impulseTime + 1e-6) return Before;
            return i <= f.enter ? Departure : i <= f.exit ? Flyby : Return;
        };
        const double bodyRange = 2.5 * std::max(f.closestDistance, f.enter < f.samples.size()
            ? std::sqrt(f.samples[f.enter].rel[0] * f.samples[f.enter].rel[0] + f.samples[f.enter].rel[1] * f.samples[f.enter].rel[1] + f.samples[f.enter].rel[2] * f.samples[f.enter].rel[2]) : 0.0);
        const auto shown = [&](size_t i) {
            if (!aroundBody) return true;
            const double* q = f.samples[i].rel;
            return q[0] * q[0] + q[1] * q[1] + q[2] * q[2] < bodyRange * bodyRange;
        };
        // Geçmişteki örnekler atlanır; ilk parça aracın öngörüdeki bu anki yerinden başlar.
        size_t first = 1;
        while (first < f.samples.size() && f.samples[first].time <= now) ++first;
        for (int pass = 0; pass < 2; ++pass)
        {
            float walked = 0.0f;
            for (size_t i = first; i < f.samples.size(); ++i)
            {
                if (!shown(i) || !shown(i - 1)) continue;
                double ra[3], a[3], b[3];
                const double* p0 = at(f.samples[i - 1]);
                const double* p1 = at(f.samples[i]);
                const double span = f.samples[i].time - f.samples[i - 1].time;
                const double u = i == first && span > 0.0 ? std::clamp((now - f.samples[i - 1].time) / span, 0.0, 1.0) : 0.0;
                for (int k = 0; k < 3; ++k) ra[k] = p0[k] + u * (p1[k] - p0[k]);
                world(ra, a);
                world(p1, b);
                ImVec2 sa, sb;
                if (!view.Segment(a, b, sa, sb)) continue;
                const double mid[3] = { 0.5 * (a[0] + b[0]), 0.5 * (a[1] + b[1]), 0.5 * (a[2] + b[2]) };
                const float k = view.Occluded(mid) ? OverlayProjection::HiddenLineAlpha : 1.0f;
                if (pass == 0) { list->AddLine(sa, sb, Faded(IM_COL32(0, 0, 0, 170), k), thick + 2.4f * dpi); continue; }
                const ImU32 col = Faded(colorOf(i), k);
                list->AddLine(sa, sb, col, colorOf(i) == Before ? 1.4f * dpi : thick);
                // Gidiş yönü: ekranda her ~140 pikselde bir ok.
                const float dx = sb.x - sa.x, dy = sb.y - sa.y, len = std::sqrt(dx * dx + dy * dy);
                walked += len;
                if (walked > 140.0f * dpi && len > 1e-3f)
                {
                    walked = 0.0f;
                    const float ux = dx / len, uy = dy / len, h = 9.0f * dpi, w = 5.0f * dpi;
                    list->AddTriangleFilled(sb, ImVec2(sb.x - ux * h - uy * w, sb.y - uy * h + ux * w), ImVec2(sb.x - ux * h + uy * w, sb.y - uy * h - ux * w), col);
                }
            }
        }

        // İşaretler ve etiketler.
        const auto dot = [&](const double r[3], ImU32 color, const std::string& text, ImVec2 offset) {
            double w[3];
            ImVec2 sp;
            world(r, w);
            if (!view.Point(w, sp, true)) return;
            list->AddCircleFilled(sp, 5.5f * dpi, IM_COL32(0, 0, 0, 200), 20);
            list->AddCircleFilled(sp, 4.0f * dpi, color, 20);
            const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
            ImVec2 t(sp.x + offset.x * dpi - (offset.x < 0.0f ? ts.x : 0.0f), sp.y + offset.y * dpi);
            t.x = std::clamp(t.x, origin.x + 6.0f * dpi, std::max(origin.x + 6.0f * dpi, origin.x + size.x - ts.x - 6.0f * dpi));
            Label(list, t, color, text, dpi);
        };
        if (f.planned && f.impulseTime > now && !aroundBody)
            for (size_t i = 0; i < f.samples.size(); ++i)
                if (f.samples[i].time >= f.impulseTime - 1e-6)
                {
                    dot(f.samples[i].r, Departure, "Ayrılış yanması (" + centerName + ") · " + Duration(f.impulseTime - now) + " sonra", ImVec2(14.0f, 26.0f));
                    break;
                }
        if (!f.closestPassed && f.closestTime > now)
        {
            const auto next = std::lower_bound(f.samples.begin(), f.samples.end(), f.closestTime, [](const Nebula::TrajectoryForecast::Sample& q, double t) { return q.time < t; });
            if (next != f.samples.end() && next != f.samples.begin())
            {
                const auto prev = next - 1;
                const double u = (f.closestTime - prev->time) / std::max(next->time - prev->time, 1e-9);
                double r[3];
                for (int k = 0; k < 3; ++k) r[k] = at(*prev)[k] + u * (at(*next)[k] - at(*prev)[k]);
                dot(r, Flyby, bodyName + " yakın geçişi: yüzeyden irtifa " + Kilometres(f.closestDistance - f.bodyRadius) + " · " + Duration(f.closestTime - now) + " sonra", ImVec2(14.0f, -30.0f));
            }
            if (!aroundBody)
            {
                // Cismin geçiş anındaki yeri: gerçek yarıçapıyla daire (en az 6 piksel).
                double w[3], c[3];
                world(f.bodyAtClosest, w);
                view.ToCamera(w, c);
                ImVec2 sp;
                if (view.Point(w, sp, true))
                {
                    const float px = std::max(6.0f * dpi, float(f.bodyRadius / -c[2] / view.tanY * 0.5 * size.y));
                    list->AddCircle(sp, px, Body, 48, 1.6f * dpi);
                    Label(list, ImVec2(sp.x + px + 6.0f * dpi, sp.y + 8.0f * dpi), Body, bodyName + " (geçiş anında)", dpi);
                }
            }
        }
        if (!aroundBody && f.end != Nebula::TrajectoryForecast::End::Horizon && f.endTime > now)
        {
            const double h = f.endRadius - f.centerRadius;
            const bool impactBody = f.end == Nebula::TrajectoryForecast::End::Impact && f.exit + 1 >= f.samples.size();
            const std::string text = impactBody ? bodyName + " yüzeyine çarpma · " + Duration(f.endTime - now) + " sonra"
                : h < 120e3 ? "Dönüş: " + centerName + " atmosferine giriş · " + Duration(f.endTime - now) + " sonra"
                : "Dönüş: " + centerName + " yüzeyinden irtifa " + Kilometres(h) + " · " + Duration(f.endTime - now) + " sonra";
            dot(f.samples.back().r, Return, text, ImVec2(-20.0f, 10.0f));
        }
        list->PopClipRect();
    }

    bool DrawMapFocusBar(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const std::vector<Nebula::EntityId>& options,
        const MapViewState& state, float dpi, float bottomY, Nebula::EntityId& chosen, bool& hovering)
    {
        const std::string title = "ODAK  " + Nebula::KeyLayout::KeysText(Nebula::GameAction::MapFocusPrevious) + " / " + Nebula::KeyLayout::KeysText(Nebula::GameAction::MapFocusNext);
        const float pad = 9.0f * dpi, gap = 5.0f * dpi, h = ImGui::GetTextLineHeight() + 2.0f * 5.0f * dpi, limit = size.x - 48.0f * dpi;
        struct Chip { Nebula::EntityId id; std::string text; float w; };
        std::vector<std::vector<Chip>> rows(1);
        std::vector<float> widths(1, 0.0f);
        const auto add = [&](Nebula::EntityId id, const std::string& text) {
            const float w = ImGui::CalcTextSize(text.c_str()).x + 2.0f * pad;
            if (!rows.back().empty() && widths.back() + gap + w > limit) { rows.emplace_back(); widths.push_back(0.0f); }
            widths.back() += (rows.back().empty() ? 0.0f : gap) + w;
            rows.back().push_back({ id, text, w });
        };
        for (Nebula::EntityId id : options)
        {
            const Nebula::Entity* e = scene.Find(id);
            add(id, e ? Nebula::DisplayName(*e) : std::string("Yörünge"));
        }
        const float lineH = ImGui::GetTextLineHeightWithSpacing();
        const float bottom = bottomY > 0.0f ? bottomY : origin.y + size.y - 34.0f * dpi;
        float y = bottom - float(rows.size()) * (h + gap);
        const float titleW = ImGui::CalcTextSize(title.c_str()).x;
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        float widest = titleW;
        for (float w : widths) widest = std::max(widest, w);
        const float cx = origin.x + 0.5f * size.x;
        const ImVec2 a(cx - 0.5f * widest - 8.0f * dpi, y - lineH - 6.0f * dpi), b(cx + 0.5f * widest + 8.0f * dpi, bottom);
        list->AddRectFilled(a, b, IM_COL32(4, 10, 18, 165), 8.0f * dpi);
        list->AddText(ImVec2(cx - 0.5f * titleW, y - lineH - 1.0f * dpi), IM_COL32(150, 175, 200, 255), title.c_str());
        hovering = mouse.x >= a.x && mouse.x <= b.x && mouse.y >= a.y && mouse.y <= b.y;
        bool clicked = false;
        const Nebula::EntityId current = state.manual ? state.body : Nebula::InvalidEntity;
        for (size_t r = 0; r < rows.size(); ++r, y += h + gap)
        {
            float x = cx - 0.5f * widths[r];
            for (const Chip& c : rows[r])
            {
                const ImVec2 p(x, y), q(x + c.w, y + h);
                const bool over = mouse.x >= p.x && mouse.x <= q.x && mouse.y >= p.y && mouse.y <= q.y, on = c.id == current;
                list->AddRectFilled(p, q, on ? IM_COL32(40, 120, 165, 235) : over ? IM_COL32(50, 70, 92, 230) : IM_COL32(20, 30, 42, 215), 5.0f * dpi);
                list->AddRect(p, q, on ? IM_COL32(150, 225, 255, 255) : IM_COL32(90, 120, 150, 150), 5.0f * dpi);
                list->AddText(ImVec2(x + pad, y + 5.0f * dpi), on ? IM_COL32(255, 255, 255, 255) : IM_COL32(205, 215, 228, 255), c.text.c_str());
                if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { chosen = c.id; clicked = true; }
                x += c.w + gap;
            }
        }
        return clicked;
    }

    Nebula::EntityId PickMapBody(ImVec2 at, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        const std::vector<Nebula::EntityId>& options, float dpi)
    {
        const OverlayProjection view(origin, size, frame, scene);
        Nebula::EntityId best = Nebula::InvalidEntity;
        double nearest = 1e30;   // önde olan seçilir
        for (Nebula::EntityId id : options)
        {
            const Nebula::Entity* e = scene.Find(id);
            if (!e) continue;
            const double w[3] = { e->transform.position.x, e->transform.position.y, e->transform.position.z };
            double c[3];
            ImVec2 sp;
            view.ToCamera(w, c);
            if (!view.Point(w, sp, true)) continue;
            const double radius = e->marker ? e->marker->bodyRadius : 0.0;
            const float px = std::max(14.0f * dpi, float(radius / -c[2] / view.tanY * 0.5 * size.y));
            const float dx = at.x - sp.x, dy = at.y - sp.y;
            // Küçük görünen nesne (araç, uydu) büyük diskin önünde öncelikli: ölçü, uzaklığın diske oranı.
            const double score = std::sqrt(dx * dx + dy * dy) / px + 1e-3 * px;
            if (dx * dx + dy * dy <= px * px && score < nearest) { nearest = score; best = id; }
        }
        return best;
    }
}
