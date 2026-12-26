#include "CombatHud.h"
#include "../../Engine/Control/KeyLayout.h"
#include "../../Engine/Effects/CabinLights.h"
#include "../../Engine/Vehicle/CabinWalk.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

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

        std::string Joules(double j)
        {
            char b[32];
            if (j >= 1e6) std::snprintf(b, sizeof b, "%.2f MJ", j / 1e6);
            else std::snprintf(b, sizeof b, "%.0f kJ", j / 1e3);
            return b;
        }

        ImU32 Rgb(const float c[3], int alpha)
        {
            auto ch = [](float v) { return int(std::clamp(std::pow(std::clamp(v, 0.0f, 1.0f), 1.0f / 2.2f), 0.0f, 1.0f) * 255.0f); };
            return IM_COL32(ch(c[0]), ch(c[1]), ch(c[2]), alpha);
        }
        ImU32 Alpha(ImU32 c, float a) { return (c & 0x00FFFFFFu) | (ImU32(std::clamp(a, 0.0f, 1.0f) * float((c >> 24) & 255u)) << 24); }

        // Köşeleri kesik panel: bu ekranın görsel kimliği (sol üst ve sağ alt köşe 45° kesik, üstte vurgu çizgisi).
        void CutPanel(ImDrawList* l, ImVec2 a, ImVec2 b, ImU32 fill, ImU32 edge, float dpi)
        {
            const float c = 9.0f * dpi;
            const ImVec2 p[6] = { { a.x + c, a.y }, { b.x, a.y }, { b.x, b.y - c }, { b.x - c, b.y }, { a.x, b.y }, { a.x, a.y + c } };
            l->AddConvexPolyFilled(p, 6, fill);
            l->AddPolyline(p, 6, edge, ImDrawFlags_Closed, 1.0f * dpi);
        }

        void Label(ImDrawList* l, ImVec2 at, ImU32 col, const std::string& t, float scale = 1.0f, float alignX = 0.0f)
        {
            ImFont* f = ImGui::GetFont();
            const float px = ImGui::GetFontSize() * scale;
            const ImVec2 ts = f->CalcTextSizeA(px, 1e9f, 0.0f, t.c_str());
            const ImVec2 p(at.x - alignX * ts.x, at.y);
            l->AddText(f, px, ImVec2(p.x + 1.0f, p.y + 1.0f), IM_COL32(0, 0, 0, (col >> 24) * 3 / 4), t.c_str());
            l->AddText(f, px, p, col, t.c_str());
        }

        // Silah simgeleri (vektör).
        void WeaponIcon(ImDrawList* l, ImVec2 c, float r, Nebula::WeaponKind k, ImU32 col, float t)
        {
            using W = Nebula::WeaponKind;
            switch (k)
            {
            case W::Kinetic: for (int i = -1; i <= 1; ++i) l->AddLine({ c.x + 0.5f * i * r, c.y + 0.7f * r }, { c.x + 0.5f * i * r, c.y - 0.6f * r }, col, 1.6f * t); break;
            case W::Laser: l->AddLine({ c.x, c.y + r }, { c.x, c.y - r }, col, 2.4f * t); l->AddCircle({ c.x, c.y - 0.55f * r }, 0.35f * r, col, 16, t); break;
            case W::Interceptor: l->AddTriangle({ c.x, c.y - r }, { c.x - 0.4f * r, c.y + 0.6f * r }, { c.x + 0.4f * r, c.y + 0.6f * r }, col, 1.4f * t); break;
            case W::Net: for (int i = -1; i <= 1; ++i) { l->AddLine({ c.x - r * 0.8f, c.y + i * 0.5f * r }, { c.x + r * 0.8f, c.y + i * 0.5f * r }, col, t); l->AddLine({ c.x + i * 0.5f * r, c.y - r * 0.8f }, { c.x + i * 0.5f * r, c.y + r * 0.8f }, col, t); } break;
            case W::Railgun: l->AddLine({ c.x - 0.35f * r, c.y + r }, { c.x - 0.35f * r, c.y - 0.6f * r }, col, 1.5f * t); l->AddLine({ c.x + 0.35f * r, c.y + r }, { c.x + 0.35f * r, c.y - 0.6f * r }, col, 1.5f * t); l->AddCircleFilled({ c.x, c.y - 0.8f * r }, 0.22f * r, col); break;
            case W::Plasma: l->AddCircleFilled(c, 0.45f * r, col); l->AddCircle(c, 0.85f * r, col, 20, t); break;
            case W::Swarm: for (int i = 0; i < 5; ++i) { const float a = 1.2566f * i - 1.5708f; l->AddCircleFilled({ c.x + 0.65f * r * std::cos(a), c.y + 0.65f * r * std::sin(a) }, 0.2f * r, col); } break;
            case W::Emp: l->AddLine({ c.x + 0.25f * r, c.y - r }, { c.x - 0.35f * r, c.y + 0.1f * r }, col, 1.8f * t); l->AddLine({ c.x - 0.35f * r, c.y + 0.1f * r }, { c.x + 0.35f * r, c.y - 0.1f * r }, col, 1.8f * t); l->AddLine({ c.x + 0.35f * r, c.y - 0.1f * r }, { c.x - 0.25f * r, c.y + r }, col, 1.8f * t); break;
            default: for (int i = 1; i <= 3; ++i) l->AddCircle(c, 0.32f * r * i, col, 24, t); break;
            }
        }
        void AbilityIcon(ImDrawList* l, ImVec2 c, float r, int k, ImU32 col, float t)
        {
            if (k == 0) { l->AddCircle(c, 0.9f * r, col, 6, 1.6f * t); l->AddCircle(c, 0.45f * r, col, 6, t); }
            else if (k == 1) for (int i = 0; i < 8; ++i) { const float a = 0.7854f * i; l->AddLine({ c.x + 0.3f * r * std::cos(a), c.y + 0.3f * r * std::sin(a) }, { c.x + 0.95f * r * std::cos(a), c.y + 0.95f * r * std::sin(a) }, col, 1.4f * t); }
            else if (k == 2) { l->AddCircleFilled({ c.x - 0.4f * r, c.y + 0.2f * r }, 0.4f * r, Alpha(col, 0.7f)); l->AddCircleFilled({ c.x + 0.4f * r, c.y + 0.2f * r }, 0.4f * r, Alpha(col, 0.7f)); l->AddCircleFilled({ c.x, c.y - 0.2f * r }, 0.5f * r, col); }
            else for (int i = 1; i <= 3; ++i) l->PathArcTo({ c.x, c.y + 0.6f * r }, 0.45f * r * i, -2.36f, -0.785f, 12), l->PathStroke(col, 0, 1.5f * t);
        }
    }

    void SetCabinHud(CombatHudInput& in, bool cockpitView)
    {
        const Nebula::Entity* e = in.scene ? in.scene->Find(in.player) : nullptr;
        if (!cockpitView || !e || !e->cabin || !e->cabin->initialized) return;
        using KL = Nebula::GameAction;
        const Nebula::CabinComponent& c = *e->cabin;
        in.inside = true;
        in.away = !Nebula::CabinWalk::Piloting(*e);
        const std::string use = Nebula::KeyLayout::KeysText(KL::CabinUse), lights = Nebula::KeyLayout::KeysText(KL::CabinLights);
        const std::string light = "   ·   " + lights + ": ışık (" + Nebula::CabinLights::ModeName(c.lightMode) + ")";
        const std::string view = c.roomMin[0] < c.roomMax[0] ? "   ·   " + Nebula::KeyLayout::KeysText(KL::CabinView) + (c.thirdPerson ? ": gözünden bak" : ": arkadan bak") : "";
        if (Nebula::CabinWalk::AtConsole(c))
            in.cabinHint = Nebula::KeyLayout::KeysText(KL::NoseDown) + " / " + Nebula::KeyLayout::KeysText(KL::NoseUp) + ": raket   ·   "
                + Nebula::KeyLayout::KeysText(KL::Fire) + ": başla / güçlü vuruş (basılı tut)   ·   " + use + ": kalk";
        else if (c.seat >= 0) in.cabinHint = use + ": kalk" + light + view;
        else if (const int s = Nebula::CabinWalk::SeatInReach(c); s >= 0) in.cabinHint = use + ": otur (" + c.seats[size_t(s)].name + ")" + light + view;
        else in.cabinHint = "W A S D: yürü   ·   Q E: dön" + light + view;
    }

    void DrawCombatHud(ImDrawList* list, ImVec2 origin, ImVec2 size, const CombatHudInput& in, CombatHudState& state)
    {
        using Nebula::CombatSystem;
        const Nebula::Scene& scene = *in.scene;
        const FrameContext& frame = *in.frame;
        const float dpi = in.dpi;
        state.hovering = false;
        if (frame.orthographic || size.x < 2.0f) return;
        const Projector P{ frame, origin, size, std::tan(0.5 * frame.fovYRadians) * frame.aspect, std::tan(0.5 * frame.fovYRadians) };
        const Nebula::Entity* player = scene.Find(in.player);
        if (player && (!player->combat || !player->active)) player = nullptr;
        const Nebula::CombatComponent* pc = player ? &*player->combat : nullptr;
        const EncounterDirector::Status& st = in.encounter->State();
        const float line = ImGui::GetTextLineHeight();
        const double time = in.time;
        const float blink = 0.5f + 0.5f * float(std::sin(time * 9.0));
        const bool jammed = pc && pc->jammedFor > 0.0, stunned = pc && pc->stunnedFor > 0.0;
        // Karıştırma bozulması: göstergeler belirlenimci küçük sıçrama yapar.
        const float glitch = jammed ? 4.0f * dpi * float(std::sin(std::floor(time * 14.0) * 12.9898)) : 0.0f;
        Nebula::VehicleObservation o;
        if (pc) in.combat->Observe(scene, *player, o);

        // --- Ekran parlaması ve hasar kızarması ---
        if (in.feedback)
        {
            const float flash = in.feedback->Flash(), hurt = in.feedback->Damage();
            if (flash > 0.01f)
                list->AddRectFilled(origin, { origin.x + size.x, origin.y + size.y }, Alpha(Rgb(in.feedback->FlashColor(), 255), 0.55f * flash));
            const float hullLow = pc && pc->hull < 0.3 * pc->hullMax ? 0.25f + 0.2f * blink : 0.0f;
            const float edge = std::max(0.75f * hurt, hullLow);
            if (edge > 0.01f)
            {
                const ImU32 red = IM_COL32(200, 20, 10, int(200 * edge)), none = IM_COL32(200, 20, 10, 0);
                const float w = 0.16f * size.x, h = 0.2f * size.y;
                const ImVec2 b(origin.x + size.x, origin.y + size.y);
                list->AddRectFilledMultiColor(origin, { origin.x + w, b.y }, red, none, none, red);
                list->AddRectFilledMultiColor({ b.x - w, origin.y }, b, none, red, red, none);
                list->AddRectFilledMultiColor(origin, { b.x, origin.y + h }, red, red, none, none);
                list->AddRectFilledMultiColor({ origin.x, b.y - h }, b, none, none, red, red);
            }
        }

        if (!in.cabinHint.empty())
        {
            Label(list, { origin.x + 0.5f * size.x, origin.y + size.y - 1.6f * line }, Alpha(Text, 0.75f), in.cabinHint, 0.95f, 0.5f);
            // Kaptan koltuğu boşken saldırı uyarısı
            if (in.away && pc && time - pc->lastHitTime < 4.0)
                Label(list, { origin.x + 0.5f * size.x, origin.y + 0.2f * size.y }, Alpha(Hostile, 0.5f + 0.5f * blink), "SALDIRI ALTINDASIN: KAPTAN KOLTUĞUNA DÖN", 1.5f, 0.5f);
        }

        // --- Sahne içi ---
        list->PushClipRect(origin, { origin.x + size.x, origin.y + size.y }, true);
        // Hız çizgileri: korunan istasyonun çerçevesinde duran KURGU toz taneleri (uzayda görünür toz yoktur; yalnız hız algısı).
        // Taneler 40 m'lik ızgaranın karma (hash) ile kaydırılmış köşeleridir; çizgi, 50 ms'lik göreli yer değiştirmedir.
        // Araç içinde çizilmez: arayüz çizgisi kabin duvarlarının önüne düşerdi.
        if (const Nebula::Entity* ref = scene.Find(st.protectedId); !in.inside && ref && ref->rigidBody && player && player->rigidBody && in.feedback && in.feedback->cameraEffects)
        {
            double rel[3], v[3], speed = 0.0;
            const double pp[3] = { player->transform.position.x - ref->transform.position.x, player->transform.position.y - ref->transform.position.y, player->transform.position.z - ref->transform.position.z };
            for (int k = 0; k < 3; ++k) { v[k] = player->rigidBody->velocity[k] - ref->rigidBody->velocity[k]; speed += v[k] * v[k]; }
            speed = std::sqrt(speed);
            const float strength = float(std::clamp((speed - 4.0) / 40.0, 0.0, 1.0));
            constexpr double Cell = 40.0, Reach = 120.0;
            if (strength > 0.0f)
                for (int n = 0; n < 6 * 6 * 6; ++n)
                {
                    const int off[3] = { n % 6 - 3, n / 6 % 6 - 3, n / 36 - 3 };
                    int64_t c[3];
                    for (int k = 0; k < 3; ++k) c[k] = int64_t(std::floor(pp[k] / Cell)) + off[k];
                    uint64_t h = uint64_t(c[0]) * 73856093ull ^ uint64_t(c[1]) * 19349663ull ^ uint64_t(c[2]) * 83492791ull;
                    double d2 = 0.0;
                    for (int k = 0; k < 3; ++k)
                    {
                        h = (h ^ (h >> 31)) * 0x9E3779B97F4A7C15ull;
                        rel[k] = (double(c[k]) + double(h >> 40) / double(1 << 24)) * Cell - pp[k];
                        d2 += rel[k] * rel[k];
                    }
                    const double dist = std::sqrt(d2);
                    if (dist > Reach || dist < 9.0) continue;   // araca yakın tane gövdenin üstüne çizilmez
                    const double a[3] = { player->transform.position.x + rel[0], player->transform.position.y + rel[1], player->transform.position.z + rel[2] };
                    const double b[3] = { a[0] + 0.05 * v[0], a[1] + 0.05 * v[1], a[2] + 0.05 * v[2] };
                    ImVec2 sa, sb;
                    if (!P.Point(a, sa) || !P.Point(b, sb)) continue;
                    list->AddLine(sa, sb, IM_COL32(190, 220, 255, int(110.0f * strength * float(1.0 - dist / Reach))), 1.2f * dpi);
                }
        }
        for (const CombatSystem::Projectile& p : in.combat->Projectiles())
        {
            if (in.away || !p.alive || p.debris) continue;   // enkaz sahnede çizilir (derinlik sınamalı); arayüz noktası aracın üstünde görünürdü
            ImVec2 s;
            if (!P.Point(p.x, s)) continue;
            if (pc && p.team != pc->team && p.target == in.player && !p.enemyDecoyed)
            {
                // Oyuncuya gelen güdümlü mermi: yanıp sönen baklava.
                const float r = (7.0f + 3.0f * blink) * dpi;
                list->AddQuad({ s.x, s.y - r }, { s.x + r, s.y }, { s.x, s.y + r }, { s.x - r, s.y }, Hostile, 2.0f * dpi);
                Label(list, { s.x + r + 3.0f * dpi, s.y - 0.5f * line }, Hostile, "FÜZE");
            }
        }
        int hostile = 0, arrows = 0;
        const ImVec2 mid(origin.x + 0.5f * size.x, origin.y + 0.5f * size.y);
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.combat || e.id == in.player || e.combat->destroyed) continue;
            const bool enemy = e.combat->team == 2;
            if (enemy && !e.combat->disabled) ++hostile;
            if (in.away) continue;
            double x[3];
            Pos(e, x);
            const double d[3] = { x[0] - frame.origin.x, x[1] - frame.origin.y, x[2] - frame.origin.z };
            const double dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            ImVec2 s;
            const bool front = P.Point(x, s);
            const bool on = front && s.x > origin.x && s.y > origin.y && s.x < origin.x + size.x && s.y < origin.y + size.y;
            if (!on)
            {
                // Ekran dışındaki düşman: ortadaki halkada yön oku.
                if (!enemy || e.combat->disabled || !pc || arrows >= 6 || dist > 6000.0) continue;
                ++arrows;
                double c[2];
                for (int r = 0; r < 2; ++r) c[r] = frame.view.At(r, 0) * d[0] + frame.view.At(r, 1) * d[1] + frame.view.At(r, 2) * d[2];
                const double n = std::max(std::sqrt(c[0] * c[0] + c[1] * c[1]), 1e-6);
                const ImVec2 u(float(c[0] / n), float(-c[1] / n));
                const float R = 0.3f * size.y, k = 9.0f * dpi;
                const ImVec2 t(mid.x + u.x * R, mid.y + u.y * R);
                list->AddTriangleFilled({ t.x + u.x * k, t.y + u.y * k }, { t.x - u.y * 0.6f * k, t.y + u.x * 0.6f * k }, { t.x + u.y * 0.6f * k, t.y - u.x * 0.6f * k },
                    Alpha(Hostile, e.id == in.target ? 1.0f : 0.55f));
                continue;
            }
            const float raw = P.Radius(CombatSystem::BoundingRadius(e), dist), r = std::clamp(raw, 9.0f * dpi, 160.0f * dpi);
            const ImU32 col = enemy ? (e.combat->disabled ? Muted : Hostile) : Friendly;
            s.x += glitch;
            if (e.id == in.target) Brackets(list, s, (r + 4.0f * dpi) * (1.0f + 0.06f * blink), IM_COL32(255, 255, 255, 255), dpi);
            else if (enemy) Brackets(list, s, r, col, dpi);
            if (e.combat->rank >= 1 && enemy)
                for (int k = 0; k < e.combat->rank; ++k)
                    list->AddTriangleFilled({ s.x - r + 9.0f * dpi * k, s.y - r - 4.0f * dpi }, { s.x - r + 9.0f * dpi * k + 7.0f * dpi, s.y - r - 4.0f * dpi },
                        { s.x - r + 9.0f * dpi * k + 3.5f * dpi, s.y - r - 10.0f * dpi }, Warn);
            if (e.combat->captured) list->AddText({ s.x + r + 4.0f * dpi, s.y - 0.5f * line }, Accent, "AĞDA");
            else if (e.combat->stunnedFor > 0.0) list->AddText({ s.x + r + 4.0f * dpi, s.y - 0.5f * line }, Accent, "SİSTEM KAPALI");
        }
        // Nişan halkası: seçili silahın vuruş yönü (atış yerinden sonsuza; taret konisi içindeyse dolu).
        if (pc && !in.away)
        {
            double R[9];
            Nebula::RotationMatrix(player->transform, R);
            const double nose[3] = { R[1], R[4], R[7] };
            ImVec2 s;
            if (o.hasLead && !stunned && !pc->weapons.empty() && P.Dir(o.leadDirection, s))
            {
                const Nebula::WeaponSpec& w = pc->weapons[size_t(std::clamp(o.weapon, 0, int(pc->weapons.size()) - 1))];
                const double c = nose[0] * o.leadDirection[0] + nose[1] * o.leadDirection[1] + nose[2] * o.leadDirection[2];
                const bool locked = std::acos(std::clamp(c, -1.0, 1.0)) * 57.29577951308232 <= std::max(w.gimbalDeg, 0.05);
                const ImU32 col = locked ? Friendly : Warn;
                s.x += glitch;
                list->AddCircle(s, 11.0f * dpi, col, 32, 1.8f * dpi);
                if (locked) list->AddCircleFilled(s, 3.0f * dpi, col);
                for (int k = 0; k < 4; ++k)
                {
                    const float a = 1.5708f * k + (locked ? 0.0f : float(time)), ca = std::cos(a), sa = std::sin(a);
                    list->AddLine({ s.x + 12.0f * dpi * ca, s.y + 12.0f * dpi * sa }, { s.x + 17.0f * dpi * ca, s.y + 17.0f * dpi * sa }, col, 1.5f * dpi);
                }
                if (locked) Label(list, { s.x + 20.0f * dpi, s.y - line - 2.0f * dpi }, col, "KİLİT", 0.85f);
                if (o.leadTime > 0.01)
                {
                    char t[32];
                    std::snprintf(t, sizeof t, "%.1f s", o.leadTime);
                    list->AddText({ s.x + 20.0f * dpi, s.y }, col, t);
                }
            }
            ImVec2 n;
            if (P.Dir(nose, n))
            {
                list->AddLine({ n.x - 6.0f * dpi, n.y }, { n.x + 6.0f * dpi, n.y }, Muted, 1.2f * dpi);
                list->AddLine({ n.x, n.y - 6.0f * dpi }, { n.x, n.y + 6.0f * dpi }, Muted, 1.2f * dpi);
            }
        }
        if (jammed)
            for (int k = 0; k < 14; ++k)
            {
                // Karıştırma: rastgele yatay parazit bantları (kare zamanından belirlenimci).
                const float h = float(std::fabs(std::sin(std::floor(time * 18.0) * 3.7 + k * 7.31)));
                const float y = origin.y + size.y * float(std::fabs(std::sin(std::floor(time * 18.0) * 1.3 + k * 2.17)));
                list->AddRectFilled({ origin.x, y }, { origin.x + size.x, y + (1.0f + 3.0f * h) * dpi }, IM_COL32(120, 230, 255, int(26 * h)));
            }
        list->PopClipRect();

        const float pad = 10.0f * dpi;
        // --- Üst orta: korunan cisim, dalga, puan ---
        float topY = origin.y + 46.0f * dpi;   // duraklat düğmesinin altı
        if (in.encounter->Loaded())
        {
            const float w = std::min(480.0f * dpi, size.x - 40.0f * dpi), h = 2.0f * line + 30.0f * dpi;
            const ImVec2 a(mid.x - 0.5f * w, topY), b(a.x + w, a.y + h);
            CutPanel(list, a, b, Panel, Border, dpi);
            char t[200];
            const Nebula::Entity* prot = scene.Find(st.protectedId);
            if (prot && prot->combat)
            {
                std::snprintf(t, sizeof t, "%s  %s / %s", prot->name.c_str(), Joules(prot->combat->hull).c_str(), Joules(prot->combat->hullMax).c_str());
                list->AddText({ a.x + pad, a.y + 7.0f * dpi }, Text, t);
                const float frac = float(prot->combat->hull / std::max(prot->combat->hullMax, 1.0));
                Bar(list, { a.x + pad, a.y + 10.0f * dpi + line }, { b.x - pad, a.y + 18.0f * dpi + line }, frac, frac > 0.5f ? Friendly : frac > 0.25f ? Warn : Hostile, dpi);
            }
            // Puan sayacı: hedefe üstel yaklaşır, artınca büyür.
            if (st.score != state.lastScore) { state.scorePulse = st.score > state.lastScore ? 1.0f : 0.0f; state.lastScore = st.score; }
            state.shownScore += (float(st.score) - state.shownScore) * (1.0f - std::exp(-in.dt * 7.0f));
            if (std::fabs(float(st.score) - state.shownScore) < 0.6f) state.shownScore = float(st.score);
            state.scorePulse *= std::exp(-in.dt * 5.0f);
            std::snprintf(t, sizeof t, "%d", int(std::lround(state.shownScore)));
            Label(list, { b.x - pad, a.y + 5.0f * dpi }, state.scorePulse > 0.05f ? Warn : Text, t, 1.15f + 0.35f * state.scorePulse, 1.0f);
            std::string waves = st.endless ? "Sonsuz nöbet  ·  dalga " + std::to_string(st.wave) : "Dalga " + std::to_string(st.wave) + " / " + std::to_string(st.waveCount);
            if (st.nextWaveIn >= 0.0) std::snprintf(t, sizeof t, "%s  ·  sonraki %.0f s", waves.c_str(), st.nextWaveIn);
            else std::snprintf(t, sizeof t, "%s  ·  düşman %d", waves.c_str(), st.alive);
            list->AddText({ a.x + pad, a.y + 22.0f * dpi + line }, Muted, t);
            if (st.dronesMax > 0)
            {
                if (st.nextDroneIn >= 0.0) std::snprintf(t, sizeof t, "Refakatçi %d / %d  (%.0f s)", st.drones, st.dronesMax, st.nextDroneIn);
                else std::snprintf(t, sizeof t, "Refakatçi %d / %d", st.drones, st.dronesMax);
                Label(list, { b.x - pad, a.y + 22.0f * dpi + line }, Friendly, t, 1.0f, 1.0f);
            }
            topY = b.y + 8.0f * dpi;
            // Komuta gemisi
            const Nebula::Entity* boss = scene.Find(st.bossId);
            if (boss && boss->active && boss->combat && !boss->combat->destroyed)
            {
                const ImVec2 ba(mid.x - 0.5f * w, topY), bb(ba.x + w, topY + line + 24.0f * dpi);
                CutPanel(list, ba, bb, IM_COL32(40, 8, 8, 200), Alpha(Hostile, 0.6f), dpi);
                Label(list, { ba.x + pad, ba.y + 4.0f * dpi }, Hostile, "KOMUTA GEMİSİ  ·  " + boss->name);
                const float y = ba.y + 7.0f * dpi + line;
                if (boss->combat->shieldMax > 0.0) Bar(list, { ba.x + pad, y }, { bb.x - pad, y + 4.0f * dpi }, float(boss->combat->shield / boss->combat->shieldMax), Accent, dpi);
                Bar(list, { ba.x + pad, y + 6.0f * dpi }, { bb.x - pad, y + 12.0f * dpi }, float(boss->combat->hull / std::max(boss->combat->hullMax, 1.0)), Hostile, dpi);
                topY = bb.y + 6.0f * dpi;
            }
            if (st.objective >= 0 && st.objective < int(in.encounter->Objectives().size()))
            {
                const EncounterDirector::Objective& ob = in.encounter->Objectives()[size_t(st.objective)];
                std::string text = "HEDEF " + std::to_string(st.objective + 1) + "/" + std::to_string(in.encounter->Objectives().size()) + "  " + ob.label;
                if (ob.type == EncounterDirector::ObjectiveType::Supply) text += ob.loaded ? "  (teslim et: " + ob.target + ")" : "  (yükü al: " + ob.from + ")";
                const std::string goal = ob.type == EncounterDirector::ObjectiveType::Supply && !ob.loaded ? ob.from : ob.target;
                if (ob.type == EncounterDirector::ObjectiveType::Kills) text += "  " + std::to_string(int(ob.progress)) + " / " + std::to_string(ob.count);
                else if (player)
                    for (const Nebula::Entity& e : scene.Entities())
                        if (e.name == goal)
                        {
                            double x[3], y[3];
                            Pos(e, x); Pos(*player, y);
                            const double dd = std::sqrt((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]) + (x[2] - y[2]) * (x[2] - y[2]));
                            std::snprintf(t, sizeof t, dd >= 1000.0 ? "  ·  %.1f km" : "  ·  %.0f m", dd >= 1000.0 ? dd / 1000.0 : dd);
                            text += t;
                            ImVec2 s;
                            if (P.Point(x, s))
                            {
                                const float k = 10.0f * dpi;
                                list->AddQuad({ s.x, s.y - k }, { s.x + k, s.y }, { s.x, s.y + k }, { s.x - k, s.y }, Accent, 1.8f * dpi);
                            }
                            break;
                        }
                const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
                const ImVec2 oa(mid.x - 0.5f * ts.x - pad, topY), ob2(oa.x + ts.x + 2.0f * pad, topY + line + 14.0f * dpi);
                CutPanel(list, oa, ob2, Panel, Alpha(Accent, 0.6f), dpi);
                list->AddText({ oa.x + pad, oa.y + 4.0f * dpi }, Text, text.c_str());
                if (ob.hold > 0.0) Bar(list, { oa.x + pad, ob2.y - 6.0f * dpi }, { ob2.x - pad, ob2.y - 3.0f * dpi }, float(ob.progress / ob.hold), Accent, dpi);
                topY = ob2.y + 6.0f * dpi;
            }
            if (!st.banner.empty() && time < st.bannerUntil)
            {
                const ImVec2 ts = ImGui::CalcTextSize(st.banner.c_str());
                const ImVec2 ba(mid.x - 0.5f * ts.x - pad, topY);
                CutPanel(list, ba, { ba.x + ts.x + 2.0f * pad, ba.y + ts.y + 10.0f * dpi }, IM_COL32(0, 0, 0, 170), Alpha(Warn, 0.5f), dpi);
                list->AddText({ ba.x + pad, ba.y + 5.0f * dpi }, Warn, st.banner.c_str());
                topY = ba.y + ts.y + 16.0f * dpi;
            }
        }

        // --- Uyarılar (yanıp söner) ---
        if (pc)
        {
            std::vector<std::pair<std::string, ImU32>> warnings;
            if (stunned) { char t[64]; std::snprintf(t, sizeof t, "EMP: SİSTEMLER KAPALI  %.1f s", pc->stunnedFor); warnings.push_back({ t, Accent }); }
            if (o.incomingGuided > 0) warnings.push_back({ "GÜDÜMLÜ MERMİ x" + std::to_string(o.incomingGuided) + "  ·  " + Nebula::KeyLayout::KeysText(Nebula::GameAction::Flare) + ": FLARE", Hostile });
            if (jammed) warnings.push_back({ "SİNYAL KARIŞTIRILIYOR", Accent });
            if (pc->hull < 0.3 * pc->hullMax) warnings.push_back({ "GÖVDE KRİTİK: İSTASYONA YANAŞ", Hostile });
            if (pc->shieldMax > 0.0 && pc->shield <= 0.0) warnings.push_back({ "KALKAN DÜŞTÜ", Warn });
            if (pc->energyMax > 0.0 && pc->energy < 0.12 * pc->energyMax) warnings.push_back({ "ENERJİ DÜŞÜK", Warn });
            float y = origin.y + 0.62f * size.y;
            for (const auto& [text, col] : warnings) { Label(list, { mid.x, y }, Alpha(col, 0.45f + 0.55f * blink), text, 1.1f, 0.5f); y += 1.35f * line; }
        }

        // --- İmha bildirimi, madalya, seri (ortanın sağı) ---
        {
            const float x0 = mid.x + 0.17f * size.x;
            float y = origin.y + 0.36f * size.y;
            int shown = 0;
            for (size_t i = st.feed.size(); i-- > 0 && shown < 5;)
            {
                const EncounterDirector::Feed& f = st.feed[i];
                const float age = float(time - f.time);
                if (age > 3.6f || age < 0.0f) continue;
                ++shown;
                const float in01 = std::clamp(age / 0.16f, 0.0f, 1.0f), alpha = std::min(in01, std::clamp((3.6f - age) / 0.7f, 0.0f, 1.0f));
                const float x = x0 + (1.0f - in01) * (1.0f - in01) * 60.0f * dpi;
                const float h = f.medal ? line + 8.0f * dpi : 1.9f * line + 12.0f * dpi;
                float rgb[3];
                Nebula::WeaponColor(f.weapon, rgb);
                const ImU32 col = f.medal ? Warn : Rgb(rgb, 255);
                const float w = 250.0f * dpi;
                CutPanel(list, { x, y }, { x + w, y + h }, Alpha(Panel, alpha), Alpha(col, 0.55f * alpha), dpi);
                list->AddRectFilled({ x, y + 9.0f * dpi }, { x + 3.0f * dpi, y + h }, Alpha(col, alpha));
                char pts[24] = "";
                if (f.points) std::snprintf(pts, sizeof pts, "%+d", f.points);
                if (f.medal) Label(list, { x + 12.0f * dpi, y + 4.0f * dpi }, Alpha(Warn, alpha), f.text);
                else
                {
                    WeaponIcon(list, { x + 22.0f * dpi, y + 0.5f * h }, 10.0f * dpi, f.weapon, Alpha(col, alpha), dpi);
                    Label(list, { x + 42.0f * dpi, y + 4.0f * dpi }, Alpha(Text, alpha), f.text);
                    Label(list, { x + 42.0f * dpi, y + 5.0f * dpi + line }, Alpha(Hostile, alpha), f.detail, 0.85f);
                }
                Label(list, { x + w - 10.0f * dpi, y + 4.0f * dpi }, Alpha(Text, alpha), pts, 1.0f + 0.5f * (1.0f - in01), 1.0f);
                y += h + 5.0f * dpi;
            }
            // Son imha: ekranın üst ortasında büyük duyuru; puan ayrıca imha yerinden yükselir.
            const EncounterDirector::Feed* last = nullptr;
            for (const EncounterDirector::Feed& f : st.feed)
            {
                if (f.medal) continue;
                const float age = float(time - f.time);
                if (age < 0.0f) continue;
                if (age < 2.4f) last = &f;
                const Nebula::Entity* anchor = scene.Find(st.protectedId);
                if (!f.hasAt || !anchor || age > 1.8f) continue;
                double w[3];
                Pos(*anchor, w);
                for (int k = 0; k < 3; ++k) w[k] += f.at[k];
                ImVec2 s;
                if (!P.Point(w, s)) continue;
                char pts[24];
                std::snprintf(pts, sizeof pts, "%+d", f.points);
                Label(list, { s.x, s.y - (34.0f + 46.0f * age) * dpi }, Alpha(Warn, std::clamp((1.8f - age) / 0.6f, 0.0f, 1.0f)), pts, 1.9f, 0.5f);
            }
            if (last)
            {
                const float age = float(time - last->time), punch = std::exp(-age / 0.09f);
                const float a = std::min(std::clamp(age / 0.06f, 0.0f, 1.0f), std::clamp((2.4f - age) / 0.5f, 0.0f, 1.0f));
                const std::string verb = last->detail.rfind("YAKALANDI", 0) == 0 ? "YAKALANDI" : last->detail.rfind("ETKİSİZ", 0) == 0 ? "ETKİSİZ" : "İMHA EDİLDİ";
                char pts[24];
                std::snprintf(pts, sizeof pts, "   %+d", last->points);
                const float y1 = origin.y + 0.205f * size.y;
                Label(list, { mid.x, y1 - 0.6f * punch * line }, Alpha(Hostile, a), last->text + "  " + verb, 1.9f + 1.0f * punch, 0.5f);
                Label(list, { mid.x, y1 + 2.2f * line }, Alpha(Warn, a), pts, 1.5f, 0.5f);
            }
            if (st.combo >= 2 && time < st.comboUntil)
            {
                char t[48], m[24];
                std::snprintf(t, sizeof t, "%dx SERİ", st.combo);
                std::snprintf(m, sizeof m, "puan x%.2f", st.multiplier);
                const float since = float(EncounterDirector::ComboWindow - (st.comboUntil - time)), punch = std::exp(-std::max(since, 0.0f) / 0.12f);
                const ImVec2 a(x0, origin.y + 0.36f * size.y - 4.6f * line);
                Label(list, { a.x, a.y - 0.5f * punch * line }, Warn, t, 2.4f + 1.2f * punch);
                Label(list, { a.x, a.y + 2.7f * line }, Text, m, 1.0f);
                Bar(list, { a.x, a.y + 4.0f * line }, { a.x + 210.0f * dpi, a.y + 4.0f * line + 6.0f * dpi }, float((st.comboUntil - time) / EncounterDirector::ComboWindow), Warn, dpi);
            }
        }

        // --- Telsiz ---
        if (time < st.radioUntil)
        {
            const std::string text = st.radioFrom + ": " + st.radio;
            const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
            const ImVec2 a(mid.x - 0.5f * ts.x - 26.0f * dpi, origin.y + 0.70f * size.y), b(a.x + ts.x + 52.0f * dpi, a.y + ts.y + 12.0f * dpi);
            CutPanel(list, a, b, Panel, Alpha(Friendly, 0.5f), dpi);
            for (int k = 0; k < 4; ++k)
            {
                const float h = (3.0f + 5.0f * float(std::fabs(std::sin(time * (9.0 + 3.0 * k) + k)))) * dpi;
                list->AddRectFilled({ a.x + (10.0f + 4.0f * k) * dpi, 0.5f * (a.y + b.y) - h }, { a.x + (12.0f + 4.0f * k) * dpi, 0.5f * (a.y + b.y) + h }, Friendly);
            }
            list->AddText({ a.x + 32.0f * dpi, a.y + 6.0f * dpi }, Text, text.c_str());
        }
        if (!pc) return;
        if (in.inside)
        {
            if (st.stationIndex >= 0 && st.stationIndex < int(in.encounter->Stations().size()))
                Label(list, { mid.x, origin.y + size.y - 3.2f * line }, Friendly,
                    in.encounter->Stations()[size_t(st.stationIndex)].entity + (st.serving ? "  ·  YENİLENİYOR" : "  ·  bağlantı kuruldu"), 1.0f, 0.5f);
            return;   // göstergeler kabindeki ekranlarda (UI/CabinDisplays)
        }

        // --- Alt orta: konsol (göstergeler | silahlar | yetenekler). Kokpitte gösterge panelinin üstüne oturur. ---
        const bool full = pc->energyMax > 0.0;
        const float slot = 46.0f * dpi, gap = 5.0f * dpi, gauges = 190.0f * dpi;
        const int nw = int(pc->weapons.size());
        int na = 0;
        for (const Nebula::AbilitySpec& s : pc->abilities) na += s.available ? 1 : 0;
        const float width = gauges + nw * (slot + gap) + (na ? na * (slot + gap) + 14.0f * dpi : 0.0f) + 3.0f * pad;
        const float height = slot + 2.0f * line + 22.0f * dpi;
        const ImVec2 a(mid.x - 0.5f * width + glitch, origin.y + size.y - height - 30.0f * dpi), b(a.x + width, a.y + height);
        CutPanel(list, a, b, Panel, stunned ? Accent : Border, dpi);
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const auto hot = [&](ImVec2 p, ImVec2 q) {
            const bool h = in.interactive && mouse.x >= p.x && mouse.x < q.x && mouse.y >= p.y && mouse.y < q.y;
            state.hovering = state.hovering || h;
            return h;
        };
        const bool click = in.interactive && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        const float dim = stunned ? 0.35f + 0.2f * blink : 1.0f;
        // Göstergeler
        {
            float y = a.y + 9.0f * dpi;
            const float x = a.x + pad, xb = a.x + gauges;
            auto gauge = [&](const char* name, double v, double m, ImU32 col) {
                Label(list, { x, y - 0.12f * line }, Alpha(Muted, dim), name, 0.82f);
                char t[24];
                std::snprintf(t, sizeof t, "%.0f%%", 100.0 * v / std::max(m, 1e-9));
                Bar(list, { x + 58.0f * dpi, y + 2.0f * dpi }, { xb - 36.0f * dpi, y + 9.0f * dpi }, float(v / std::max(m, 1e-9)), Alpha(col, dim), dpi);
                Label(list, { xb, y - 0.12f * line }, Alpha(Text, dim), t, 0.82f, 1.0f);
                y += 0.95f * line + 3.0f * dpi;
            };
            if (pc->shieldMax > 0.0) gauge("KALKAN", pc->shield, pc->shieldMax, Accent);
            const double hf = pc->hull / std::max(pc->hullMax, 1.0);
            gauge("GÖVDE", pc->hull, pc->hullMax, hf > 0.5 ? Friendly : hf > 0.25 ? Warn : Hostile);
            if (full) gauge("ENERJİ", pc->energy, pc->energyMax, IM_COL32(255, 210, 90, 255));
            // İstasyona göre hız ve gaz
            double speed = 0.0;
            const Nebula::Entity* ref = scene.Find(st.protectedId);
            if (ref && ref->rigidBody && player->rigidBody)
                for (int k = 0; k < 3; ++k) { const double v = player->rigidBody->velocity[k] - ref->rigidBody->velocity[k]; speed += v * v; }
            char t[64];
            std::snprintf(t, sizeof t, "%.1f m/s", std::sqrt(speed));
            Label(list, { x, y }, Alpha(Text, dim), t, 1.05f);
            if (player->vehicle)
            {
                std::snprintf(t, sizeof t, "gaz %.0f%%", 100.0 * player->vehicle->state.throttle);
                Label(list, { xb, y }, Alpha(Muted, dim), t, 0.85f, 1.0f);
            }
        }
        // Silah yuvaları
        float x = a.x + gauges + pad;
        const float sy = a.y + 9.0f * dpi;
        int tip = -1;
        for (int i = 0; i < nw; ++i, x += slot + gap)
        {
            const Nebula::WeaponSpec& w = pc->weapons[size_t(i)];
            const Nebula::WeaponState* s = size_t(i) < pc->states.size() ? &pc->states[size_t(i)] : nullptr;
            const ImVec2 p(x, sy), q(x + slot, sy + slot);
            const bool sel = i == pc->selected, h = hot(p, q);
            float rgb[3];
            Nebula::WeaponColor(w.kind, rgb);
            const ImU32 col = Rgb(rgb, 255);
            const bool empty = s && ((s->ammo == 0 && w.kind != Nebula::WeaponKind::Laser) || s->overheated || (full && pc->energy < w.energyCost && w.kind != Nebula::WeaponKind::Laser));
            CutPanel(list, p, q, sel ? Alpha(col, 0.28f) : IM_COL32(255, 255, 255, h ? 34 : 14), sel ? col : Border, dpi);
            WeaponIcon(list, { x + 0.5f * slot, sy + 0.42f * slot }, 0.25f * slot, w.kind, Alpha(empty ? Hostile : col, dim), dpi);
            char t[24] = "";
            float ready = 1.0f;
            if (w.kind == Nebula::WeaponKind::Laser && s) { std::snprintf(t, sizeof t, "%.0f K", s->temperature); }
            else if (s && s->ammo >= 0 && w.ammo > 0) std::snprintf(t, sizeof t, "%d", s->ammo);
            else if (w.energyCost > 0.0) std::snprintf(t, sizeof t, "%.0f EN", w.energyCost);
            if (s && w.interval > 0.25) ready = 1.0f - float(std::clamp(s->ready / w.interval, 0.0, 1.0));
            Label(list, { x + 0.5f * slot, q.y - 0.95f * line }, Alpha(empty ? Hostile : Text, dim), t, 0.78f, 0.5f);
            if (ready < 1.0f) list->AddRectFilled({ p.x, q.y - 3.0f * dpi }, { p.x + ready * slot, q.y }, col);
            if (h) tip = i;
            if (h && click) state.ui.selectWeapon = i;
        }
        // Yetenek yuvaları
        static const Nebula::GameAction keys[4] = { Nebula::GameAction::Absorber, Nebula::GameAction::Flare, Nebula::GameAction::Smoke, Nebula::GameAction::Jammer };
        int abilityTip = -1;
        if (na) x += 14.0f * dpi;
        for (int i = 0; i < Nebula::AbilityCount; ++i)
        {
            const Nebula::AbilitySpec& s = pc->abilities[i];
            if (!s.available) continue;
            const Nebula::AbilityState& as = pc->abilityStates[i];
            const ImVec2 p(x, sy), q(x + slot, sy + slot);
            const bool h = hot(p, q), active = as.left > 0.0, ready = as.ready <= 0.0 && pc->energy >= s.energyCost;
            CutPanel(list, p, q, active ? Alpha(Friendly, 0.3f) : IM_COL32(255, 255, 255, h ? 34 : 14), active ? Friendly : ready ? Accent : Border, dpi);
            AbilityIcon(list, { x + 0.5f * slot, sy + 0.42f * slot }, 0.24f * slot, i, Alpha(ready || active ? Text : Muted, dim), dpi);
            char t[24];
            if (as.ready > 0.0)
            {
                const float f = float(std::clamp(as.ready / std::max(s.cooldown, 0.1), 0.0, 1.0));
                list->AddRectFilled({ p.x, p.y + (1.0f - f) * slot }, q, IM_COL32(0, 0, 0, 120));
                std::snprintf(t, sizeof t, "%.0f s", std::ceil(as.ready));
            }
            else std::snprintf(t, sizeof t, "%s", Nebula::KeyLayout::KeysText(keys[i]).c_str());
            Label(list, { x + 0.5f * slot, q.y - 0.95f * line }, Alpha(Text, dim), t, 0.78f, 0.5f);
            if (h) abilityTip = i;
            if (h && click) state.ui.abilities |= 1u << i;
            x += slot + gap;
        }
        // Alt satır: seçili silah / üstündeki yuva, anahtarlar
        {
            char t[220];
            const float ty = sy + slot + 7.0f * dpi, tx = a.x + gauges + pad;
            if (abilityTip >= 0)
            {
                const Nebula::AbilitySpec& s = pc->abilities[abilityTip];
                std::snprintf(t, sizeof t, "%s  ·  %.0f EN  ·  %.0f s etkin  ·  %.0f s bekleme", Nebula::AbilityKindLabel(static_cast<Nebula::AbilityKind>(abilityTip)), s.energyCost, s.duration, s.cooldown);
            }
            else if (nw > 0)
            {
                const Nebula::WeaponSpec& w = pc->weapons[size_t(std::clamp(tip >= 0 ? tip : pc->selected, 0, nw - 1))];
                if (w.energyCost > 0.0) std::snprintf(t, sizeof t, "%s  ·  %.0f EN%s  ·  %.1f km", Nebula::WeaponKindLabel(w.kind), w.energyCost, w.kind == Nebula::WeaponKind::Laser ? "/s" : "", w.range / 1000.0);
                else std::snprintf(t, sizeof t, "%s  ·  %.1f km", Nebula::WeaponKindLabel(w.kind), w.range / 1000.0);
            }
            else t[0] = 0;
            Label(list, { tx, ty }, Text, t, 0.92f);
            auto toggle = [&](float& cx, const std::string& text, bool on) {
                const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
                const ImVec2 p(cx, ty + line + 1.0f * dpi), q(cx + 0.85f * ts.x + 14.0f * dpi, p.y + line);
                const bool h = hot(p, q);
                if (h) list->AddRectFilled(p, q, IM_COL32(255, 255, 255, 30), 3.0f * dpi);
                list->AddCircleFilled({ p.x + 4.0f * dpi, 0.5f * (p.y + q.y) }, 3.0f * dpi, on ? Friendly : IM_COL32(120, 128, 140, 200));
                Label(list, { p.x + 11.0f * dpi, p.y }, on ? Friendly : Muted, text, 0.85f);
                cx = q.x + 6.0f * dpi;
                return h && click;
            };
            float cx = tx;
            if (toggle(cx, "Nişan (" + Nebula::KeyLayout::KeysText(Nebula::GameAction::AimAssist) + ")", pc->aimAssist)) state.ui.aimAssist = pc->aimAssist ? 0 : 1;
            if (full && toggle(cx, "Uçuş yardımı (" + Nebula::KeyLayout::KeysText(Nebula::GameAction::FlightAssist) + ")", in.flightAssist)) state.ui.flightAssist = in.flightAssist ? 0 : 1;
            if (full && in.encounter->profile && toggle(cx, "Hangar (" + Nebula::KeyLayout::KeysText(Nebula::GameAction::Hangar) + ")", false)) state.hangarRequested = true;
        }
        // İstasyon hizmeti
        if (st.stationIndex >= 0 && st.stationIndex < int(in.encounter->Stations().size()))
        {
            const EncounterDirector::Station& s = in.encounter->Stations()[size_t(st.stationIndex)];
            std::string text = s.entity + (st.serving ? "  ·  YENİLENİYOR:" : "  ·  bağlantı kuruldu");
            if (st.serving) { if (s.repair > 0) text += "  gövde"; if (s.shield > 0) text += "  kalkan"; if (s.energy > 0) text += "  enerji"; if (s.rearm > 0) text += "  cephane"; }
            Label(list, { mid.x, a.y - 1.5f * line }, st.serving ? Alpha(Friendly, 0.6f + 0.4f * blink) : Friendly, text, 1.0f, 0.5f);
        }

        // --- Sol alt: radar (gövde ekseni: yukarı burun, sağ +X; karekök ölçek) ---
        {
            const float R = 74.0f * dpi;
            const ImVec2 c(origin.x + R + 20.0f * dpi + glitch, origin.y + size.y - R - 34.0f * dpi);
            constexpr double Range = 8000.0;
            list->AddCircleFilled(c, R + 5.0f * dpi, Panel, 48);
            for (int k = 1; k <= 3; ++k) list->AddCircle(c, R * std::sqrt(k / 3.0f), IM_COL32(120, 200, 255, 40), 48, dpi);
            list->AddCircle(c, R + 5.0f * dpi, jammed ? Hostile : Border, 48, 1.4f * dpi);
            list->AddLine({ c.x - R, c.y }, { c.x + R, c.y }, IM_COL32(120, 200, 255, 28), dpi);
            list->AddLine({ c.x, c.y - R }, { c.x, c.y + R }, IM_COL32(120, 200, 255, 28), dpi);
            const float sweep = float(std::fmod(time * 1.6, 6.283185));
            for (int k = 0; k < 10; ++k)
                list->AddLine(c, { c.x + R * std::cos(sweep - 0.05f * k), c.y + R * std::sin(sweep - 0.05f * k) }, IM_COL32(120, 220, 255, 60 - 6 * k), 1.5f * dpi);
            double M[9], me[3];
            Nebula::RotationMatrix(player->transform, M);
            Pos(*player, me);
            auto plot = [&](const double w[3], ImU32 col, float r, bool ring) {
                const double d[3] = { w[0] - me[0], w[1] - me[1], w[2] - me[2] };
                const double bx = M[0] * d[0] + M[3] * d[1] + M[6] * d[2], by = M[1] * d[0] + M[4] * d[1] + M[7] * d[2];
                const double dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                if (dist < 1.0 || dist > Range) return;
                const double k = std::sqrt(dist / Range) / dist * R;
                const ImVec2 p(c.x + float(bx * k), c.y - float(by * k));
                list->AddCircleFilled(p, r * dpi, col);
                if (ring) list->AddCircle(p, (r + 3.0f) * dpi, Text, 16, 1.2f * dpi);
            };
            if (!stunned)
            {
                for (const Nebula::Entity& e : scene.Entities())
                {
                    if (!e.active || !e.combat || e.id == in.player || e.combat->destroyed) continue;
                    if (jammed && std::fmod(std::floor(time * 7.0) + double(e.id), 3.0) < 2.0) continue;   // karıştırmada yankı kaybı
                    double w[3];
                    Pos(e, w);
                    plot(w, e.combat->team == 2 ? (e.combat->disabled ? Muted : Hostile) : Friendly, e.combat->team == 0 ? 4.5f : 3.0f, e.id == in.target);
                }
                for (const CombatSystem::Projectile& p : in.combat->Projectiles())
                    if (p.alive && !p.debris && p.team != pc->team && p.target == in.player) plot(p.x, Warn, 2.0f, false);
            }
            list->AddTriangleFilled({ c.x, c.y - 5.0f * dpi }, { c.x - 4.0f * dpi, c.y + 4.0f * dpi }, { c.x + 4.0f * dpi, c.y + 4.0f * dpi }, Text);
            char t[48];
            std::snprintf(t, sizeof t, jammed ? "PARAZİT" : "%.0f km  ·  düşman %d", Range / 1000.0, hostile);
            Label(list, { c.x, c.y - R - 9.0f * dpi - line }, jammed ? Hostile : Muted, t, 0.85f, 0.5f);

            // Hedef paneli (radarın üstü)
            const Nebula::Entity* tg = scene.Find(in.target);
            if (tg && tg->active && tg->combat && !tg->combat->destroyed)
            {
                const ImVec2 q(origin.x + 20.0f * dpi + 210.0f * dpi, c.y - R - 18.0f * dpi - line), p(origin.x + 20.0f * dpi, q.y - 3.0f * line - 24.0f * dpi);
                const ImU32 col = tg->combat->team == 2 ? Hostile : Friendly;
                CutPanel(list, p, q, Panel, Alpha(col, 0.6f), dpi);
                Label(list, { p.x + pad, p.y + 5.0f * dpi }, col, tg->name);
                double w[3], dd = 0.0, vv = 0.0;
                Pos(*tg, w);
                for (int k = 0; k < 3; ++k) { dd += (w[k] - me[k]) * (w[k] - me[k]); if (tg->rigidBody && player->rigidBody) { const double v = tg->rigidBody->velocity[k] - player->rigidBody->velocity[k]; vv += v * v; } }
                if (jammed) std::snprintf(t, sizeof t, "--- m  ·  --- m/s");
                else std::snprintf(t, sizeof t, "%.0f m  ·  %.0f m/s", std::sqrt(dd), std::sqrt(vv));
                Label(list, { p.x + pad, p.y + 7.0f * dpi + line }, Text, t, 0.9f);
                float y = p.y + 11.0f * dpi + 2.0f * line;
                if (tg->combat->shieldMax > 0.0) Bar(list, { p.x + pad, y }, { q.x - pad, y + 4.0f * dpi }, float(tg->combat->shield / tg->combat->shieldMax), Accent, dpi);
                y += 6.0f * dpi;
                Bar(list, { p.x + pad, y }, { q.x - pad, y + 6.0f * dpi }, float(tg->combat->hull / std::max(tg->combat->hullMax, 1.0)), col, dpi);
            }
        }
    }

    bool DrawHangar(PilotProfile& profile, bool& open, ImVec2 display, float dpi, Nebula::IGameAudio* audio)
    {
        if (!open) return false;
        bool bought = false;
        ImGui::SetNextWindowPos({ 0.5f * display.x, 0.5f * display.y }, ImGuiCond_Always, { 0.5f, 0.5f });
        ImGui::SetNextWindowSize({ std::min(780.0f * dpi, display.x - 30.0f * dpi), std::min(620.0f * dpi, display.y - 30.0f * dpi) });
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 9.0f * dpi);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f * dpi);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 16.0f * dpi, 14.0f * dpi });
        ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(12, 16, 22, 244));
        ImGui::PushStyleColor(ImGuiCol_Text, Text);
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(50, 100, 165, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(70, 130, 205, 255));
        if (ImGui::Begin("Hangar", &open, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings))
        {
            const int rank = profile.Rank(), base = PilotProfile::XpForRank(rank), next = PilotProfile::XpForRank(rank + 1);
            ImGui::Text("%s  (rütbe %d)", PilotProfile::RankName(rank), rank + 1);
            ImGui::SameLine();
            ImGui::TextColored({ 1.0f, 0.82f, 0.35f, 1.0f }, "   %d kredi", profile.credits);
            char t[64];
            if (rank >= 7) std::snprintf(t, sizeof t, "%d DP (en üst rütbe)", profile.xp);
            else std::snprintf(t, sizeof t, "%d / %d DP", profile.xp, next);
            ImGui::ProgressBar(rank >= 7 ? 1.0f : float(profile.xp - base) / float(std::max(1, next - base)), { -1.0f, 0.0f }, t);
            ImGui::TextDisabled("Toplam imha %d  ·  komuta gemisi %d  ·  en iyi seri %d  ·  en iyi sonsuz dalga %d  ·  görev %d", profile.kills, profile.bossKills,
                profile.bestCombo, profile.bestWave, profile.missions);
            auto buy = [&](const char* id, int cost, const char* done) {
                ImGui::PushID(id);
                bool result = false;
                if (cost < 0) ImGui::TextColored({ 0.45f, 0.9f, 0.55f, 1.0f }, "%s", done);
                else
                {
                    char label[48];
                    std::snprintf(label, sizeof label, "%d kredi", cost);
                    ImGui::BeginDisabled(profile.credits < cost);
                    result = ImGui::Button(label, { 110.0f * dpi, 0.0f });
                    ImGui::EndDisabled();
                }
                ImGui::PopID();
                return result;
            };
            ImGui::SeparatorText("Yükseltmeler");
            if (ImGui::BeginTable("up", 4, ImGuiTableFlags_SizingStretchProp))
            {
                for (int i = 0; i < PilotProfile::UpgradeCount; ++i)
                {
                    const Upgrade u = static_cast<Upgrade>(i);
                    const UpgradeInfo& info = PilotProfile::Info(u);
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(info.label);
                    ImGui::TableNextColumn(); ImGui::TextDisabled("%s", info.effect);
                    ImGui::TableNextColumn(); ImGui::Text("%d / %d", profile.Level(u), info.maxLevel);
                    ImGui::TableNextColumn(); if (buy(info.id, profile.Cost(u), "en üst düzey") && profile.Buy(u)) bought = true;
                }
                ImGui::EndTable();
            }
            ImGui::SeparatorText("Silah kilitleri");
            if (ImGui::BeginTable("wp", 3, ImGuiTableFlags_SizingStretchProp))
            {
                static const char* about[] = { "", "", "", "", "Çok hızlı mermi, kalkanı kısmen deler", "", "Hedeflere dağılan enerji roketleri", "Yakındaki düşmanın kalkanını ve sistemlerini keser",
                    "Patladığı yerde genişleyen alan hasarı" };
                for (int i = 0; i < int(Nebula::WeaponKind::Count); ++i)
                {
                    const Nebula::WeaponKind k = static_cast<Nebula::WeaponKind>(i);
                    if (PilotProfile::UnlockCost(k) == 0) continue;
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(Nebula::WeaponKindLabel(k));
                    ImGui::TableNextColumn(); ImGui::TextDisabled("%s", about[i]);
                    ImGui::TableNextColumn(); if (buy(Nebula::WeaponKindName(k), profile.unlocked[i] ? -1 : PilotProfile::UnlockCost(k), "açık") && profile.Buy(k)) bought = true;
                }
                ImGui::EndTable();
            }
            ImGui::SeparatorText("Başarımlar");
            if (ImGui::BeginTable("ac", 2, ImGuiTableFlags_SizingStretchSame))
            {
                for (const Achievement& ac : PilotProfile::Achievements())
                {
                    const bool have = profile.Has(ac.id);
                    ImGui::TableNextColumn();
                    if (have) ImGui::TextColored({ 1.0f, 0.82f, 0.35f, 1.0f }, "[+] %s", ac.label); else ImGui::TextDisabled("[  ] %s", ac.label);
                    ImGui::SameLine(); ImGui::TextDisabled("%s", ac.text);
                }
                ImGui::EndTable();
            }
        }
        ImGui::End();
        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar(3);
        if (bought && audio) audio->PlayCue("medal", 0.5f, 0.0f, 1.0f);
        return bought;
    }
}
