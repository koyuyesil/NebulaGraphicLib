#include "MapOverlay.h"
#include "OverlayProjection.h"

#include "../../Engine/Orbital/OrbitPath.h"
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
        if (!f.valid || f.samples.size() < 2 || f.knots.size() < 2 || frame.orthographic || size.x < 2.0f || size.y < 2.0f) return;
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
        const OverlayProjection view(origin, size, frame, scene);
        constexpr ImU32 Before = IM_COL32(200, 205, 215, 150), Departure = IM_COL32(255, 176, 64, 255), Flyby = IM_COL32(90, 215, 255, 255),
            Return = IM_COL32(140, 240, 130, 255), Body = IM_COL32(225, 225, 235, 255);
        const float thick = 2.6f * dpi;
        const std::string bodyName = Nebula::DisplayName(*body), centerName = Nebula::DisplayName(*center);
        list->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);

        // Yol parçaları: tümlev adımları, yörünge çizgisiyle aynı ölçütle kameraya göre inceltilir (OrbitPath::Subdivide) ve gök cisminin
        // kenarında bölünür. Uçlar zamana bağlıdır; çizgi aracın bu anki yerinden başlar, araç ilerledikçe köşeler yerinde kalır.
        using Path = Nebula::TrajectoryForecast::Path;
        struct Piece { double ta, tb; double a[3], b[3]; bool hidden; };
        const double tolerance = view.Tolerance();
        const auto collect = [&](Path path, double from, double to, std::vector<Piece>& out) {
            for (size_t i = 1; i < f.knots.size(); ++i)
            {
                const double t0 = std::max(from, f.knots[i - 1].time), t1 = std::min(to, f.knots[i].time);
                if (t1 <= t0) continue;
                const auto pointAt = [&](double t, Nebula::OrbitPath::Point& p) {
                    double r[3], w[3];
                    f.Position(i, t, path, r);
                    world(r, w);
                    p = { w[0], w[1], w[2] };
                    return true;
                };
                // Bölme ağacı adımın bütününe kurulur (t0'a değil): bölme anları araç ilerledikçe kaymaz.
                Nebula::OrbitPath::Point pa, pb;
                pointAt(f.knots[i - 1].time, pa);
                pointAt(f.knots[i].time, pb);
                Nebula::OrbitPath::Subdivide(pointAt, f.knots[i - 1].time, pa, f.knots[i].time, pb, view.eye, tolerance, 1,
                    [&](double ta, const Nebula::OrbitPath::Point&, double tb, const Nebula::OrbitPath::Point&) {
                        ta = std::max(ta, t0);
                        tb = std::min(tb, t1);
                        if (tb <= ta) return;
                        Nebula::OrbitPath::Point p, q;
                        pointAt(ta, p);
                        pointAt(tb, q);
                        const double a[3] = { p.x, p.y, p.z }, b[3] = { q.x, q.y, q.z };
                        ImVec2 sa, sb;
                        if (!view.Segment(a, b, sa, sb)) return;
                        view.SplitHidden(a, b, [&](const double x[3], const double y[3], double ua, double ub, bool hidden) {
                            out.push_back({ ta + ua * (tb - ta), ta + ub * (tb - ta), { x[0], x[1], x[2] }, { y[0], y[1], y[2] }, hidden });
                        });
                    });
            }
        };
        // Saniyede piksel (iki ucu da kameranın önündeyse; değilse 0).
        const auto pixelRate = [&](const Piece& p, ImVec2& sa, ImVec2& sb) {
            if (p.tb <= p.ta || !view.Point(p.a, sa) || !view.Point(p.b, sb)) return 0.0;
            return std::hypot(double(sb.x) - sa.x, double(sb.y) - sa.y) / (p.tb - p.ta);
        };
        // Ekranda en az px piksel eden, ikinin kuvveti zaman aralığı: yakınlaşınca işaretler kaymaz, yalnız sıklaşır.
        const auto timeStep = [](double px, double rate) { return std::exp2(std::ceil(std::log2(px / rate))); };
        std::vector<Piece> pieces;

        // Cismin geçiş anına kadarki yolu (kesikli) ve o andaki yeri.
        if (!aroundBody && !f.closestPassed && f.closestTime > now)
        {
            collect(Path::Body, now, f.closestTime, pieces);
            double pixels = 0.0;
            ImVec2 sa, sb;
            for (const Piece& p : pieces) pixels += pixelRate(p, sa, sb) * (p.tb - p.ta);
            if (pixels > 1.0)
            {
                const double dash = std::max(timeStep(7.0 * dpi, pixels / (f.closestTime - now)), (f.closestTime - now) / 2000.0);
                for (const Piece& p : pieces)
                    for (double k = std::floor((p.ta - f.closestTime) / dash); f.closestTime + k * dash < p.tb; k += 1.0)
                    {
                        if (std::fmod(std::fabs(k), 2.0) > 0.5) continue;
                        const double ua = std::clamp((f.closestTime + k * dash - p.ta) / (p.tb - p.ta), 0.0, 1.0);
                        const double ub = std::clamp((f.closestTime + (k + 1.0) * dash - p.ta) / (p.tb - p.ta), 0.0, 1.0);
                        double a[3], b[3];
                        for (int j = 0; j < 3; ++j) { a[j] = p.a[j] + ua * (p.b[j] - p.a[j]); b[j] = p.a[j] + ub * (p.b[j] - p.a[j]); }
                        if (ub > ua && view.Segment(a, b, sa, sb))
                            list->AddLine(sa, sb, Faded(IM_COL32(225, 225, 235, 130), p.hidden ? OverlayProjection::HiddenLineAlpha : 1.0f), 1.4f * dpi);
                    }
            }
        }

        // Rota: önce koyu dış çizgi, sonra renk (aydınlık yüzeyin önünde de seçilsin). Renk sınırları: yanma, etki küresine giriş ve çıkış.
        const Path path = aroundBody ? Path::AroundBody : Path::Craft;
        double from = std::max(now, f.knots.front().time), to = f.knots.back().time;
        if (aroundBody)
        {
            // Cisim odaktayken yalnız çevresi: uzaklığın sınırı geçtiği an, en yakın andan iki yana ikiye bölmeyle.
            const double* e = f.samples[f.enter].rel;
            const double range = 2.5 * std::max(f.closestDistance, std::sqrt(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]));
            const auto limit = [&](double inside, double outside) {
                double r[3];
                f.Position(outside, path, r);
                if (r[0] * r[0] + r[1] * r[1] + r[2] * r[2] <= range * range) return outside;
                for (int i = 0; i < 40; ++i)
                {
                    const double m = 0.5 * (inside + outside);
                    f.Position(m, path, r);
                    (r[0] * r[0] + r[1] * r[1] + r[2] * r[2] <= range * range ? inside : outside) = m;
                }
                return inside;
            };
            const double nearest = std::clamp(f.closestTime, f.knots.front().time, to);
            from = std::max(now, limit(nearest, f.knots.front().time));
            to = limit(nearest, to);
        }
        const double burn = f.planned ? f.impulseTime : from, enter = std::max(burn, f.samples[f.enter].time), exit = std::max(enter, f.samples[f.exit].time);
        const struct { double a, b; ImU32 color; } parts[] = { { from, burn, Before }, { burn, enter, Departure }, { enter, exit, Flyby }, { exit, to, Return } };
        for (int pass = 0; pass < 2; ++pass)
            for (const auto& part : parts)
            {
                pieces.clear();
                collect(path, std::max(from, part.a), std::min(to, part.b), pieces);
                for (const Piece& p : pieces)
                {
                    ImVec2 sa, sb;
                    if (!view.Segment(p.a, p.b, sa, sb)) continue;
                    const float k = p.hidden ? OverlayProjection::HiddenLineAlpha : 1.0f;
                    if (pass == 0) { list->AddLine(sa, sb, Faded(IM_COL32(0, 0, 0, 170), k), thick + 2.4f * dpi); continue; }
                    const ImU32 col = Faded(part.color, k);
                    list->AddLine(sa, sb, col, part.color == Before ? 1.4f * dpi : thick);
                    // Gidiş yönü okları: en yakın andan ölçülen sabit anlarda, ekranda 140–280 pikselde bir.
                    const double rate = pixelRate(p, sa, sb);
                    if (rate <= 0.0) continue;
                    const double step = timeStep(140.0 * dpi, rate), len = rate * (p.tb - p.ta);
                    if (len < 1e-3 || (p.tb - p.ta) / step > 1000.0) continue;
                    const float ux = float((sb.x - sa.x) / len), uy = float((sb.y - sa.y) / len), h = 9.0f * dpi, w = 5.0f * dpi;
                    for (double n = std::ceil((p.ta - f.closestTime) / step); f.closestTime + n * step < p.tb; n += 1.0)
                    {
                        const float u = float((f.closestTime + n * step - p.ta) / (p.tb - p.ta));
                        const ImVec2 tip(sa.x + u * (sb.x - sa.x), sa.y + u * (sb.y - sa.y));
                        list->AddTriangleFilled(tip, ImVec2(tip.x - ux * h - uy * w, tip.y - uy * h + ux * w), ImVec2(tip.x - ux * h + uy * w, tip.y - uy * h - ux * w), col);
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
                    dot(f.samples[i].r, Departure, "Ayrılış yanması (" + centerName + ") · " + (f.burning ? std::string("sürüyor") : Duration(f.impulseTime - now) + " sonra"), ImVec2(14.0f, 26.0f));
                    break;
                }
        if (!f.closestPassed && f.closestTime > now)
        {
            double r[3];
            f.Position(f.closestTime, path, r);
            dot(r, Flyby, bodyName + " yakın geçişi: yüzeyden irtifa " + Kilometres(f.closestDistance - f.bodyRadius) + " · " + Duration(f.closestTime - now) + " sonra", ImVec2(14.0f, -30.0f));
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
                : "Dönüş: " + centerName + " yüzeyinden " + Kilometres(h) + " · " + Duration(f.endTime - now) + " sonra";
            dot(f.samples.back().r, Return, text, ImVec2(-20.0f, 10.0f));
        }
        list->PopClipRect();
    }

    MapBarChoice DrawMapFocusBar(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const std::vector<Nebula::EntityId>& options,
        const MapViewState& state, float dpi, float bottomY, HudInput& input)
    {
        MapBarChoice choice;
        const auto keys = [](Nebula::GameAction a) { return Nebula::KeyLayout::KeysText(a); };
        const std::string title = "ODAK  " + keys(Nebula::GameAction::MapFocusPrevious) + " / " + keys(Nebula::GameAction::MapFocusNext)
            + "      KAMERA  " + keys(Nebula::GameAction::MapCamera);
        const float gap = 5.0f * dpi, h = HudButtonHeight(dpi), limit = 0.6f * size.x;   // sağ alttaki araç çubuğuna yer kalır
        struct Chip { std::string text; const char* tip; bool on; Nebula::EntityId id; int mode; float w; };   // mode: −1 odak, 3 ortala
        std::vector<std::vector<Chip>> rows(1);
        std::vector<float> widths(1, 0.0f);
        const auto add = [&](const std::string& text, const char* tip, bool on, Nebula::EntityId id, int mode) {
            const float w = HudButtonWidth(text, dpi);
            if (!rows.back().empty() && widths.back() + gap + w > limit) { rows.emplace_back(); widths.push_back(0.0f); }
            widths.back() += (rows.back().empty() ? 0.0f : gap) + w;
            rows.back().push_back({ text, tip, on, id, mode, w });
        };
        const Nebula::EntityId current = state.manual ? state.body : Nebula::InvalidEntity;
        for (Nebula::EntityId id : options)
        {
            const Nebula::Entity* e = scene.Find(id);
            add(e ? Nebula::DisplayName(*e) : std::string("Yörünge"), nullptr, id == current, id, -1);
        }
        rows.emplace_back();
        widths.push_back(0.0f);
        const auto mode = [&](MapCameraMode m, const char* text, const char* tip) { add(text, tip, state.mode == m, Nebula::InvalidEntity, int(m)); };
        mode(MapCameraMode::Inertial, "Yıldızlara sabit", "Odağı izler; yıldızlar yerinde durur");
        mode(MapCameraMode::Orbit, "Yörüngeyle dön", "Odağı izler; altındaki gezegen yerinde durur, yıldızlar döner");
        mode(MapCameraMode::Observer, "Dışarıdan izle", "Kamera araca bağlı değil: araç önünden geçer. Sağ tuşla sürükle: kaydır");
        if (state.mode == MapCameraMode::Observer && (state.pan.x != 0.0 || state.pan.y != 0.0 || state.pan.z != 0.0))
            add("Ortala", "Kaydırmayı geri al", false, Nebula::InvalidEntity, int(MapCameraMode::Count));

        const float lineH = ImGui::GetTextLineHeightWithSpacing();
        const float bottom = bottomY > 0.0f ? bottomY : origin.y + size.y - 34.0f * dpi;
        float y = bottom - float(rows.size()) * (h + gap);
        const float titleW = ImGui::CalcTextSize(title.c_str()).x, cx = origin.x + 0.5f * size.x;
        float widest = titleW;
        for (float w : widths) widest = std::max(widest, w);
        const ImVec2 a(cx - 0.5f * widest - 8.0f * dpi, y - lineH - 6.0f * dpi), b(cx + 0.5f * widest + 8.0f * dpi, bottom);
        input.Over(a, b);
        list->AddRectFilled(a, b, IM_COL32(4, 10, 18, 165), 8.0f * dpi);
        list->AddText(ImVec2(cx - 0.5f * titleW, y - lineH - 1.0f * dpi), IM_COL32(150, 175, 200, 255), title.c_str());
        for (size_t r = 0; r < rows.size(); ++r, y += h + gap)
        {
            float x = cx - 0.5f * widths[r];
            for (const Chip& c : rows[r])
            {
                if (HudButton(list, ImVec2(x, y), c.text, c.on, input, dpi, c.tip))
                {
                    if (c.mode < 0) { choice.focusChosen = true; choice.focus = c.id; }
                    else if (c.mode == int(MapCameraMode::Count)) choice.recenter = true;
                    else { choice.modeChosen = true; choice.mode = MapCameraMode(c.mode); }
                }
                x += c.w + gap;
            }
        }
        return choice;
    }

    Nebula::EntityId PickMapBody(ImVec2 at, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        const std::vector<Nebula::EntityId>& options, float dpi, float largest)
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
            if (largest > 0.0f && px > largest) continue;
            const float dx = at.x - sp.x, dy = at.y - sp.y;
            // Küçük görünen nesne (araç, uydu) büyük diskin önünde öncelikli: ölçü, uzaklığın diske oranı.
            const double score = std::sqrt(dx * dx + dy * dy) / px + 1e-3 * px;
            if (dx * dx + dy * dy <= px * px && score < nearest) { nearest = score; best = id; }
        }
        return best;
    }
}
