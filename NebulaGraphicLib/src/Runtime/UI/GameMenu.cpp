#include "GameMenu.h"
#include "KeyHelp.h"

#include "../../Engine/Orbital/OrbitSelection.h"
#include "imgui_internal.h" // FindRenderedTextEnd: "##" sonrası gizli kimlik

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace NebulaApp
{
    namespace
    {
        // Segoe Fluent Icons / MDL2 glifleri (özel kullanım alanı).
        constexpr unsigned GlyphPlay = 0xE768, GlyphResume = 0xE7F6, GlyphList = 0xE8FD, GlyphSettings = 0xE713, GlyphInfo = 0xE946,
            GlyphPower = 0xE7E8, GlyphBack = 0xE72B, GlyphLock = 0xE72E, GlyphCheck = 0xE73E, GlyphRefresh = 0xE72C, GlyphHome = 0xE80F,
            GlyphNext = 0xE893;

        std::string Glyph(unsigned cp)
        {
            std::string s;
            s += static_cast<char>(0xE0 | (cp >> 12));
            s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            s += static_cast<char>(0x80 | (cp & 0x3F));
            return s;
        }

        ImU32 Col(const float c[4], float alphaScale = 1.0f)
        {
            return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], c[3] * alphaScale));
        }

        ImVec4 Vec(const float c[4], float alphaScale = 1.0f) { return ImVec4(c[0], c[1], c[2], c[3] * alphaScale); }

        float SmoothStep(float t)
        {
            t = std::clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        std::string FormatTime(double seconds)
        {
            const int total = static_cast<int>(seconds);
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%d:%02d.%d", total / 60, total % 60, static_cast<int>((seconds - total) * 10.0));
            return buf;
        }

        struct Resolution { uint32_t w, h; };
        const Resolution Resolutions[] = { { 1280, 720 }, { 1366, 768 }, { 1600, 900 }, { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 } };
    }

    void GameMenu::Open(MenuScreen screen)
    {
        // Ekranı açan tuş (ör. oyunda Esc → duraklatma) aynı karede "geri" sayılmaz: yoksa menü açılıp hemen kapanır.
        m_openedFrame = ImGui::GetFrameCount();
        if (screen == m_screen) return;
        if (screen == MenuScreen::Settings || screen == MenuScreen::About)
            m_returnScreen = (m_screen == MenuScreen::Pause) ? MenuScreen::Pause : MenuScreen::Main;
        if (screen == MenuScreen::Settings) m_editingLoaded = false;
        m_screen = screen;
        m_transition = 0.0f;
        m_focusFirst = true;
        m_focusDelay = 1;
        m_silentHot = true;
    }

    bool GameMenu::BackPressed()
    {
        if (ImGui::GetFrameCount() == m_openedFrame) return false;
        const bool pressed = ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
        if (pressed && m_context && m_context->audio) m_context->audio->PlayEffect("back");
        return pressed;
    }

    bool GameMenu::MenuButton(const char* label, const char* hint, bool enabled)
    {
        const MenuContext& c = *m_context;
        const MenuTheme& theme = c.project->menu;
        const float dpi = c.dpiScale;
        const float width = ImGui::GetContentRegionAvail().x;
        const float height = (hint && hint[0] ? 58.0f : 46.0f) * dpi;

        if (m_focusNow && enabled) { ImGui::SetKeyboardFocusHere(); ImGui::SetNavCursorVisible(true); m_focusNow = m_focusFirst = false; } // oyun menüsü: seçim baştan görünür
        ImGui::BeginDisabled(!enabled);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const bool pressed = ImGui::InvisibleButton(label, ImVec2(width, height), ImGuiButtonFlags_EnableNav); // 1.92: görünmez düğme varsayılan olarak gezinmeye katılmaz
        const bool hovered = enabled && ImGui::IsItemHovered(), focused = enabled && ImGui::IsItemFocused();
        const bool hot = hovered || focused;
        const bool held = ImGui::IsItemActive();
        const ImGuiID id = ImGui::GetItemID();
        ImGui::EndDisabled();
        // Fare ve klavye odağı ayrı izlenir: ikisi farklı düğmelerdeyken tek bir "vurgulu düğme" kimliği her karede ikisi
        // arasında gidip gelir ve her karede tık sesi çalardı (sürekli cızırtı). Ses yalnız fare yeni bir düğmeye girince ya
        // da odak yeni bir düğmeye geçince çalar.
        bool newlyHot = false;
        if (hovered && id != m_hoverId) { m_hoverId = id; newlyHot = true; }
        if (focused && id != m_hotId) { m_hotId = id; newlyHot = true; }
        if (newlyHot)
        {
            if (!m_silentHot && m_context->audio) m_context->audio->PlayEffect("click");
            m_silentHot = false;
        }
        if (!hovered && id == m_hoverId && !ImGui::IsAnyItemHovered()) m_hoverId = 0;   // fare düğmeden çıktı
        if (pressed && enabled && m_context->audio) m_context->audio->PlayEffect("select");

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float rounding = 8.0f * dpi;
        const ImVec2 end(pos.x + width, pos.y + height);
        if (hot)
        {
            dl->AddRectFilled(pos, end, Col(theme.panel, 0.95f), rounding);
            float fill[4] = { theme.accent[0], theme.accent[1], theme.accent[2], held ? 0.34f : 0.22f };
            dl->AddRectFilled(pos, end, Col(fill), rounding);
            dl->AddRectFilled(pos, ImVec2(pos.x + 4.0f * dpi, end.y), Col(theme.accent), rounding, ImDrawFlags_RoundCornersLeft);
        }
        else
        {
            // Panel renginde, sahnenin önünde okunur kalacak kadar opak zemin.
            dl->AddRectFilled(pos, end, Col(theme.panel, 0.85f), rounding);
            const float edge[4] = { 1.0f, 1.0f, 1.0f, 0.06f };
            dl->AddRect(pos, end, Col(edge), rounding);
        }

        // Etiketten "##" sonrası gizli kimliktir.
        const char* visibleEnd = ImGui::FindRenderedTextEnd(label);
        const float alpha = enabled ? 1.0f : 0.45f;
        ImGui::PushFont(nullptr, 20.0f);
        const float textY = hint && hint[0] ? pos.y + 8.0f * dpi : pos.y + (height - ImGui::GetFontSize()) * 0.5f;
        dl->AddText(ImVec2(pos.x + 18.0f * dpi, textY), Col(theme.text, alpha), label, visibleEnd);
        ImGui::PopFont();
        if (hint && hint[0])
        {
            ImGui::PushFont(nullptr, 14.0f);
            dl->AddText(ImVec2(pos.x + 18.0f * dpi, pos.y + height - ImGui::GetFontSize() - 9.0f * dpi), Col(theme.muted, alpha), hint);
            ImGui::PopFont();
        }
        ImGui::Dummy(ImVec2(0.0f, 6.0f * dpi));
        return pressed && enabled;
    }

    void GameMenu::DrawBackdrop(const MenuContext& c)
    {
        const MenuTheme& theme = c.project->menu;
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const ImVec2 a = vp->Pos, b(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);
        dl->AddRectFilled(a, b, Col(theme.backdrop));
        // Okunabilirlik için menü tarafında koyulaşan yatay geçiş.
        const float panelWidth = theme.layout == 1 ? vp->Size.x : std::min(vp->Size.x, 720.0f * c.dpiScale);
        if (theme.layout == 1)
            dl->AddRectFilled(a, b, Col(theme.panel, 0.55f));
        else
            dl->AddRectFilledMultiColor(a, ImVec2(a.x + panelWidth, b.y), Col(theme.panel), Col(theme.panel, 0.0f), Col(theme.panel, 0.0f), Col(theme.panel));
    }

    void GameMenu::BeginScreen(const MenuContext& c, const char* heading)
    {
        const MenuTheme& theme = c.project->menu;
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float dpi = c.dpiScale;
        m_transition = std::min(1.0f, m_transition + c.dt * 5.0f);
        m_focusNow = m_focusFirst && m_focusDelay <= 0;
        if (m_focusFirst && m_focusDelay > 0) --m_focusDelay;
        const float t = SmoothStep(m_transition);

        const float columnWidth = std::min(460.0f * dpi, vp->Size.x * 0.86f);
        const float x = theme.layout == 1 ? vp->Pos.x + (vp->Size.x - columnWidth) * 0.5f : vp->Pos.x + std::max(48.0f * dpi, vp->Size.x * 0.07f);
        ImGui::SetNextWindowPos(ImVec2(x - (1.0f - t) * 28.0f * dpi, vp->Pos.y));
        ImGui::SetNextWindowSize(ImVec2(columnWidth, vp->Size.y));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, t);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_NavCursor, Vec(theme.accent, 0.0f)); // seçim kendi vurgumuzla gösterilir
        ImGui::Begin("##GameMenu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus);
        if (m_focusNow) ImGui::SetWindowFocus();

        ImGui::Dummy(ImVec2(0.0f, std::max(40.0f * dpi, vp->Size.y * 0.14f)));
        // Başlık: oyun adı (ana menüde büyük), alt ekranlarda ekran adı.
        const bool main = heading == nullptr;
        ImGui::PushFont(c.fonts && c.fonts->title ? c.fonts->title : nullptr, main ? 58.0f : 40.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, Vec(theme.text));
        ImGui::TextUnformatted(main ? c.project->DisplayTitle().c_str() : heading);
        ImGui::PopStyleColor();
        ImGui::PopFont();
        if (main && !theme.subtitle.empty())
        {
            ImGui::PushFont(nullptr, 19.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, Vec(theme.muted));
            ImGui::TextWrapped("%s", theme.subtitle.c_str());
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
        // Vurgu çizgisi
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + 10.0f * dpi), ImVec2(p.x + 56.0f * dpi, p.y + 13.0f * dpi), Col(theme.accent), 2.0f * dpi);
        ImGui::Dummy(ImVec2(0.0f, 34.0f * dpi));
    }

    void GameMenu::EndScreen()
    {
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }

    MenuResult GameMenu::Draw(const MenuContext& c)
    {
        if (m_screen == MenuScreen::Hidden || !c.project) return {};
        m_context = &c;
        DrawBackdrop(c);
        switch (m_screen)
        {
        case MenuScreen::Main: return DrawMain(c);
        case MenuScreen::Levels: return DrawLevels(c);
        case MenuScreen::Settings: return DrawSettings(c);
        case MenuScreen::About: return DrawAbout(c);
        case MenuScreen::Pause: return DrawPause(c);
        case MenuScreen::Result: return DrawResult(c);
        default: return {};
        }
    }

    MenuResult GameMenu::DrawMain(const MenuContext& c)
    {
        const MenuTheme& theme = c.project->menu;
        const MenuLabels& L = theme.labels;
        const bool icons = c.fonts && c.fonts->iconFont;
        auto label = [&](unsigned glyph, const std::string& text) { return (icons ? Glyph(glyph) + "   " : std::string()) + text; };
        MenuResult result;
        BeginScreen(c, nullptr);

        // "Devam et": son oynanan bölüm; yoksa yalnız "Başla".
        int resumeLevel = -1;
        if (c.canResume && c.progress)
            for (size_t i = 0; i < c.project->levels.size(); ++i)
                if (c.project->LevelId(i) == c.progress->lastLevel) resumeLevel = static_cast<int>(i);
        // "Başla": ilk oynanabilir bölüm (sahnesi henüz olmayan bölümler atlanır).
        int firstLevel = -1;
        for (size_t i = 0; i < c.project->levels.size() && firstLevel < 0; ++i)
            if (c.project->levels[i].Playable()) firstLevel = static_cast<int>(i);
        const bool hasLevels = firstLevel >= 0;

        if (resumeLevel >= 0)
        {
            const std::string hint = c.project->levels[static_cast<size_t>(resumeLevel)].title;
            if (MenuButton(label(GlyphResume, L.resume).c_str(), hint.c_str())) result = { MenuAction::PlayLevel, resumeLevel };
        }
        {
            const GameLevel* first = hasLevels ? &c.project->levels[static_cast<size_t>(firstLevel)] : nullptr;
            const std::string hint = first ? (first->chapter.empty() ? first->title : first->chapter + " · " + first->title) : std::string("Projede bölüm yok");
            if (MenuButton((label(GlyphPlay, L.play) + "##play").c_str(), hint.c_str(), hasLevels)) result = { MenuAction::PlayLevel, firstLevel };
        }
        if (theme.showLevelSelect && c.project->levels.size() > 1 && MenuButton(label(GlyphList, L.levels).c_str(), nullptr)) Open(MenuScreen::Levels);
        if (theme.showSettings && MenuButton(label(GlyphSettings, L.settings).c_str(), nullptr)) Open(MenuScreen::Settings);
        if (theme.showAbout && MenuButton(label(GlyphInfo, L.about).c_str(), nullptr)) Open(MenuScreen::About);
        if (MenuButton(label(GlyphPower, L.quit).c_str(), nullptr)) result = { MenuAction::Quit, -1 };

        // Sürüm, alt köşe
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetCursorScreenPos(ImVec2(ImGui::GetWindowPos().x, vp->Pos.y + vp->Size.y - 40.0f * c.dpiScale));
        ImGui::PushStyleColor(ImGuiCol_Text, Vec(theme.muted));
        ImGui::Text("%s  %s", c.project->name.c_str(), c.project->version.c_str());
        ImGui::PopStyleColor();
        EndScreen();
        return result;
    }

    MenuResult GameMenu::DrawLevels(const MenuContext& c)
    {
        const MenuTheme& theme = c.project->menu;
        const bool icons = c.fonts && c.fonts->iconFont;
        MenuResult result;
        BeginScreen(c, theme.labels.levels.c_str());
        ImGui::BeginChild("##levels", ImVec2(0.0f, std::max(80.0f * c.dpiScale, ImGui::GetContentRegionAvail().y - 110.0f * c.dpiScale)), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
        std::string chapter = "\x01";   // ilk bölümde başlık yazılsın (hiçbir chapter adı bu değil)
        int number = 0;
        for (size_t i = 0; i < c.project->levels.size(); ++i)
        {
            const GameLevel& level = c.project->levels[i];
            if (level.chapter != chapter)
            {
                // Chapter başlığı: aynı chapter'ın bölümleri altında, numara chapter içinde baştan sayılır.
                chapter = level.chapter;
                number = 0;
                if (!chapter.empty())
                {
                    if (i > 0) ImGui::Dummy(ImVec2(0.0f, 8.0f * c.dpiScale));
                    ImGui::PushStyleColor(ImGuiCol_Text, Vec(theme.accent));
                    ImGui::TextUnformatted(chapter.c_str());
                    ImGui::PopStyleColor();
                }
            }
            ++number;
            const bool unlocked = !c.progress ? level.Playable() : c.progress->IsUnlocked(*c.project, i);
            const LevelProgress* p = c.progress ? c.progress->Find(c.project->LevelId(i)) : nullptr;
            std::string text = std::to_string(number) + ".  " + level.title;
            if (icons && !unlocked) text = Glyph(GlyphLock) + "   " + text;
            else if (icons && p && p->completed) text = Glyph(GlyphCheck) + "   " + text;
            std::string hint = level.description;
            if (p && p->completed && p->bestTime > 0.0) hint += (hint.empty() ? "" : "   ·   ") + std::string("En iyi: ") + FormatTime(p->bestTime);
            if (!level.Playable()) hint = level.description + (level.description.empty() ? "" : "   ·   ") + "Hazırlanıyor";
            else if (!unlocked) hint = "Önceki bölümü tamamlayın";
            text += "##level" + std::to_string(i);
            if (MenuButton(text.c_str(), hint.c_str(), unlocked)) result = { MenuAction::PlayLevel, static_cast<int>(i) };
        }
        ImGui::EndChild();
        ImGui::Dummy(ImVec2(0.0f, 10.0f * c.dpiScale));
        if (MenuButton(((icons ? Glyph(GlyphBack) + "   " : std::string()) + theme.labels.back).c_str(), nullptr) || BackPressed()) Open(MenuScreen::Main);
        EndScreen();
        return result;
    }

    MenuResult GameMenu::DrawSettings(const MenuContext& c)
    {
        const MenuTheme& theme = c.project->menu;
        const bool icons = c.fonts && c.fonts->iconFont;
        const float dpi = c.dpiScale;
        MenuResult result;
        if (!m_editingLoaded && c.settings) { m_editing = *c.settings; m_editingLoaded = true; }
        BeginScreen(c, theme.labels.settings.c_str());

        // Tema renkli kontroller
        const float frame[4] = { 1.0f, 1.0f, 1.0f, 0.07f };
        const float frameHot[4] = { theme.accent[0], theme.accent[1], theme.accent[2], 0.25f };
        ImGui::PushStyleColor(ImGuiCol_Text, Vec(theme.text));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, Vec(frame));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, Vec(frameHot));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, Vec(frameHot));
        ImGui::PushStyleColor(ImGuiCol_CheckMark, Vec(theme.accent));
        ImGui::PushStyleColor(ImGuiCol_SliderGrab, Vec(theme.accent));
        ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, Vec(theme.accent));
        ImGui::PushStyleColor(ImGuiCol_Header, Vec(frameHot));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, Vec(frameHot));
        ImGui::PushStyleColor(ImGuiCol_Button, Vec(frame));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Vec(frameHot));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, Vec(frameHot));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, Vec(theme.panel, 1.0f / std::max(theme.panel[3], 0.01f)));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f * dpi);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f * dpi, 7.0f * dpi));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f * dpi, 10.0f * dpi));
        ImGui::PushFont(nullptr, 17.0f);

        PlayerSettings& s = m_editing;
        const float labelWidth = 190.0f * dpi;
        auto row = [&](const char* text) {
            ImGui::AlignTextToFramePadding();
            ImGui::PushStyleColor(ImGuiCol_Text, Vec(theme.muted));
            ImGui::TextUnformatted(text);
            ImGui::PopStyleColor();
            ImGui::SameLine(labelWidth);
            ImGui::SetNextItemWidth(-1.0f);
        };
        auto section = [&](const char* text) {
            ImGui::Dummy(ImVec2(0.0f, 6.0f * dpi));
            ImGui::PushStyleColor(ImGuiCol_Text, Vec(theme.accent));
            ImGui::TextUnformatted(text);
            ImGui::PopStyleColor();
        };

        ImGui::BeginChild("##settings", ImVec2(0.0f, std::max(120.0f * dpi, ImGui::GetContentRegionAvail().y - 150.0f * dpi)), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
        if (m_focusNow) { ImGui::SetKeyboardFocusHere(); ImGui::SetNavCursorVisible(true); m_focusNow = m_focusFirst = false; }
        section("Görüntü");
        row("Tam ekran");
        ImGui::Checkbox("##fullscreen", &s.fullscreen);
        {
            char current[32];
            std::snprintf(current, sizeof(current), "%u × %u", s.width, s.height);
            row("Pencere boyutu");
            ImGui::BeginDisabled(s.fullscreen);
            if (ImGui::BeginCombo("##resolution", current))
            {
                for (const Resolution& r : Resolutions)
                {
                    char text[32];
                    std::snprintf(text, sizeof(text), "%u × %u", r.w, r.h);
                    if (ImGui::Selectable(text, r.w == s.width && r.h == s.height)) { s.width = r.w; s.height = r.h; }
                }
                ImGui::EndCombo();
            }
            ImGui::EndDisabled();
        }
        row("Grafik arayüzü");
        {
            int backend = s.backend == "opengl" ? 1 : 0;
            if (ImGui::Combo("##backend", &backend, "Direct3D 11\0OpenGL\0")) s.backend = backend == 1 ? "opengl" : "d3d11";
        }
        row("Dikey eşitleme");
        ImGui::Checkbox("##vsync", &s.vsync);
        row("Kenar yumuşatma (MSAA)");
        ImGui::Checkbox("##msaa", &s.antialiasing);
        row("Parlama (bloom)");
        ImGui::Checkbox("##bloom", &s.bloom);
        row("Bulutlar");
        {
            const char* ids[] = { "shell", "layered", "volumetric" };
            int cloud = 0;
            for (int i = 0; i < 3; ++i) if (s.clouds == ids[i]) cloud = i;
            if (ImGui::Combo("##clouds", &cloud, "İnce örtü (en hızlı)\0Katmanlı (yaklaşık yöntem)\0Hacimsel (en ayrıntılı)\0")) s.clouds = ids[cloud];
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Hacimsel: ışık bulutun içinde adım adım hesaplanır. Katmanlı: aynı bulut 12 saydam katmanda.\nİkisi de kalınlıklıdır, içinden geçilir ve yere gölge düşürür.");
        }
        row("Algılayıcı");
        {
            // Sahne bir kameraya ya da insan gözüne göre pozlanır (Graphics/PostProcess SensorModel).
            int sensor = s.sensor == "eye" ? 1 : 0;
            if (ImGui::Combo("##sensor", &sensor, "Kamera\0İnsan gözü\0")) s.sensor = sensor == 1 ? "eye" : "camera";
        }
        row("Ton eşleme");
        {
            const char* ids[] = { "agx", "pbrneutral", "aces", "reinhard" };
            int tm = 0;
            for (int i = 0; i < 4; ++i) if (s.toneMapper == ids[i]) tm = i;
            if (ImGui::Combo("##tonemap", &tm, "AgX (film)\0Khronos PBR Neutral\0ACES\0Reinhard\0")) s.toneMapper = ids[tm];
        }
        row("Pozlama dengelemesi");
        {
            float ev = std::log2(std::max(s.exposure, 0.01f));
            if (ImGui::SliderFloat("##exposure", &ev, -3.0f, 3.0f, "%+.1f EV")) s.exposure = std::exp2(ev);
        }
        row("Yörünge gösterimi");
        {
            const char* ids[] = { "off", "selected", "all" };
            int od = 1;
            for (int i = 0; i < 3; ++i) if (s.orbitDisplay == ids[i]) od = i;
            if (ImGui::Combo("##orbits", &od, "Kapalı\0Yalnız seçili hedef (Tab)\0Tüm yörüngeler\0")) s.orbitDisplay = ids[od];
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Seçili hedef: Tab ile seçilen nesnenin yörüngesi. Tümü: gezegenler, Ay ve işaretli araçlar.\nKendi aracınızın yörüngesi harita görünümündedir.");
        }
        row("Gösterim uzaklığı");
        {
            namespace OSel = Nebula::OrbitSelection;
            int cur = OSel::ParseRangeSetting(s.displayRange) + 1;   // 0 otomatik, 1.. basamaklar, son sınırsız
            std::string items = "Otomatik (kamera uzaklığına göre)";
            items.push_back('\0');
            for (int i = 0; i < OSel::RangeStepCount; ++i) { items += OSel::RangeLabel(OSel::RangeSteps[i]); items.push_back('\0'); }
            items += "Sınırsız";
            items.push_back('\0');
            if (ImGui::Combo("##range", &cur, items.c_str())) s.displayRange = OSel::RangeSettingName(cur - 1);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("İşaretler, Tab ile seçilebilen hedefler ve \"tüm yörüngeler\" bu uzaklıktaki nesnelerle sınırlı.\nOyunda F9 büyütür, F8 küçültür. Otomatik: haritada uzaklaştıkça genişler.");
        }
        row("Göz parlaması");
        ImGui::Checkbox("##glare", &s.glare);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ekranın gösteremediği parlaklığın (Güneş) gözdeki saçılımı (Spencer ve ark. 1995)");
        row("Gerçek ölçek görüş açısı");
        ImGui::Checkbox("##realscale", &s.realScaleFov);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Görüş açısı ekranın gözünüzde kapladığı açıya eşit olur: Güneş ve Ay gerçek boyunda görünür");
        if (s.realScaleFov)
        {
            row("Ekrana uzaklık");
            ImGui::SliderFloat("##eyedist", &s.eyeDistanceCm, 25.0f, 300.0f, "%.0f cm");
            row("Ekran yüksekliği");
            ImGui::SliderFloat("##screenh", &s.screenHeightCm, 0.0f, 150.0f, s.screenHeightCm > 0.0f ? "%.1f cm" : "ekrandan oku");
        }
        row("FPS göster");
        ImGui::Checkbox("##fps", &s.showFps);
        section("Ses");
        row("Ana ses");
        { int v = static_cast<int>(std::lround(s.masterVolume * 100.0f)); if (ImGui::SliderInt("##master", &v, 0, 100, "%d%%")) s.masterVolume = v / 100.0f; }
        row("Müzik");
        { int v = static_cast<int>(std::lround(s.musicVolume * 100.0f)); if (ImGui::SliderInt("##music", &v, 0, 100, "%d%%")) s.musicVolume = v / 100.0f; }
        const auto percent = [&](const char* label, const char* id, float& value, const char* tip) {
            row(label);
            int v = static_cast<int>(std::lround(value * 100.0f));
            if (ImGui::SliderInt(id, &v, 0, 100, "%d%%")) value = v / 100.0f;
            if (tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
        };
        percent("Efektler", "##effects", s.effectsVolume, "Motor, silah, patlama, uyarı ve istasyon sesleri");
        section("Kamera efektleri");
        percent("Ekran sarsıntısı", "##shake", s.cameraShake, "Patlama, isabet ve motor sarsıntısı (%0: kapalı)");
        percent("Ekran parlaması", "##flash", s.screenFlash, "Patlama ve hasar parlaması. Işığa duyarlıysanız kapatın.");
        percent("Denetleyici titreşimi", "##rumble", s.vibration, nullptr);
        row("Hızlanma görüş açısı");
        ImGui::Checkbox("##camfx", &s.cameraEffects);
        section("Kontroller");
        row("Fare hassasiyeti");
        ImGui::SliderFloat("##mouse", &s.mouseSensitivity, 0.2f, 3.0f, "%.2f");
        row("W / S dikey eksen ters");
        ImGui::Checkbox("##invertpitch", &s.invertPitch);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Kapalı: W burun aşağı, S burun yukarı. Açık: tersi.");
        // Tuş düzeni (sabit; Engine/Control/KeyLayout): tuş adları o anki klavye dilinde. Oyunda F1 aynı tabloyu açar.
        row("Tuş düzeni");
        ImGui::TextUnformatted("Oyunda F1");
        DrawKeyLayoutTable(dpi);
        section("Geliştirici");
        row("Geliştirici modu");
        ImGui::Checkbox("##devmode", &s.developerMode);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Oyun kolaylıkları (oyuna bağlı): ör. sonsuz yakıt, oyun alanı sınırı yok.");
        ImGui::EndChild();

        ImGui::PopFont();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(13);

        ImGui::Dummy(ImVec2(0.0f, 8.0f * dpi));
        if (MenuButton(((icons ? Glyph(GlyphCheck) + "   " : std::string()) + "Uygula").c_str(), nullptr))
        {
            if (c.settings) *c.settings = m_editing;
            result.action = MenuAction::ApplySettings;
        }
        if (MenuButton(((icons ? Glyph(GlyphBack) + "   " : std::string()) + theme.labels.back).c_str(), nullptr) || BackPressed())
            Open(m_returnScreen);
        EndScreen();
        return result;
    }

    MenuResult GameMenu::DrawAbout(const MenuContext& c)
    {
        const MenuTheme& theme = c.project->menu;
        const bool icons = c.fonts && c.fonts->iconFont;
        BeginScreen(c, theme.labels.about.c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, Vec(theme.text));
        ImGui::PushFont(nullptr, 18.0f);
        ImGui::TextWrapped("%s %s", c.project->name.c_str(), c.project->version.c_str());
        if (!c.project->developer.empty()) ImGui::TextWrapped("%s", c.project->developer.c_str());
        ImGui::Dummy(ImVec2(0.0f, 8.0f * c.dpiScale));
        if (!c.project->about.empty()) ImGui::TextWrapped("%s", c.project->about.c_str());
        ImGui::PopFont();
        ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(0.0f, 8.0f * c.dpiScale));
        ImGui::PushStyleColor(ImGuiCol_Text, Vec(theme.muted));
        ImGui::TextWrapped("Nebula motoru ile yapıldı.  Grafik: %s  ·  %s", c.backendName.c_str(), c.deviceName.c_str());
        ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(0.0f, 20.0f * c.dpiScale));
        if (MenuButton(((icons ? Glyph(GlyphBack) + "   " : std::string()) + theme.labels.back).c_str(), nullptr) || BackPressed()) Open(m_returnScreen);
        EndScreen();
        return {};
    }

    MenuResult GameMenu::DrawPause(const MenuContext& c)
    {
        const MenuTheme& theme = c.project->menu;
        const MenuLabels& L = theme.labels;
        const bool icons = c.fonts && c.fonts->iconFont;
        auto label = [&](unsigned glyph, const std::string& text) { return (icons ? Glyph(glyph) + "   " : std::string()) + text; };
        MenuResult result;
        BeginScreen(c, L.pauseTitle.c_str());
        if (MenuButton(label(GlyphPlay, L.resume).c_str(), nullptr)) result.action = MenuAction::Resume;
        if (MenuButton(label(GlyphRefresh, L.restart).c_str(), nullptr)) result.action = MenuAction::Restart;
        if (theme.showSettings && MenuButton(label(GlyphSettings, L.settings).c_str(), nullptr)) Open(MenuScreen::Settings);
        if (MenuButton(label(GlyphHome, L.mainMenu).c_str(), nullptr)) result.action = MenuAction::MainMenu;
        if (MenuButton(label(GlyphPower, L.quit).c_str(), nullptr)) result.action = MenuAction::Quit;
        // Esc: oyuna dön (açılış karesindeki Esc, menüyü açan tuştur; sayılmaz)
        if (m_transition > 0.3f && BackPressed()) result.action = MenuAction::Resume;
        EndScreen();
        return result;
    }

    MenuResult GameMenu::DrawResult(const MenuContext& c)
    {
        const MenuTheme& theme = c.project->menu;
        const MenuLabels& L = theme.labels;
        const bool icons = c.fonts && c.fonts->iconFont;
        auto label = [&](unsigned glyph, const std::string& text) { return (icons ? Glyph(glyph) + "   " : std::string()) + text; };
        MenuResult result;
        BeginScreen(c, m_result.title.c_str());
        if (!m_result.detail.empty())
        {
            const float ok[4] = { 0.35f, 0.85f, 0.45f, 1.0f };
            const float bad[4] = { 0.95f, 0.40f, 0.35f, 1.0f };
            ImGui::PushFont(nullptr, 19.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, Vec(m_result.success ? ok : bad));
            ImGui::TextWrapped("%s", m_result.detail.c_str());
            ImGui::PopStyleColor();
            ImGui::PopFont();
            ImGui::Dummy(ImVec2(0.0f, 18.0f * c.dpiScale));
        }
        if (m_result.success && m_result.hasNext && MenuButton(label(GlyphNext, "Sonraki bölüm").c_str(), nullptr))
            result = { MenuAction::PlayLevel, m_result.level + 1 };
        if (MenuButton(label(GlyphRefresh, "Tekrar oyna").c_str(), nullptr)) result = { MenuAction::PlayLevel, m_result.level };
        if (MenuButton(label(GlyphHome, L.mainMenu).c_str(), nullptr)) result.action = MenuAction::MainMenu;
        EndScreen();
        return result;
    }
}
