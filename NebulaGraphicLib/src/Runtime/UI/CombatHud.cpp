#include "CombatHud.h"
#include "../../Engine/Control/KeyLayout.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace NebulaApp
{
    namespace
    {
        constexpr ImU32 Text = IM_COL32(236, 240, 246, 255);
        constexpr ImU32 Muted = IM_COL32(170, 180, 196, 200);
        constexpr ImU32 Panel = IM_COL32(12, 16, 22, 190);
        constexpr ImU32 Border = IM_COL32(255, 255, 255, 48);
        constexpr ImU32 Friendly = IM_COL32(110, 230, 140, 255);
        constexpr ImU32 Hostile = IM_COL32(255, 80, 64, 255);
        constexpr ImU32 Warn = IM_COL32(255, 190, 60, 255);
        constexpr ImU32 Accent = IM_COL32(90, 170, 255, 255);

        struct Projector
        {
            const FrameContext& f;
            ImVec2 origin, size;
            double tanX, tanY;
            // Dünya noktası → ekran; kameranın önünde değilse false.
            bool Point(const double w[3], ImVec2& out) const
            {
                const double d[3] = { w[0] - f.origin.x, w[1] - f.origin.y, w[2] - f.origin.z };
                return Dir(d, out);
            }
            bool Dir(const double d[3], ImVec2& out) const
            {
                double c[3];
                for (int r = 0; r < 3; ++r) c[r] = f.view.At(r, 0) * d[0] + f.view.At(r, 1) * d[1] + f.view.At(r, 2) * d[2];
                if (c[2] >= -1e-6) return false;
                const double sx = c[0] / (-c[2]) / tanX, sy = c[1] / (-c[2]) / tanY;
                out = ImVec2(origin.x + float(0.5 + 0.5 * sx) * size.x, origin.y + float(0.5 - 0.5 * sy) * size.y);
                return true;
            }
            // Ekranda yarıçap (piksel) — uzaklıktaki r metrelik cisim.
            float Radius(double r, double distance) const { return float(r / std::max(distance, 1e-3) / tanY * 0.5 * size.y); }
        };

        void Pos(const Nebula::Entity& e, double p[3]) { p[0] = e.transform.position.x; p[1] = e.transform.position.y; p[2] = e.transform.position.z; }

        void Bar(ImDrawList* l, ImVec2 a, ImVec2 b, float frac, ImU32 fill, float dpi)
        {
            l->AddRectFilled(a, b, IM_COL32(255, 255, 255, 30), 3.0f * dpi);
            const float w = (b.x - a.x) * std::clamp(frac, 0.0f, 1.0f);
            if (w > 0.5f) l->AddRectFilled(a, ImVec2(a.x + w, b.y), fill, 3.0f * dpi);
            l->AddRect(a, b, Border, 3.0f * dpi);
        }

        void Brackets(ImDrawList* l, ImVec2 c, float r, ImU32 col, float dpi)
        {
            const float k = std::max(4.0f * dpi, 0.4f * r), t = 1.6f * dpi;
            const ImVec2 corners[4] = { { c.x - r, c.y - r }, { c.x + r, c.y - r }, { c.x + r, c.y + r }, { c.x - r, c.y + r } };
            const float sx[4] = { 1, -1, -1, 1 }, sy[4] = { 1, 1, -1, -1 };
            for (int i = 0; i < 4; ++i)
            {
                l->AddLine(corners[i], ImVec2(corners[i].x + sx[i] * k, corners[i].y), col, t);
                l->AddLine(corners[i], ImVec2(corners[i].x, corners[i].y + sy[i] * k), col, t);
            }
        }

        std::string Energy(double j)
        {
            char b[32];
            if (j >= 1e6) std::snprintf(b, sizeof b, "%.2f MJ", j / 1e6);
            else std::snprintf(b, sizeof b, "%.0f kJ", j / 1e3);
            return b;
        }
    }

    void DrawCombatHud(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        const Nebula::CombatSystem& combat, const EncounterDirector& encounter, Nebula::EntityId playerId, Nebula::EntityId targetId,
        double time, float dpi)
    {
        if (frame.orthographic || size.x < 2.0f) return;
        const Projector P{ frame, origin, size, std::tan(0.5 * frame.fovYRadians) * frame.aspect, std::tan(0.5 * frame.fovYRadians) };
        const Nebula::Entity* player = scene.Find(playerId);
        const float line = ImGui::GetTextLineHeight();

        // --- Sahne içi: enkaz noktaları, lazer çizgisi, hedef ayraçları ---
        list->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
        for (const Nebula::CombatSystem::Projectile& p : combat.Projectiles())
        {
            if (!p.alive || !p.debris) continue;
            ImVec2 s;
            if (!P.Point(p.x, s)) continue;
            list->AddRectFilled(ImVec2(s.x - 1.0f * dpi, s.y - 1.0f * dpi), ImVec2(s.x + 1.0f * dpi, s.y + 1.0f * dpi), IM_COL32(255, 170, 90, 150));
        }
        for (const Nebula::CombatSystem::Beam& b : combat.Beams())
        {
            ImVec2 a, c;
            if (P.Point(b.from, a) && P.Point(b.to, c)) list->AddLine(a, c, IM_COL32(120, 255, 170, 90), 1.2f * dpi);
        }
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.combat || e.id == playerId || e.combat->destroyed) continue;
            double x[3];
            Pos(e, x);
            ImVec2 s;
            if (!P.Point(x, s)) continue;
            const double d[3] = { x[0] - frame.origin.x, x[1] - frame.origin.y, x[2] - frame.origin.z };
            const double dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            const float rawRadius = P.Radius(Nebula::CombatSystem::BoundingRadius(e), dist);
            const float r = std::clamp(rawRadius, 9.0f * dpi, 160.0f * dpi);
            // Uzaklığa bağlı ayrıntı: hedef ekranda küçükse (birkaç piksel) adı ve uzaklığı ekran işareti (▼) zaten yazar;
            // burada yalnız çerçeve çizilir, yazılar üst üste binmez.
            const bool detailed = rawRadius >= 6.0f * dpi;
            const bool hostile = e.combat->team == 2;
            ImU32 col = hostile ? (e.combat->disabled ? Muted : Hostile) : Friendly;
            if (e.id == targetId)
            {
                Brackets(list, s, r + 4.0f * dpi, IM_COL32(255, 255, 255, 255), dpi);
                if (!detailed) continue;
                char t[96];
                std::snprintf(t, sizeof t, "%s  %.0f m", e.name.c_str(), dist);
                list->AddText(ImVec2(s.x - r, s.y + r + 6.0f * dpi), Text, t);
                if (e.combat->hullMax > 0.0)
                    Bar(list, ImVec2(s.x - r, s.y + r + 8.0f * dpi + line), ImVec2(s.x + r, s.y + r + 12.0f * dpi + line),
                        float(e.combat->hull / e.combat->hullMax), col, dpi);
            }
            else if (hostile) Brackets(list, s, r, col, dpi);
            if (e.combat->captured) list->AddText(ImVec2(s.x + r + 4.0f * dpi, s.y - 0.5f * line), Accent, "AĞDA");
        }
        // Nişan halkası: seçili silahın vuruş yönü (atış yerinden sonsuza; taret konisi içindeyse dolu).
        Nebula::VehicleObservation o;
        if (player && player->combat) combat.Observe(scene, *player, o);
        if (player && o.hasLead)
        {
            ImVec2 s;
            if (P.Dir(o.leadDirection, s))
            {
                const Nebula::WeaponSpec& w = player->combat->weapons[std::clamp(o.weapon, 0, int(player->combat->weapons.size()) - 1)];
                double R[9];
                Nebula::RotationMatrix(player->transform, R);
                const double nose[3] = { R[1], R[4], R[7] };
                const double c = nose[0] * o.leadDirection[0] + nose[1] * o.leadDirection[1] + nose[2] * o.leadDirection[2];
                const double angle = std::acos(std::clamp(c, -1.0, 1.0)) * 57.29577951308232;
                const bool locked = angle <= std::max(w.gimbalDeg, 0.05);
                const ImU32 col = locked ? Friendly : Warn;
                list->AddCircle(s, 11.0f * dpi, col, 32, 1.8f * dpi);
                if (locked) list->AddCircleFilled(s, 3.0f * dpi, col);
                list->AddLine(ImVec2(s.x - 17.0f * dpi, s.y), ImVec2(s.x - 12.0f * dpi, s.y), col, 1.5f * dpi);
                list->AddLine(ImVec2(s.x + 12.0f * dpi, s.y), ImVec2(s.x + 17.0f * dpi, s.y), col, 1.5f * dpi);
                if (o.leadTime > 0.01)
                {
                    char t[32];
                    std::snprintf(t, sizeof t, "%.1f s", o.leadTime);
                    list->AddText(ImVec2(s.x + 14.0f * dpi, s.y + 6.0f * dpi), col, t);
                }
            }
            // Burun yönü (namlunun sabit ekseni)
            double R[9];
            Nebula::RotationMatrix(player->transform, R);
            const double nose[3] = { R[1], R[4], R[7] };
            ImVec2 n;
            if (P.Dir(nose, n))
            {
                list->AddLine(ImVec2(n.x - 6.0f * dpi, n.y), ImVec2(n.x + 6.0f * dpi, n.y), Muted, 1.2f * dpi);
                list->AddLine(ImVec2(n.x, n.y - 6.0f * dpi), ImVec2(n.x, n.y + 6.0f * dpi), Muted, 1.2f * dpi);
            }
        }
        list->PopClipRect();

        // --- Üst orta: korunan cisim, dalga, puan, ileti ---
        const EncounterDirector::Status& st = encounter.State();
        const float pad = 10.0f * dpi;
        if (encounter.Loaded())
        {
            const float w = std::min(460.0f * dpi, size.x - 40.0f * dpi), h = 2.0f * line + 30.0f * dpi;
            const ImVec2 a(origin.x + 0.5f * (size.x - w), origin.y + 46.0f * dpi), b(a.x + w, a.y + h);   // duraklat düğmesinin altı
            list->AddRectFilled(a, b, Panel, 9.0f * dpi);
            list->AddRect(a, b, Border, 9.0f * dpi);
            const Nebula::Entity* prot = scene.Find(st.protectedId);
            char t[160];
            if (prot && prot->combat)
            {
                std::snprintf(t, sizeof t, "%s  %s / %s", prot->name.c_str(), Energy(prot->combat->hull).c_str(), Energy(prot->combat->hullMax).c_str());
                list->AddText(ImVec2(a.x + pad, a.y + 7.0f * dpi), Text, t);
                const float frac = float(prot->combat->hull / std::max(prot->combat->hullMax, 1.0));
                Bar(list, ImVec2(a.x + pad, a.y + 10.0f * dpi + line), ImVec2(b.x - pad, a.y + 18.0f * dpi + line), frac,
                    frac > 0.5f ? Friendly : frac > 0.25f ? Warn : Hostile, dpi);
            }
            if (st.nextWaveIn >= 0.0 && st.wave < st.waveCount)
                std::snprintf(t, sizeof t, "Dalga %d / %d  ·  sonraki %.0f s  ·  puan %d", st.wave, st.waveCount, st.nextWaveIn, st.score);
            else
                std::snprintf(t, sizeof t, "Dalga %d / %d  ·  düşman %d  ·  puan %d", st.wave, st.waveCount, st.alive, st.score);
            list->AddText(ImVec2(a.x + pad, a.y + 22.0f * dpi + line), Muted, t);
            if (!st.banner.empty() && time < st.bannerUntil)
            {
                const ImVec2 ts = ImGui::CalcTextSize(st.banner.c_str());
                const ImVec2 ba(origin.x + 0.5f * (size.x - ts.x) - pad, b.y + 8.0f * dpi);
                list->AddRectFilled(ba, ImVec2(ba.x + ts.x + 2.0f * pad, ba.y + ts.y + 10.0f * dpi), IM_COL32(0, 0, 0, 170), 7.0f * dpi);
                list->AddText(ImVec2(ba.x + pad, ba.y + 5.0f * dpi), Warn, st.banner.c_str());
            }
        }

        // --- Alt sağ: oyuncunun silahları ---
        if (player && player->combat && !player->combat->weapons.empty())
        {
            const Nebula::CombatComponent& c = *player->combat;
            const float w = 270.0f * dpi, rowH = line + 10.0f * dpi;
            const float h = rowH * float(c.weapons.size()) + 3.0f * line + 30.0f * dpi;
            const ImVec2 a(origin.x + 0.5f * (size.x - w), origin.y + size.y - h - 34.0f * dpi), b(a.x + w, a.y + h);   // alt orta (sağ sütun pilot göstergelerinin)
            list->AddRectFilled(a, b, Panel, 9.0f * dpi);
            list->AddRect(a, b, Border, 9.0f * dpi);
            float y = a.y + 8.0f * dpi;
            char t[128];
            std::snprintf(t, sizeof t, "Dayanım  %s", Energy(c.hull).c_str());
            list->AddText(ImVec2(a.x + pad, y), Text, t);
            y += line + 2.0f * dpi;
            const float hf = float(c.hull / std::max(c.hullMax, 1.0));
            Bar(list, ImVec2(a.x + pad, y), ImVec2(b.x - pad, y + 6.0f * dpi), hf, hf > 0.5f ? Friendly : hf > 0.25f ? Warn : Hostile, dpi);
            y += 12.0f * dpi;
            for (size_t i = 0; i < c.weapons.size(); ++i)
            {
                const Nebula::WeaponSpec& wp = c.weapons[i];
                const Nebula::WeaponState* s = i < c.states.size() ? &c.states[i] : nullptr;
                const bool sel = int(i) == c.selected;
                const ImVec2 ra(a.x + 6.0f * dpi, y), rb(b.x - 6.0f * dpi, y + rowH - 2.0f * dpi);
                if (sel) list->AddRectFilled(ra, rb, IM_COL32(255, 255, 255, 40), 6.0f * dpi);
                if (sel) list->AddCircleFilled(ImVec2(ra.x + 8.0f * dpi, 0.5f * (ra.y + rb.y)), 3.0f * dpi, Accent);
                list->AddText(ImVec2(ra.x + 18.0f * dpi, ra.y + 5.0f * dpi), sel ? Text : Muted, Nebula::WeaponKindLabel(wp.kind));
                std::string right;
                if (wp.kind == Nebula::WeaponKind::Laser && s)
                {
                    char b2[48];
                    std::snprintf(b2, sizeof b2, s->overheated ? "SOĞUYOR %.0f K" : "%.0f K", s->temperature);
                    right = b2;
                }
                else if (s) right = s->ammo < 0 ? "-" : std::to_string(s->ammo);
                const ImVec2 rs = ImGui::CalcTextSize(right.c_str());
                const bool empty = s && s->ammo == 0 && wp.kind != Nebula::WeaponKind::Laser;
                list->AddText(ImVec2(rb.x - rs.x - 8.0f * dpi, ra.y + 5.0f * dpi), empty || (s && s->overheated) ? Hostile : (sel ? Text : Muted), right.c_str());
                if (wp.kind == Nebula::WeaponKind::Laser && s && sel)
                {
                    const float frac = float((s->temperature - 233.0) / std::max(wp.temperatureLimit - 233.0, 1.0));
                    Bar(list, ImVec2(ra.x + 18.0f * dpi, rb.y - 5.0f * dpi), ImVec2(rb.x - 8.0f * dpi, rb.y - 2.0f * dpi), frac,
                        s->overheated ? Hostile : frac > 0.75f ? Warn : Accent, dpi);
                }
                y += rowH;
            }
            y += 4.0f * dpi;
            const std::string aimKey = Nebula::KeyLayout::KeysText(Nebula::GameAction::AimAssist);
            list->AddText(ImVec2(a.x + pad, y), c.aimAssist ? Friendly : Muted,
                ((c.aimAssist ? "Nişan yardımı AÇIK (" : "Nişan yardımı kapalı (") + aimKey + ")").c_str());
            y += line + 2.0f * dpi;
            const std::string hint = Nebula::KeyLayout::KeysText(Nebula::GameAction::Fire) + " ateş · " + Nebula::KeyLayout::KeysText(Nebula::GameAction::CycleWeapon) + " silah · " +
                Nebula::KeyLayout::KeysText(Nebula::GameAction::NextTarget) + " / " + Nebula::KeyLayout::KeysText(Nebula::GameAction::PreviousTarget) + " hedef";
            list->AddText(ImVec2(a.x + pad, y), Muted, hint.c_str());
        }
    }
}
