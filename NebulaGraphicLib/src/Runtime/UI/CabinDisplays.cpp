#include "CabinDisplays.h"

#include "../../Engine/Vehicle/CabinWalk.h"

#include "../../Engine/Control/KeyLayout.h"
#include "../../Engine/Graphics/Pbr/PbrRenderer.h"
#include "../../Engine/Vehicle/VehicleController.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace NebulaApp
{
    namespace
    {
        using C = DisplayColor;
        constexpr C Back{ 0.012f, 0.03f, 0.05f, 1.0f }, Grid{ 0.25f, 0.75f, 0.95f, 0.22f }, Cyan{ 0.35f, 0.88f, 1.0f, 1.0f }, White{ 0.93f, 0.97f, 1.0f, 1.0f },
            Dim{ 0.55f, 0.68f, 0.78f, 1.0f }, Green{ 0.36f, 0.95f, 0.55f, 1.0f }, Amber{ 1.0f, 0.74f, 0.22f, 1.0f }, Red{ 1.0f, 0.28f, 0.22f, 1.0f };
        C Fade(C c, float a) { c.a *= a; return c; }
        C Level(double f) { return f > 0.5 ? Green : f > 0.25 ? Amber : Red; }

        std::string Format(const char* format, double value)
        {
            char t[64];
            std::snprintf(t, sizeof t, format, value);
            return t;
        }

        void Header(DisplayCanvas& c, const char* title, const std::string& right, C color)
        {
            c.Rect(0, 0, float(c.Width()), 40, Fade(color, 0.16f));
            c.Rect(0, 38, float(c.Width()), 41, color);
            c.Text(16, 5, 28, color, title);
            c.Text(float(c.Width()) - 16, 7, 24, White, right, 1.0f);
        }

        void Gauge(DisplayCanvas& c, float x, float y, float w, const char* name, double value, double max, C color)
        {
            const float f = float(std::clamp(max > 0.0 ? value / max : 0.0, 0.0, 1.0));
            c.Text(x, y, 26, Dim, name);
            c.Text(x + w, y, 26, White, Format("%.0f%%", 100.0 * f), 1.0f);
            // Bölmeli çubuk
            constexpr int Cells = 20;
            const float cell = w / Cells;
            for (int i = 0; i < Cells; ++i)
                c.Rect(x + cell * i, y + 32, x + cell * (i + 1) - 3, y + 48, (i + 0.5f) / Cells <= f ? color : Fade(color, 0.14f), 2);
        }

        void DrawRadar(DisplayCanvas& c, const CabinDisplayInput& in, const Nebula::Entity& me)
        {
            constexpr double Range = 8000.0;
            const float cx = 166, cy = 181, R = 126;
            c.Disc(cx, cy, R, C{ 0.02f, 0.09f, 0.12f, 1.0f });
            for (int k = 1; k <= 3; ++k) c.Circle(cx, cy, R * std::sqrt(k / 3.0f), Fade(Cyan, k == 3 ? 0.9f : 0.3f), k == 3 ? 2.5f : 1.5f);
            c.Line(cx - R, cy, cx + R, cy, Grid);
            c.Line(cx, cy - R, cx, cy + R, Grid);
            const float sweep = float(std::fmod(in.time * 0.25, 1.0));
            for (int k = 0; k < 6; ++k) c.Arc(cx, cy, R * 0.5f, sweep - 0.02f * (k + 1), sweep - 0.02f * k, Fade(Cyan, 0.20f - 0.03f * k), R);
            double M[9];
            Nebula::RotationMatrix(me.transform, M);
            // Pilotun sağı ve ilerisi (kokpit eksenleri): radar yukarısı burun.
            float f[3] = { 0, 1, 0 }, u[3] = { 0, 0, -1 };
            if (me.cockpit) for (int k = 0; k < 3; ++k) { f[k] = me.cockpit->forward[k]; u[k] = me.cockpit->up[k]; }
            const float s[3] = { f[1] * u[2] - f[2] * u[1], f[2] * u[0] - f[0] * u[2], f[0] * u[1] - f[1] * u[0] };
            int hostile = 0, friendly = 0;
            double nearest = 1e30, targetDistance = -1.0;
            std::string targetName;
            for (const Nebula::Entity& e : in.scene->Entities())
            {
                if (!e.active || !e.combat || e.id == me.id || e.combat->destroyed) continue;
                const double d[3] = { e.transform.position.x - me.transform.position.x, e.transform.position.y - me.transform.position.y, e.transform.position.z - me.transform.position.z };
                const double dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                const bool enemy = e.combat->team == 2 && !e.combat->disabled;
                if (enemy) { ++hostile; nearest = std::min(nearest, dist); } else if (e.combat->team != 2) ++friendly;
                if (e.id == in.target) { targetDistance = dist; targetName = e.name; }
                if (dist < 1.0 || dist > Range) continue;
                double right = 0.0, ahead = 0.0;
                for (int k = 0; k < 3; ++k)
                {
                    const double b = M[k] * d[0] + M[3 + k] * d[1] + M[6 + k] * d[2];
                    right += b * s[k]; ahead += b * f[k];
                }
                const double k = std::sqrt(dist / Range) / dist * R;
                const float px = cx + float(right * k), py = cy - float(ahead * k);
                c.Disc(px, py, e.combat->team == 0 ? 7.0f : 5.0f, enemy ? Red : e.combat->team == 2 ? Dim : Green);
                if (e.id == in.target) c.Circle(px, py, 11, White, 2);
            }
            c.Line(cx, cy - 9, cx - 7, cy + 7, White, 3);
            c.Line(cx, cy - 9, cx + 7, cy + 7, White, 3);
            Header(c, "ÇEVRE", Format("%.0f km", Range / 1000.0), hostile ? Red : Cyan);
            c.Text(318, 58, 24, Dim, "DÜŞMAN");
            c.Text(318, 80, 52, hostile ? Red : Green, std::to_string(hostile));
            c.Text(420, 58, 24, Dim, "DOST");
            c.Text(420, 80, 52, Green, std::to_string(friendly));
            c.Text(318, 146, 24, Dim, "EN YAKIN");
            c.Text(318, 168, 34, White, hostile ? (nearest < 1000.0 ? Format("%.0f m", nearest) : Format("%.1f km", nearest / 1000.0)) : std::string("yok"));
            c.Text(318, 222, 24, Dim, "HEDEF");
            c.Text(318, 244, 26, targetDistance >= 0.0 ? Amber : Dim, targetDistance >= 0.0 ? targetName.substr(0, 40) : std::string("seçilmedi"));
            if (targetDistance >= 0.0) c.Text(318, 274, 26, White, Format("%.0f m", targetDistance));
        }

        void DrawShip(DisplayCanvas& c, const Nebula::CombatComponent& k)
        {
            const double hull = k.hull / std::max(k.hullMax, 1.0), shield = k.shieldMax > 0.0 ? k.shield / k.shieldMax : 0.0;
            Header(c, "GEMİ", k.stunnedFor > 0.0 ? "SİSTEM KAPALI" : hull > 0.5 ? "DURUM İYİ" : hull > 0.25 ? "HASARLI" : "KRİTİK", hull > 0.5 ? Cyan : Level(hull));
            // Üstten siluet: burun yukarı
            const float x = 126, y = 186;
            const C body = Level(hull);
            c.Arc(x, y, 112, 0.5f - 0.5f * float(shield), 0.5f + 0.5f * float(shield), Fade(C{ 0.35f, 0.65f, 1.0f, 1.0f }, 0.9f), 6);
            c.Circle(x, y, 112, Grid);
            c.Rect(x - 24, y - 66, x + 24, y + 26, Fade(body, 0.75f), 12);
            c.Rect(x - 15, y - 88, x + 15, y - 50, Fade(Cyan, 0.8f), 10);       // kokpit
            c.Rect(x - 17, y + 26, x + 17, y + 66, Fade(body, 0.5f), 4);         // motor bölmesi
            for (float sx : { -1.0f, 1.0f })
            {
                c.Rect(x + sx * 58 - 32, y - 14, x + sx * 58 + 32, y + 14, Fade(White, 0.35f), 3);   // radyatör
                c.Rect(x + sx * 34 - 6, y - 80, x + sx * 34 + 6, y - 22, Fade(Amber, 0.8f), 4);      // silah kolu
                c.Rect(x + sx * 24 - 7, y + 34, x + sx * 24 + 7, y + 74, Fade(body, 0.6f), 4);
            }
            Gauge(c, 262, 58, 232, "KALKAN", k.shield, k.shieldMax, C{ 0.35f, 0.65f, 1.0f, 1.0f });
            Gauge(c, 262, 140, 232, "GÖVDE", k.hull, k.hullMax, Level(hull));
            Gauge(c, 262, 222, 232, "ENERJİ", k.energy, k.energyMax, Amber);
            // Yetenekler: tuş ve hazır olma durumu
            static const Nebula::GameAction keys[Nebula::AbilityCount] = { Nebula::GameAction::Absorber, Nebula::GameAction::Flare, Nebula::GameAction::Smoke, Nebula::GameAction::Jammer };
            float ax = 262;
            for (int i = 0; i < Nebula::AbilityCount; ++i)
            {
                if (!k.abilities[i].available) continue;
                const Nebula::AbilityState& s = k.abilityStates[i];
                const C color = s.left > 0.0 ? Green : s.ready <= 0.0 && k.energy >= k.abilities[i].energyCost ? Cyan : Dim;
                c.Rect(ax, 282, ax + 54, 312, Fade(color, 0.22f), 5);
                c.Text(ax + 27, 285, 24, color, s.ready > 0.0 && s.left <= 0.0 ? Format("%.0f", std::ceil(s.ready)) : Nebula::KeyLayout::KeysText(keys[i]), 0.5f);
                ax += 59;
            }
        }

        void DrawWeapons(DisplayCanvas& c, const Nebula::CombatComponent& k)
        {
            Header(c, "SİLAHLAR", k.aimAssist ? "NİŞAN AÇIK" : "ELLE", Amber);
            const int count = std::min(static_cast<int>(std::min(k.weapons.size(), k.states.size())), 9);
            for (int i = 0; i < count; ++i)
            {
                const Nebula::WeaponSpec& w = k.weapons[static_cast<size_t>(i)];
                const Nebula::WeaponState& s = k.states[static_cast<size_t>(i)];
                const float y = 48.0f + 30.0f * i;
                const bool selected = i == k.selected;
                float linear[3];
                Nebula::WeaponColor(w.kind, linear);
                C color{ std::pow(std::clamp(linear[0], 0.0f, 1.0f), 0.4545f), std::pow(std::clamp(linear[1], 0.0f, 1.0f), 0.4545f), std::pow(std::clamp(linear[2], 0.0f, 1.0f), 0.4545f), 1.0f };
                const bool empty = s.ammo == 0 && w.ammo > 0, starved = k.energyMax > 0.0 && k.energy < w.energyCost;
                if (selected) c.Rect(8, y, 504, y + 28, Fade(color, 0.30f), 5);
                c.Rect(16, y + 6, 24, y + 22, color, 2);
                c.Text(36, y, 26, selected ? White : Dim, Nebula::WeaponKindLabel(w.kind));
                const float ready = w.interval > 0.25 ? 1.0f - float(std::clamp(s.ready / w.interval, 0.0, 1.0)) : 1.0f;
                c.Rect(262, y + 10, 382, y + 18, Fade(color, 0.18f), 3);
                if (ready > 0.02f) c.Rect(262, y + 10, 262 + 120 * ready, y + 18, empty || starved ? Red : color, 3);
                const std::string info = w.kind == Nebula::WeaponKind::Laser ? Format("%.0f K", s.temperature) : w.ammo > 0 ? std::to_string(s.ammo) : Format("%.0f EN", w.energyCost);
                c.Text(496, y, 26, empty || starved || s.overheated ? Red : White, info, 1.0f);
            }
        }

        void DrawFlight(DisplayCanvas& c, const CabinDisplayInput& in, const Nebula::Entity& me)
        {
            const Nebula::VehicleObservation o = Nebula::VehicleController::Observe(*in.scene, me, nullptr, in.time);
            const Nebula::Entity* ref = in.encounter ? in.scene->Find(in.encounter->State().protectedId) : nullptr;
            double speed = 0.0, distance = 0.0;
            if (ref && ref->rigidBody && me.rigidBody)
            {
                const double d[3] = { ref->transform.position.x - me.transform.position.x, ref->transform.position.y - me.transform.position.y, ref->transform.position.z - me.transform.position.z };
                for (int k = 0; k < 3; ++k)
                {
                    const double v = me.rigidBody->velocity[k] - ref->rigidBody->velocity[k];
                    speed += v * v; distance += d[k] * d[k];
                }
            }
            speed = std::sqrt(speed); distance = std::sqrt(distance);
            const int seconds = static_cast<int>(std::clamp(in.time, 0.0, 359999.0));
            char clock[32];
            std::snprintf(clock, sizeof clock, "%02d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
            Header(c, "SEYİR", clock, Green);
            // Hız kadranı: 270° yay, 0–120 m/s
            const float x = 126, y = 188;
            c.Arc(x, y, 96, -0.375f, 0.375f, Fade(Cyan, 0.18f), 16);
            c.Arc(x, y, 96, -0.375f, -0.375f + 0.75f * float(std::clamp(speed / 120.0, 0.0, 1.0)), Cyan, 16);
            c.Text(x, y - 40, 58, White, Format("%.1f", speed), 0.5f);
            c.Text(x, y + 14, 24, Dim, "m/s", 0.5f);
            c.Text(x, y + 66, 22, Dim, "istasyona göre", 0.5f);
            Gauge(c, 262, 54, 232, "GAZ", o.throttle, 1.0, Green);
            Gauge(c, 262, 124, 232, "YAKIT", o.fuelFraction, 1.0, Level(o.fuelFraction));
            auto row = [&](float ry, const char* name, const std::string& value, C color) { c.Text(262, ry, 25, Dim, name); c.Text(494, ry, 25, color, value, 1.0f); };
            row(196, "İstasyon", distance < 10000.0 ? Format("%.0f m", distance) : Format("%.1f km", distance / 1000.0), White);
            // Yörünge yüksekliği: çerçevenin merkez cismine göre
            for (const Nebula::Entity& e : in.scene->Entities())
                if (e.marker && e.celestial && e.celestial->body == in.scene->environment.frameBody && e.marker->bodyRadius > 0.0)
                {
                    const double d[3] = { e.transform.position.x - me.transform.position.x, e.transform.position.y - me.transform.position.y, e.transform.position.z - me.transform.position.z };
                    row(226, "Yükseklik", Format("%.1f km", (std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) - e.marker->bodyRadius) / 1000.0), White);
                    break;
                }
            row(256, "Uçuş yardımı", in.flightAssist ? "AÇIK" : "KAPALI", in.flightAssist ? Green : Amber);
        }

        // Dinlenme köşesinin ekranı: iki raketli top oyunu, oyuncusuz. Konum saatin kapalı işlevidir (üçgen dalga): durum tutmaz.
        void DrawGame(DisplayCanvas& c, const CabinDisplayInput& in, const Nebula::PaddleGame& g)
        {
            using G = Nebula::PaddleGame;
            const float w = float(c.Width()), h = float(c.Height()), top = 50.0f, bottom = h - 26.0f;
            const C pink{ 1.0f, 0.35f, 0.85f, 1.0f };
            const auto X = [&](float x) { return 8.0f + x / G::Width * (w - 16.0f); };
            const auto Y = [&](float y) { return top + y * (bottom - top); };
            const float unit = bottom - top;
            const bool demo = g.phase == G::Phase::Demo;
            c.Line(8, top - 1, w - 8, top - 1, Fade(Cyan, 0.7f), 2);
            c.Line(8, bottom + 1, w - 8, bottom + 1, Fade(Cyan, 0.7f), 2);
            for (float y = top + 6; y < bottom - 6; y += 20.0f) c.Rect(w * 0.5f - 2, y, w * 0.5f + 2, y + 10, Fade(White, 0.22f));
            // Top ve izi: iz, topun hızının tersine (duvar yansıması izde gösterilmez).
            const bool ball = g.phase != G::Phase::Ready && g.phase != G::Phase::Won && g.phase != G::Phase::Lost;
            if (ball)
            {
                const C trail = g.smashing ? Amber : pink;
                const bool moving = g.wait <= 0.0f;
                for (int k = moving ? 6 : 0; k > 0; --k)
                {
                    const float t = 0.016f * float(k), y = g.ball[1] - g.velocity[1] * t;
                    if (y > 0.0f && y < 1.0f) c.Disc(X(g.ball[0] - g.velocity[0] * t), Y(y), G::BallRadius * unit * (1.0f - 0.10f * float(k)), Fade(trail, 0.42f - 0.055f * float(k)));
                }
                c.Disc(X(g.ball[0]), Y(g.ball[1]), G::BallRadius * unit * (g.smashing ? 1.25f : 1.0f), g.smashing ? Amber : White);
            }
            const bool charged = g.smash >= 1.0f && !demo;
            for (int i = 0; i < 2; ++i)
            {
                const float x = X(i == 0 ? G::PaddleX : G::Width - G::PaddleX), y0 = Y(g.paddle[i] - G::PaddleHalf), y1 = Y(g.paddle[i] + G::PaddleHalf);
                const C col = i == 0 ? Cyan : pink;
                if (i == 0 && charged) c.Rect(x - 11, y0 - 4, x + 4, y1 + 4, Fade(Amber, 0.35f), 7);
                if (i == 0) c.Rect(x - 7, y0, x, y1, col, 4);
                else c.Rect(x, y0, x + 7, y1, col, 4);
            }
            // Üst satır: ad, skor, düzey
            c.Text(12, 8, 24, Cyan, "MUHAFIZ ARCADE");
            if (!demo)
            {
                c.Text(w * 0.5f - 16, 2, 38, Cyan, std::to_string(g.score[0]), 1.0f);
                c.Text(w * 0.5f + 16, 2, 38, pink, std::to_string(g.score[1]));
            }
            c.Text(w - 12, 8, 24, Amber, demo ? "GÖREV " + std::to_string(in.encounter ? in.encounter->State().score : 0) : "DÜZEY " + std::to_string(g.level), 1.0f);
            // Alt satır: güçlü vuruş dolumu ve en uzun ralli
            if (!demo)
            {
                c.Text(12, h - 23, 18, charged ? Amber : Dim, charged ? "GÜÇLÜ VURUŞ HAZIR" : "GÜÇLÜ VURUŞ");
                if (!charged) { c.Frame(140, h - 16, 230, h - 8, Fade(Amber, 0.6f), 1.0f, 3); c.Rect(140, h - 16, 140 + 90.0f * g.smash, h - 8, Amber, 3); }
                c.Text(w - 12, h - 23, 18, Dim, "EN UZUN RALLİ " + std::to_string(g.bestRally), 1.0f);
            }
            const float my = Y(0.5f);
            const auto panel = [&](const char* title, C col, const std::string& line, const char* prompt) {
                c.Rect(w * 0.5f - 168, my - 62, w * 0.5f + 168, my + 62, C{ 0.01f, 0.02f, 0.05f, 0.86f }, 10);
                c.Frame(w * 0.5f - 168, my - 62, w * 0.5f + 168, my + 62, col, 2, 10);
                c.Text(w * 0.5f, my - 52, 38, col, title, 0.5f);
                c.Text(w * 0.5f, my - 6, 20, White, line, 0.5f);
                if (std::fmod(g.clock, 1.0) < 0.7) c.Text(w * 0.5f, my + 25, 22, Amber, prompt, 0.5f);
            };
            const std::string target = std::to_string(G::WinScore) + " sayı alan kazanır";
            if (g.phase == G::Phase::Ready) panel("HAZIR MISIN?", Cyan, target, "BOŞLUK: BAŞLA");
            else if (g.phase == G::Phase::Won) panel("KAZANDIN!", Green, "Rakip hızlanıyor", "BOŞLUK: SONRAKİ DÜZEY");
            else if (g.phase == G::Phase::Lost) panel("MAÇ BİTTİ", Red, "Ulaştığın düzey " + std::to_string(g.level), "BOŞLUK: YENİDEN");
            else if (g.phase == G::Phase::Paused) panel("DURAKLADI", Amber, "Kanepeye oturunca sürer", "");
            else if (demo && std::fmod(g.clock, 4.0) < 2.8) c.Text(w * 0.5f, bottom - 40, 24, Amber, "KANEPEYE OTUR, OYNA", 0.5f);
        }
    }

    const char* CabinDisplays::PageName(int page)
    {
        static const char* const names[PageCount] = { "radar", "gemi", "silah", "seyir", "oyun" };
        return page >= 0 && page < PageCount ? names[page] : "";
    }

    void CabinDisplays::Draw(DisplayCanvas& c, int page, const CabinDisplayInput& in)
    {
        c.Clear(Back);
        const Nebula::Entity* me = in.scene ? in.scene->Find(in.player) : nullptr;
        if (!me || !me->combat)
        {
            c.Text(c.Width() * 0.5f, c.Height() * 0.5f - 20, 34, Dim, "SİNYAL YOK", 0.5f);
            return;
        }
        for (int y = 40; y < c.Height(); y += 32) c.Line(0, float(y), float(c.Width()), float(y), Fade(Grid, 0.25f), 1);
        for (int x = 0; x < c.Width(); x += 32) c.Line(float(x), 40, float(x), float(c.Height()), Fade(Grid, 0.25f), 1);
        switch (page)
        {
        case 0: DrawRadar(c, in, *me); break;
        case 1: DrawShip(c, *me->combat); break;
        case 2: DrawWeapons(c, *me->combat); break;
        case 3: DrawFlight(c, in, *me); break;
        default: DrawGame(c, in, me->cabin ? me->cabin->game : Nebula::PaddleGame{}); break;
        }
    }

    void CabinDisplays::Update(Nebula::Renderer& renderer, Nebula::Pbr::TextureLibrary& textures, const CabinDisplayInput& in)
    {
        const Nebula::Entity* me = in.scene ? in.scene->Find(in.player) : nullptr;
        if (!me || !me->cabin) return;
        if (!m_font) m_font = std::make_unique<DisplayFont>();
        if (!m_canvas) m_canvas = std::make_unique<DisplayCanvas>(Width, Height, *m_font);
        // İlk karede hepsi, sonra sırayla: 5 sayfa × 10 Hz → sayfa başına 20 ms. Oynanan oyunun sayfası ayrıca her karede (en çok 60 Hz).
        const bool fill = !textures.Has(std::string("display:") + PageName(PageCount - 1), true);
        const auto refresh = [&](int page) {
            Draw(*m_canvas, page, in);
            Nebula::TextureDescription d;
            d.width = Width; d.height = Height;
            d.format = Nebula::TextureFormat::RGBA8_SRGB;
            d.pixels.resize(m_canvas->Pixels().size());
            std::memcpy(d.pixels.data(), m_canvas->Pixels().data(), d.pixels.size());
            d.clampToEdge = true;
            d.debugName = std::string("display:") + PageName(page);
            textures.Set(d.debugName, true, renderer.CreateTexture(d));
        };
        const bool playing = Nebula::CabinWalk::AtConsole(*me->cabin);
        if (playing && !fill && (in.time < m_lastGame || in.time - m_lastGame >= 1.0 / 61.0)) { refresh(GamePage); m_lastGame = in.time; }
        if (!fill && in.time >= m_lastTime && in.time - m_lastTime < 0.02) return;
        m_lastTime = in.time;
        if (fill) m_next = 0;
        for (int n = 0; n < (fill ? PageCount : 1); ++n)
        {
            if (fill || !playing || m_next != GamePage) refresh(m_next);
            m_next = (m_next + 1) % PageCount;
        }
    }
}
