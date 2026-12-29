#include "CelestialHud.h"
#include "../../Engine/Orbital/OrbitSelection.h"
#include "../../Engine/Control/KeyLayout.h"

#include "../../Engine/Gameplay/GameplaySystem.h"
#include "../../Engine/Physics/CelestialFrame.h"
#include "../../Engine/Math/Geodesy.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace NebulaApp
{
    namespace
    {
        constexpr double AU = 1.495978707e11;
        constexpr double Pi = 3.14159265358979323846;

        void Position(const Nebula::Entity& e, double out[3])
        {
            if (e.rigidBody && e.rigidBody->simSynced)
                for (int k = 0; k < 3; ++k) out[k] = e.rigidBody->simPosition[k];
            else
            {
                out[0] = e.transform.position.x; out[1] = e.transform.position.y; out[2] = e.transform.position.z;
            }
        }

        std::string Comma(std::string s)
        {
            for (char& c : s) if (c == '.') c = ',';
            return s;
        }

        // Uzaklık metni: m, km, AU (Türkçe ondalık virgül).
        std::string FormatDistance(double m)
        {
            char text[64];
            if (m < 1000.0) std::snprintf(text, sizeof(text), "%.0f m", m);
            else if (m < 1e5) std::snprintf(text, sizeof(text), "%.1f km", m / 1000.0);
            else if (m < 0.02 * AU)
            {
                // Binlik ayraçlı km
                const long long km = static_cast<long long>(std::llround(m / 1000.0));
                std::string digits = std::to_string(km), grouped;
                for (size_t i = 0; i < digits.size(); ++i)
                {
                    if (i > 0 && (digits.size() - i) % 3 == 0) grouped += ' ';
                    grouped += digits[i];
                }
                return grouped + " km";
            }
            else std::snprintf(text, sizeof(text), "%.2f AU", m / AU);
            return Comma(text);
        }

        ImU32 Color(const float c[3], float alpha = 1.0f, float scale = 1.0f)
        {
            return IM_COL32(int(std::clamp(c[0] * scale, 0.0f, 1.0f) * 255.0f), int(std::clamp(c[1] * scale, 0.0f, 1.0f) * 255.0f),
                int(std::clamp(c[2] * scale, 0.0f, 1.0f) * 255.0f), int(alpha * 255.0f));
        }

        void ShadowText(ImDrawList* list, ImVec2 p, ImU32 color, const char* text)
        {
            list->AddText(ImVec2(p.x + 1.0f, p.y + 1.0f), IM_COL32(0, 0, 0, 200), text);
            list->AddText(p, color, text);
        }

        std::string LabelOf(const Nebula::Entity& e) { return Nebula::DisplayName(e); }

        bool Overlaps(const ImVec4& r, ImVec2 p, ImVec2 size, float spacing)
        {
            return p.x < r.z + spacing && p.x + size.x + spacing > r.x && p.y < r.w && p.y + size.y > r.y;
        }

        // Etiket yerleştirici: istenen konumdan step adımlarıyla çakışmayan ilk yere kaydırır, sınır içinde tutar.
        struct LabelPlacer
        {
            ImVec2 lo, hi;
            std::vector<ImVec4> taken;

            ImVec2 Place(ImVec2 t, ImVec2 size, ImVec2 step)
            {
                for (int attempt = 0; attempt < 16; ++attempt)
                {
                    t.x = std::clamp(t.x, lo.x + 2.0f, std::max(lo.x + 2.0f, hi.x - size.x - 2.0f));
                    t.y = std::clamp(t.y, lo.y + 2.0f, std::max(lo.y + 2.0f, hi.y - size.y - 2.0f));
                    bool overlap = false;
                    for (const ImVec4& r : taken)
                        if (Overlaps(r, t, size, 4.0f)) { overlap = true; break; }
                    if (!overlap) break;
                    t.x += step.x; t.y += step.y;
                }
                taken.push_back(ImVec4(t.x, t.y, t.x + size.x, t.y + size.y));
                return t;
            }
        };
    }

    bool HasCelestialMarkers(const Nebula::Scene& scene)
    {
        for (const Nebula::Entity& e : scene.Entities())
            if (e.active && e.marker && e.marker->bodyRadius > 0.0) return true;
        return false;
    }

    void UpdateSkyMap(SkyMapState& state, const Nebula::ScriptInputState& in)
    {
        if (Nebula::KeyLayout::Pressed(in, Nebula::GameAction::SkyMap)) state.open = !state.open;
        if (!state.open) return;
        // Boyut: Page Up / Page Down. Uzaklık fare tekerleğiyle (DrawSkyMap); +/− gaz tuşlarıdır (Control/KeyLayout).
        if (in.pressed[0x21] && state.sizeScale > 0.0) state.sizeScale *= 1.25;
        if (in.pressed[0x22] && state.sizeScale > 0.0) state.sizeScale /= 1.25;
    }

    void DrawSceneMarkers(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame, float dpi, const ImVec4* avoid, float bottomLimit,
        const MarkerRange* range)
    {
        if (frame.orthographic || size.x < 2.0f || size.y < 2.0f) return;
        const double tanY = std::tan(0.5 * frame.fovYRadians), tanX = tanY * frame.aspect;
        const double eye[3] = { frame.origin.x, frame.origin.y, frame.origin.z };   // dünya konumu (double)
        const float lineHeight = ImGui::GetTextLineHeight();
        LabelPlacer labels{ origin, ImVec2(origin.x + size.x, origin.y + size.y), {} };
        const float insetTop = range ? range->insetTop : 0.0f, insetBottom = range ? range->insetBottom : 0.0f;
        labels.lo.y += insetTop; labels.hi.y -= insetBottom;
        // Görüşte mi: panellerin kapattığı bantlar görüş dışı sayılır.
        auto visible = [&](double sx, double sy) {
            const double py = (0.5 - 0.5 * sy) * size.y;
            return std::fabs(sx) <= 1.0 && std::fabs(sy) <= 1.0 && py >= insetTop && py <= size.y - insetBottom;
        };
        // Ekran merkezinden (ex, ey) yönündeki ışının işaret bandının kenarını kestiği uzaklık (px).
        auto edgeDistance = [&](double ex, double ey, float margin) {
            const double hx = 0.5 * size.x - margin, hy = 0.5 * size.y - margin - (ey > 0.0 ? insetTop : insetBottom);
            return std::min(hx / std::max(std::fabs(ex), 1e-9), std::max(hy, 1.0) / std::max(std::fabs(ey), 1e-9));
        };
        auto radarOnly = [&](const Nebula::Entity& e) {
            return range && range->combat && e.id != range->keep[0] && (e.marker->bodyRadius > 0.0 || (e.combat && e.combat->team == 1 && e.combat->autonomy == Nebula::CombatAutonomy::Escort));
        };
        const bool hasAvoid = avoid && avoid->z > avoid->x;
        if (hasAvoid) labels.taken.push_back(*avoid);   // oyun HUD'u: etiketler üstüne yazılmaz
        const bool hasBottom = bottomLimit > origin.y && bottomLimit < origin.y + size.y;
        if (hasBottom) labels.taken.push_back(ImVec4(origin.x, bottomLimit, origin.x + size.x, origin.y + size.y));   // görev yayı
        // Etiket kümeleme (harita etiketlerindeki çakışma önleme; Christensen, Marks & Shieber, "An Empirical Study of
        // Algorithms for Point-Feature Label Placement", ACM TOG 14(3), 1995 — öncelikli açgözlü yerleşim): işaretler ekrandaki
        // tutturma noktalarına (ekranda ▼, dışarıda kenar oku) göre öncelik sırasıyla dolaşılır; daha önemli bir işaretin
        // ClusterRadius pikselinden yakınına düşen işaretin etiketi yazılmaz, öndekinin etiketine "+N" eklenir. Uzaklığa
        // bağlıdır: yaklaştıkça (ekrandaki ayrım büyüdükçe) etiketler kendiliğinden ayrılır.
        // Öncelik: seçili hedef ve izlenen nesne; sonra görünür büyüklük (yarıçap / uzaklık; yarıçapsız nesnede 1 m).
        struct Anchor { Nebula::EntityId id; float x, y; double priority; bool onScreen; };
        std::vector<Anchor> anchors;
        auto inRange = [&](const Nebula::Entity& e) {
            return !range || e.id == range->keep[0] || e.id == range->keep[1] || Nebula::OrbitSelection::WithinRange(e, range->from, range->range);
        };
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.marker || !inRange(e) || (range && e.id == range->hide)) continue;
            double p[3];
            Position(e, p);
            const double d[3] = { p[0] - eye[0], p[1] - eye[1], p[2] - eye[2] };
            const double distance = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (distance < 1e-3) continue;
            double c[3];
            for (int r = 0; r < 3; ++r) c[r] = frame.view.At(r, 0) * d[0] + frame.view.At(r, 1) * d[1] + frame.view.At(r, 2) * d[2];
            Anchor a{ e.id, 0.0f, 0.0f, std::max(e.marker->bodyRadius, 1.0) / distance, false };
            if (range && (e.id == range->keep[0] || e.id == range->keep[1])) a.priority = 1e30;
            const double sx = c[2] < 0.0 ? c[0] / (-c[2]) / tanX : 0.0, sy = c[2] < 0.0 ? c[1] / (-c[2]) / tanY : 0.0;
            if (c[2] < 0.0 && visible(sx, sy))
            {
                a.onScreen = true;
                a.x = origin.x + float(0.5 + 0.5 * sx) * size.x;
                a.y = origin.y + float(0.5 - 0.5 * sy) * size.y;
            }
            else
            {
                if (radarOnly(e)) continue;
                double ex = c[0], ey = c[1];
                const double l = std::sqrt(ex * ex + ey * ey);
                if (l < 1e-12) { ex = 0.0; ey = -1.0; } else { ex /= l; ey /= l; }
                const double k = edgeDistance(ex, ey, 0.0f);
                a.x = origin.x + float(0.5 * size.x + ex * k);
                a.y = origin.y + float(0.5 * size.y - ey * k);
            }
            anchors.push_back(a);
        }
        std::stable_sort(anchors.begin(), anchors.end(), [](const Anchor& a, const Anchor& b) { return a.priority > b.priority; });
        const float clusterRadius = 30.0f * dpi;
        std::vector<int> heads;                       // anchors dizinleri
        std::map<Nebula::EntityId, int> extra;        // baş işaret → kümedeki diğerlerinin sayısı
        std::map<Nebula::EntityId, bool> hiddenLabel; // kümede baş olmayan
        for (int i = 0; i < int(anchors.size()); ++i)
        {
            const Anchor& a = anchors[size_t(i)];
            int joined = -1;
            for (int h : heads)
            {
                const Anchor& b = anchors[size_t(h)];
                if (a.onScreen != b.onScreen) continue;
                const float dx = a.x - b.x, dy = a.y - b.y;
                if (dx * dx + dy * dy < clusterRadius * clusterRadius) { joined = h; break; }
            }
            if (joined < 0) heads.push_back(i);
            else { ++extra[anchors[size_t(joined)].id]; hiddenLabel[a.id] = true; }
        }

        list->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.marker) continue;
            if (!inRange(e) || (range && e.id == range->hide)) continue;
            const bool labelHidden = hiddenLabel.count(e.id) > 0;
            const int clusterMore = extra.count(e.id) ? extra[e.id] : 0;
            double p[3];
            Position(e, p);
            const double d[3] = { p[0] - eye[0], p[1] - eye[1], p[2] - eye[2] };
            const double distance = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (distance < 1e-3) continue;
            // Kamera uzayı: görüş matrisinin dönme kısmı (m[col*4 + row]).
            double c[3];
            for (int r = 0; r < 3; ++r) c[r] = frame.view.At(r, 0) * d[0] + frame.view.At(r, 1) * d[1] + frame.view.At(r, 2) * d[2];
            const float* col = e.marker->color;
            std::string text = LabelOf(e);
            // Aracın yakın yörüngesinde (etki küresi ve OrbitSelection::UsesAltitude) bulunduğu cisimde yüzeyden irtifa, diğerlerinde uzaklık (araçtan, cismin merkezine).
            const double bodyRadius = e.marker->bodyRadius;
            // Basık cisim (atmosfer bileşeninde elipsoit): irtifa jeodezik, ufuk elipsoide göre. Kutup cismin +Y ekseni.
            const bool oblate = e.atmosphere && e.atmosphere->equatorialRadius > 0.0 && e.atmosphere->polarRadius > 0.0;
            const double ea = oblate ? e.atmosphere->equatorialRadius : bodyRadius, eb = oblate ? e.atmosphere->polarRadius : bodyRadius;
            double pole[3] = { 0, 1, 0 };
            if (oblate)
            {
                double Rm[9];
                Nebula::RotationMatrix(e.transform, Rm);
                pole[0] = Rm[1]; pole[1] = Rm[4]; pole[2] = Rm[7];
            }
            if (e.marker->showDistance)
            {
                const Nebula::Entity* vehicle = range ? scene.Find(range->vehicle) : nullptr;
                double from[3] = { eye[0], eye[1], eye[2] };
                if (vehicle) Position(*vehicle, from);
                const double eyeRel[3] = { from[0] - p[0], from[1] - p[1], from[2] - p[2] };
                const double length = std::sqrt(eyeRel[0] * eyeRel[0] + eyeRel[1] * eyeRel[1] + eyeRel[2] * eyeRel[2]);
                if (vehicle && vehicle->id == e.id) {}   // aracın kendisi: yalnız adı
                else if (Nebula::OrbitSelection::UsesAltitude(length, bodyRadius) && (!vehicle || e.id == range->altitudeBody))
                {
                    const double h = oblate ? Nebula::Geodesy::FromCartesian(eyeRel, pole, ea, eb).height : length - bodyRadius;
                    text += " yüzeyinden irtifa " + FormatDistance(std::max(0.0, h));
                }
                else text += std::string(range && range->combat ? "  " : "  uzaklık ") + FormatDistance(length);
            }
            // Ufuk eğrisi (geometrik): gözden cisme teğet koninin değme eğrisi. Küre: merkez C + (R²/d²)(E − C), yarıçap
            // ρ = R √(1 − R²/d²), düzlemi (E − C)'ye dik. Basık cisim: kutup ekseni boyunca a/b ile ölçeklenince a yarıçaplı küre
            // olur; küredeki değme çemberi geri ölçeklenir (doğrusal dönüşüm teğetliği korur; Math/Geodesy.h). Kameraya göreli
            // çift duyarlıkla örneklenir, ekrana izdüşürülür.
            const double stretch = oblate ? ea / eb : 1.0;   // kutup ekseninde ölçek (elipsoit → küre)
            double ds[3] = { -d[0], -d[1], -d[2] };           // cisimden göze, ölçekli uzayda
            {
                const double z = ds[0] * pole[0] + ds[1] * pole[1] + ds[2] * pole[2];
                for (int j = 0; j < 3; ++j) ds[j] += (stretch - 1.0) * z * pole[j];
            }
            const double sphereR = oblate ? ea : bodyRadius;
            const double scaledDistance = std::sqrt(ds[0] * ds[0] + ds[1] * ds[1] + ds[2] * ds[2]);
            if ((!range || range->horizon) && bodyRadius > 0.0 && scaledDistance > sphereR * 1.000001 && scaledDistance < 50.0 * sphereR)
            {
                const double u[3] = { ds[0] / scaledDistance, ds[1] / scaledDistance, ds[2] / scaledDistance };
                const double k = sphereR * sphereR / scaledDistance;
                const double rho = sphereR * std::sqrt(1.0 - (sphereR / scaledDistance) * (sphereR / scaledDistance));
                double a[3] = { 0, 1, 0 };
                if (std::fabs(u[1]) > 0.9) { a[0] = 1; a[1] = 0; }
                double e1[3] = { a[1] * u[2] - a[2] * u[1], a[2] * u[0] - a[0] * u[2], a[0] * u[1] - a[1] * u[0] };
                const double l1 = std::sqrt(e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2]);
                for (double& v : e1) v /= l1;
                const double e2[3] = { u[1] * e1[2] - u[2] * e1[1], u[2] * e1[0] - u[0] * e1[2], u[0] * e1[1] - u[1] * e1[0] };
                const int segments = 160;
                ImVec2 prev{};
                bool havePrev = false;
                const ImU32 hc = Color(col, 0.55f);
                for (int i = 0; i <= segments; ++i)
                {
                    const double t = 2.0 * 3.14159265358979323846 * i / segments, ct = std::cos(t) * rho, st = std::sin(t) * rho;
                    double q[3];   // cisme göre (ölçekli), sonra geri ölçek, sonra göze göre
                    for (int j = 0; j < 3; ++j) q[j] = u[j] * k + e1[j] * ct + e2[j] * st;
                    const double qz = q[0] * pole[0] + q[1] * pole[1] + q[2] * pole[2];
                    for (int j = 0; j < 3; ++j) q[j] += (1.0 / stretch - 1.0) * qz * pole[j] + d[j];
                    double cq[3];
                    for (int r = 0; r < 3; ++r) cq[r] = frame.view.At(r, 0) * q[0] + frame.view.At(r, 1) * q[1] + frame.view.At(r, 2) * q[2];
                    const bool ok = cq[2] < -1e-6;
                    ImVec2 s{};
                    if (ok)
                    {
                        const double qx = cq[0] / (-cq[2]) / tanX, qy = cq[1] / (-cq[2]) / tanY;
                        s = ImVec2(origin.x + float(0.5 + 0.5 * qx) * size.x, origin.y + float(0.5 - 0.5 * qy) * size.y);
                    }
                    if (ok && havePrev) list->AddLine(prev, s, hc, 1.5f * dpi);
                    prev = s;
                    havePrev = ok;
                }
            }
            if (clusterMore > 0) text += "  +" + std::to_string(clusterMore);
            const ImVec2 textSize = ImGui::CalcTextSize(text.c_str());
            const bool front = c[2] < 0.0;
            const double sx = front ? c[0] / (-c[2]) / tanX : 0.0, sy = front ? c[1] / (-c[2]) / tanY : 0.0;
            if (front && visible(sx, sy))
            {
                const float px = origin.x + float(0.5 + 0.5 * sx) * size.x, py = origin.y + float(0.5 - 0.5 * sy) * size.y;
                // ▼: tepe noktası cismin 5 px üstünde
                const float h = 11.0f * dpi, w = 7.0f * dpi, gap = 5.0f * dpi;
                const ImVec2 tip(px, py - gap), left(px - w, py - gap - h), right(px + w, py - gap - h);
                list->AddTriangleFilled(ImVec2(tip.x + 1, tip.y + 1), ImVec2(left.x + 1, left.y + 1), ImVec2(right.x + 1, right.y + 1), IM_COL32(0, 0, 0, 160));
                list->AddTriangleFilled(tip, left, right, Color(col, 0.95f));
                if (labelHidden) continue;   // kümede: etiketi öndeki işaret taşır ("+N")
                // Etiket: üçgenin üstünde; başka etiketle çakışıyorsa yukarı kaydır.
                const ImVec2 t = labels.Place(ImVec2(px - 0.5f * textSize.x, left.y - 2.0f * dpi - textSize.y), textSize, ImVec2(0.0f, -(lineHeight + 1.0f)));
                ShadowText(list, t, Color(col), text.c_str());
            }
            else
            {
                if (radarOnly(e)) continue;
                if (labelHidden) continue;   // kenarda aynı yöndeki işaretler tek okta toplanır ("+N")
                // Görüş dışı: ekran kenarında yönü gösteren ok (arkadaysa ekran düzlemindeki yönü).
                double ex = c[0], ey = c[1];
                const double l = std::sqrt(ex * ex + ey * ey);
                if (l < 1e-12) { ex = 0.0; ey = -1.0; } else { ex /= l; ey /= l; }
                const float margin = 22.0f * dpi;
                const float hx = 0.5f * size.x - margin, hy = 0.5f * size.y - margin;
                const double k = edgeDistance(ex, ey, margin);
                const ImVec2 center(origin.x + 0.5f * size.x, origin.y + 0.5f * size.y);
                ImVec2 at(center.x + float(ex * k), center.y - float(ey * k));
                // HUD paneline düşen ok kenar boyunca panelin dışına kayar (yan kenarda alta, üst kenarda sağa).
                if (hasAvoid && Overlaps(*avoid, ImVec2(at.x - margin, at.y - margin), ImVec2(2.0f * margin, 2.0f * margin), 0.0f))
                {
                    if (std::fabs(ex) * hy >= std::fabs(ey) * hx) at.y = avoid->w + margin;
                    else at.x = avoid->z + margin;
                }
                if (hasBottom) at.y = std::min(at.y, bottomLimit - margin);   // görev yayının üstünde
                const float s = 8.0f * dpi;
                const ImVec2 dir{ float(ex), float(-ey) }, nrm{ float(ey), float(ex) };
                list->AddTriangleFilled(ImVec2(at.x + dir.x * s, at.y + dir.y * s), ImVec2(at.x - dir.x * s * 0.6f + nrm.x * s * 0.7f, at.y - dir.y * s * 0.6f + nrm.y * s * 0.7f),
                    ImVec2(at.x - dir.x * s * 0.6f - nrm.x * s * 0.7f, at.y - dir.y * s * 0.6f - nrm.y * s * 0.7f), Color(col, 0.6f));
                // Etiket okun içeri tarafında; çakışırsa kenar boyunca değil içeri doğru satır satır kaydır.
                const ImVec2 want(at.x - dir.x * (s + 4.0f * dpi) - 0.5f * textSize.x * (1.0f + dir.x), at.y - dir.y * (s + 4.0f * dpi) - 0.5f * textSize.y * (1.0f + dir.y));
                const float inward = std::fabs(dir.y) >= std::fabs(dir.x) ? (dir.y < 0.0f ? 1.0f : -1.0f) : 1.0f;
                const ImVec2 t = labels.Place(want, textSize, ImVec2(0.0f, inward * (lineHeight + 1.0f)));
                ShadowText(list, t, Color(col, 0.7f), text.c_str());
            }
        }
        list->PopClipRect();
    }

    void DrawSkyMap(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, SkyMapState& state, float dpi)
    {
        if (!state.open) return;
        struct Item { const Nebula::Entity* e; double p[3]; double radius; };
        std::vector<Item> items;
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.marker || e.marker->bodyRadius <= 0.0) continue;
            Item it{ &e, {}, e.marker->bodyRadius };
            Position(e, it.p);
            items.push_back(it);
        }
        if (items.empty()) return;
        const Item& sun = *std::max_element(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.radius < b.radius; });

        // Yörünge düzlemi tabanı: n düzlem normali; "sen" (sahne orijini) haritanın altında olacak biçimde e2 yukarı.
        double n[3] = { scene.environment.orbitPlaneNormal[0], scene.environment.orbitPlaneNormal[1], scene.environment.orbitPlaneNormal[2] };
        double nl = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (nl < 1e-12) { n[0] = 0; n[1] = 1; n[2] = 0; nl = 1; }
        for (double& v : n) v /= nl;
        auto project = [&](const double p[3], double& x, double& y, const double e1[3], const double e2[3]) {
            const double h[3] = { p[0] - sun.p[0], p[1] - sun.p[1], p[2] - sun.p[2] };
            x = h[0] * e1[0] + h[1] * e1[1] + h[2] * e1[2];
            y = h[0] * e2[0] + h[1] * e2[1] + h[2] * e2[2];
        };
        // "Sen": kamera hedefi (araç); yoksa sahne orijini. Etiketteki cisim baskın çekicidir: konumu içeren en küçük etki
        // alanının sahibi (yamalı konik; CelestialFrame::Attractors). Etki alanı yarıçapları yavaş değişir: başlangıç anı.
        double you[3] = { 0.0, 0.0, 0.0 };
        std::string youBody = scene.environment.gravityFrame;
        {
            const Nebula::EntityId target = Nebula::GameplaySystem::CameraTarget(scene);
            if (const Nebula::Entity* t = target != Nebula::InvalidEntity ? scene.Find(target) : nullptr) Position(*t, you);
            if (scene.environment.celestialFrame && Nebula::CelestialFrame::FindCenter(scene))
            {
                namespace CF = Nebula::CelestialFrame;
                double best = HUGE_VAL;
                for (const CF::Attractor& at : CF::Attractors(scene, CF::JulianDate(scene.environment, 0.0)))
                {
                    if (!at.entity) continue;
                    double c[3];
                    Position(*at.entity, c);
                    const double d = std::sqrt((you[0] - c[0]) * (you[0] - c[0]) + (you[1] - c[1]) * (you[1] - c[1]) + (you[2] - c[2]) * (you[2] - c[2]));
                    if (d < at.soi && at.soi < best) { best = at.soi; youBody = at.entity->name; }
                }
            }
        }
        const std::string youText = youBody.empty() ? std::string("Sen") : "Sen (" + youBody + ")";
        double toYou[3] = { you[0] - sun.p[0], you[1] - sun.p[1], you[2] - sun.p[2] };
        const double along = toYou[0] * n[0] + toYou[1] * n[1] + toYou[2] * n[2];
        double e2[3] = { -(toYou[0] - along * n[0]), -(toYou[1] - along * n[1]), -(toYou[2] - along * n[2]) };
        double l2 = std::sqrt(e2[0] * e2[0] + e2[1] * e2[1] + e2[2] * e2[2]);
        if (l2 < 1e-6) { e2[0] = n[1]; e2[1] = n[2]; e2[2] = n[0]; l2 = 1.0; }
        for (double& v : e2) v /= l2;
        // Yukarıdan (+n) bakış: e1 × e2 = n  →  e1 = e2 × n
        const double e1[3] = { e2[1] * n[2] - e2[2] * n[1], e2[2] * n[0] - e2[0] * n[2], e2[0] * n[1] - e2[1] * n[0] };

        // Panel
        const float side = 0.86f * std::min(size.x, size.y);
        const ImVec2 a(origin.x + 0.5f * (size.x - side), origin.y + 0.5f * (size.y - side)), b(a.x + side, a.y + side);
        const ImVec2 center(0.5f * (a.x + b.x), 0.5f * (a.y + b.y));
        list->AddRectFilled(a, b, IM_COL32(4, 8, 18, 215), 10.0f * dpi);
        list->AddRect(a, b, IM_COL32(120, 170, 255, 90), 10.0f * dpi, 0, 1.0f);

        // Varsayılan çarpanlar: uzaklık en dış cismi (en çok 6 AU) panelin yarısına sığdırır; boyut ikinci büyük cismi 8 px yapar.
        double outer = 0.0, secondRadius = 0.0;
        for (const Item& it : items)
        {
            if (&it == &sun) continue;
            double x, y;
            project(it.p, x, y, e1, e2);
            outer = std::max(outer, std::sqrt(x * x + y * y));
            secondRadius = std::max(secondRadius, it.radius);
        }
        if (state.distanceScale <= 0.0) state.distanceScale = 0.44 * side / std::max(std::min(outer, 6.0 * AU), 1.0);
        if (state.sizeScale <= 0.0) state.sizeScale = 8.0 * dpi / std::max(secondRadius, 1.0);
        // Fare tekerleği (panel üzerindeyken): uzaklık; sağ tuş basılıyken boyut (Ctrl ters iticidir).
        const ImGuiIO& io = ImGui::GetIO();
        if (io.MouseWheel != 0.0f && io.MousePos.x >= a.x && io.MousePos.x <= b.x && io.MousePos.y >= a.y && io.MousePos.y <= b.y)
        {
            const double f = std::pow(1.15, io.MouseWheel);
            if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) state.sizeScale *= f; else state.distanceScale *= f;
        }
        const double kd = state.distanceScale, ks = state.sizeScale;

        list->PushClipRect(a, b, true);
        const float legendTop = b.y - 3.0f * ImGui::GetTextLineHeightWithSpacing() - 8.0f * dpi;
        LabelPlacer labels{ a, ImVec2(b.x, legendTop), {} };
        const float step = ImGui::GetTextLineHeight() + 1.0f;
        auto toScreen = [&](double x, double y) { return ImVec2(center.x + float(x * kd), center.y - float(y * kd)); };
        // Yörüngeler (o anki uzaklıkta daire) ve 1 AU ölçek çemberi
        for (const Item& it : items)
        {
            if (&it == &sun) continue;
            double x, y;
            project(it.p, x, y, e1, e2);
            const float r = float(std::sqrt(x * x + y * y) * kd);
            if (r > 2.0f && r < 4.0f * side) list->AddCircle(center, r, Color(it.e->marker->color, 0.18f), 128, 1.0f);
        }
        // Güneş (ölçeksiz disk + parıltı)
        {
            const float r = 9.0f * dpi;
            for (int i = 4; i >= 1; --i) list->AddCircleFilled(center, r * (1.0f + 0.6f * i), IM_COL32(255, 200, 90, 12 * (5 - i)), 48);
            list->AddCircleFilled(center, r, Color(sun.e->marker->color), 48);
            const std::string label = LabelOf(*sun.e) + " (disk ölçeksiz)";
            const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
            labels.taken.push_back(ImVec4(center.x - r, center.y - r, center.x + r, center.y + r));   // disk
            const ImVec2 t = labels.Place(ImVec2(center.x - 0.5f * ts.x, center.y - r - 4.0f * dpi - ts.y), ts, ImVec2(0.0f, -step));
            ShadowText(list, t, Color(sun.e->marker->color, 0.9f), label.c_str());
        }
        // "Sen" (sahne orijini: iniş bölgesi) etiketi gezegenlerden önce yerleşir.
        ImVec2 youAt, youLabel;
        const ImVec2 youSize = ImGui::CalcTextSize(youText.c_str());
        {
            double x, y;
            project(you, x, y, e1, e2);
            youAt = toScreen(x, y);
            const float s = 5.0f * dpi;
            labels.taken.push_back(ImVec4(youAt.x - s, youAt.y - s, youAt.x + s, youAt.y + s));
            youLabel = labels.Place(ImVec2(youAt.x - s - 4.0f * dpi - youSize.x, youAt.y - 0.5f * youSize.y), youSize, ImVec2(0.0f, step));
        }
        // Gezegenler: koyu disk + Güneş'e bakan aydınlık yarım disk (yukarıdan bakışta sonlandırıcı düz çizgidir).
        for (const Item& it : items)
        {
            if (&it == &sun) continue;
            double x, y;
            project(it.p, x, y, e1, e2);
            const ImVec2 p = toScreen(x, y);
            const float r = std::max(2.5f * dpi, float(it.radius * ks));
            const float* col = it.e->marker->color;
            const bool inside = p.x > a.x - r && p.x < b.x + r && p.y > a.y - r && p.y < b.y + r;
            const double distance = std::sqrt(x * x + y * y);
            if (inside)
            {
                list->AddCircleFilled(p, r, Color(col, 1.0f, 0.22f), 32);
                const float sunAngle = std::atan2(center.y - p.y, center.x - p.x);
                ImVec2 half[34];
                for (int i = 0; i <= 32; ++i)
                {
                    const float t = sunAngle - 0.5f * float(Pi) + float(Pi) * i / 32.0f;
                    half[i] = ImVec2(p.x + r * std::cos(t), p.y + r * std::sin(t));
                }
                list->AddConvexPolyFilled(half, 33, Color(col));
                const std::string label = LabelOf(*it.e) + "  Güneş'e uzaklık " + FormatDistance(distance);
                const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
                const ImVec2 t = labels.Place(ImVec2(p.x + r + 4.0f * dpi, p.y - 0.5f * ts.y), ts, ImVec2(0.0f, step));
                if (std::fabs(t.y + 0.5f * ts.y - p.y) > 0.6f * ts.y)   // kaydırıldı: diske ince çizgiyle bağla
                    list->AddLine(ImVec2(p.x + r, p.y), ImVec2(t.x - 2.0f, t.y + 0.5f * ts.y), Color(col, 0.35f), 1.0f);
                ShadowText(list, t, Color(col, 0.95f), label.c_str());
            }
            else
            {
                // Panel dışında: kenarda yön oku ve etiket.
                const double l = std::sqrt(x * x + y * y);
                const double ex = x / l, ey = y / l;
                const float half = 0.5f * side - 16.0f * dpi;
                const double k = std::min(half / std::max(std::fabs(ex), 1e-9), half / std::max(std::fabs(ey), 1e-9));
                const ImVec2 at(center.x + float(ex * k), center.y - float(ey * k));
                list->AddCircleFilled(at, 3.0f * dpi, Color(col, 0.7f), 12);
                const std::string label = LabelOf(*it.e) + "  Güneş'e uzaklık " + FormatDistance(distance) + " (dışarıda)";
                const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
                const ImVec2 t = labels.Place(ImVec2(at.x - (ex > 0 ? ts.x + 6.0f * dpi : -6.0f * dpi), at.y - 0.5f * ts.y), ts, ImVec2(0.0f, ey > 0 ? step : -step));
                ShadowText(list, t, Color(col, 0.6f), label.c_str());
            }
        }
        // Sen (sahne orijini: iniş bölgesi); etiket solda, gezegen etiketleriyle çakışmaz.
        {
            const ImVec2 p = youAt;
            const float s = 5.0f * dpi;
            const ImVec2 quad[4] = { ImVec2(p.x, p.y - s), ImVec2(p.x + s, p.y), ImVec2(p.x, p.y + s), ImVec2(p.x - s, p.y) };
            list->AddConvexPolyFilled(quad, 4, IM_COL32(80, 230, 255, 230));
            ShadowText(list, youLabel, IM_COL32(80, 230, 255, 230), youText.c_str());
        }
        list->PopClipRect();

        // Açıklama: ayrı uzaklık ve boyut çarpanları
        char line[3][160];
        std::snprintf(line[0], sizeof(line[0]), "Gök haritası — yörünge düzlemine yukarıdan bakış   (%s: kapat)",
            Nebula::KeyLayout::KeysText(Nebula::GameAction::SkyMap).c_str());
        std::snprintf(line[1], sizeof(line[1]), "Uzaklık çarpanı: 1 px = %s   (tekerlek)", FormatDistance(1.0 / kd).c_str());
        std::snprintf(line[2], sizeof(line[2]), "Boyut çarpanı: 1 px = %s, boyutlar uzaklığa göre ×%s büyük   (PgUp/PgDn, sağ tık + tekerlek)",
            FormatDistance(1.0 / ks).c_str(), Comma([&] { char t[32]; std::snprintf(t, sizeof(t), "%.0f", ks / kd); return std::string(t); }()).c_str());
        float y = legendTop;
        for (int i = 0; i < 3; ++i)
        {
            ShadowText(list, ImVec2(a.x + 10.0f * dpi, y), i == 0 ? IM_COL32(220, 235, 255, 255) : IM_COL32(170, 190, 220, 230), line[i]);
            y += ImGui::GetTextLineHeightWithSpacing();
        }
        // 1 AU ölçek çubuğu
        const float au = float(AU * kd);
        if (au > 20.0f * dpi && au < 0.5f * side)
        {
            // Sağ üst köşe (açıklama metninden uzak)
            const ImVec2 s0(b.x - 14.0f * dpi - au, a.y + 14.0f * dpi + ImGui::GetTextLineHeight() + 4.0f), s1(b.x - 14.0f * dpi, s0.y);
            list->AddLine(s0, s1, IM_COL32(200, 220, 255, 200), 2.0f);
            list->AddLine(ImVec2(s0.x, s0.y - 4), ImVec2(s0.x, s0.y + 4), IM_COL32(200, 220, 255, 200), 2.0f);
            list->AddLine(ImVec2(s1.x, s1.y - 4), ImVec2(s1.x, s1.y + 4), IM_COL32(200, 220, 255, 200), 2.0f);
            ShadowText(list, ImVec2(s0.x, s0.y - ImGui::GetTextLineHeight() - 4.0f), IM_COL32(200, 220, 255, 220), "1 AU");
        }
    }
}
