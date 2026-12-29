// NebulaTests (hudwidgets): tıklanabilir göstergeler, penceresiz ImGui bağlamıyla.
//   - Çubuktaki her düğmeye fareyle basılınca karşılığı olan eylem döner; boş yere basınca dönmez.
//   - Göstergeler farenin üstünde olduğu bilgisini yalnız ekler: sonra çizilen gösterge öncekinin bilgisini silmez.
//   - Etkileşim kapalıyken (yakalama, menü) düğme çalışmaz.
#include "TestRegistry.h"
#include "Runtime/UI/GameHud.h"
#include "Runtime/UI/MapOverlay.h"
#include "Runtime/UI/ViewToolbar.h"

#include <cstdio>
#include <functional>
#include <set>

namespace
{
    using namespace NebulaApp;
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %g, beklenen %g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }

    // Fareyi (x, y)'ye götürüp bir kare basar; draw o karede çizilir.
    void Press(float x, float y, const std::function<void(ImDrawList*)>& draw)
    {
        ImGuiIO& io = ImGui::GetIO();
        for (int step = 0; step < 3; ++step)
        {
            io.AddMousePosEvent(x, y);
            if (step == 1) io.AddMouseButtonEvent(0, true);
            if (step == 2) io.AddMouseButtonEvent(0, false);
            ImGui::NewFrame();
            draw(ImGui::GetForegroundDrawList());
            ImGui::EndFrame();
        }
    }

    int Run(int, char**)
    {
        fails = 0;
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1280.0f, 720.0f);
        io.DeltaTime = 1.0f / 60.0f;
        unsigned char* pixels = nullptr;
        int w = 0, h = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
        HudInput hud;

        // Ekranı düğme boyundan sık bir ızgarayla tarar: hangi eylemler tıklanabiliyor.
        std::set<int> toolbar, times, modes;
        bool focus = false;
        ToolbarState bar;
        bar.range = "100 000 km";
        bar.orbits = "selected";
        const Nebula::Scene scene;
        MapViewState map;
        map.open = true;
        map.mode = MapCameraMode::Observer;   // "Ortala" yalnız bu kipte ve kaydırma varken çizilir
        map.pan = { 1.0, 0.0, 0.0 };
        const std::vector<Nebula::EntityId> options{ Nebula::InvalidEntity };
        bool recenter = false;
        for (float y = 620.0f; y < 720.0f; y += 9.0f)
            for (float x = 1000.0f; x < 1280.0f; x += 9.0f)
                Press(x, y, [&](ImDrawList* l) { hud.Begin(true); toolbar.insert(int(DrawViewToolbar(l, io.DisplaySize, bar, hud, 1.0f))); });
        for (float x = 480.0f; x < 800.0f; x += 9.0f)
            Press(x, 22.0f, [&](ImDrawList* l) { hud.Begin(true); times.insert(int(DrawTimeControls(l, ImVec2(0, 0), io.DisplaySize, false, hud, 1.0f))); });
        for (float y = 600.0f; y < 700.0f; y += 9.0f)
            for (float x = 300.0f; x < 980.0f; x += 9.0f)
                Press(x, y, [&](ImDrawList* l) {
                    hud.Begin(true);
                    const MapBarChoice c = DrawMapFocusBar(l, ImVec2(0, 0), io.DisplaySize, scene, options, map, 1.0f, -1.0f, hud);
                    if (c.modeChosen) modes.insert(int(c.mode));
                    focus = focus || c.focusChosen;
                    recenter = recenter || c.recenter;
                });
        Check(toolbar.size() == 7, "araç çubuğu: altı eylemin hepsi tıklanabilir (+ boş)", double(toolbar.size()), 7);
        Check(times.size() == 4, "zaman düğmeleri: yavaşlat, duraklat, hızlandır (+ boş)", double(times.size()), 4);
        Check(modes.size() == size_t(MapCameraMode::Count), "harita kamerasının üç kipi tıklanabilir", double(modes.size()), double(MapCameraMode::Count));
        Check(focus, "odak düğmesi tıklanabilir", focus, 1);
        Check(recenter, "ortala düğmesi tıklanabilir", recenter, 1);

        bool first = false, second = true;
        Press(100.0f, 100.0f, [&](ImDrawList*) {
            hud.Begin(true);
            hud.Over(ImVec2(50, 50), ImVec2(150, 150));
            first = hud.hovered;
            hud.Over(ImVec2(400, 400), ImVec2(500, 500));
            second = hud.hovered;
        });
        Check(first && second, "sonraki gösterge farenin öncekinde olduğu bilgisini silmez", first && second, 1);
        bool clicked = false;
        Press(110.0f, 110.0f, [&](ImDrawList* l) { hud.Begin(false); clicked = clicked || HudButton(l, ImVec2(100, 100), "Deneme", false, hud, 1.0f); });
        Check(!clicked && !hud.hovered, "etkileşim kapalıyken düğme çalışmaz", clicked, 0);
        ImGui::DestroyContext();
        std::printf("\nSonuç: %s (%d hata)\n", fails ? "BAŞARISIZ" : "TAMAM", fails);
        return fails ? 1 : 0;
    }
}

NEBULA_TEST(hudwidgets, "Göstergelerdeki düğmeler: harita kamerası, zaman, araç çubuğu ve fare tutma", Run, false)
