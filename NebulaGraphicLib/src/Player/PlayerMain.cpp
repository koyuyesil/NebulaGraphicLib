// Nebula Player — dışa aktarılan oyunun çalışma zamanı.
//
// Klasör düzeni (dışa aktarma çıktısı):
//   <Oyun>.exe              bu program
//   Game/game.json          proje: bölümler, menü teması, varsayılan ayarlar
//   Game/Scenes/*.nscene    bölümler (düzenleyicide hazırlanan sahneler)
//   Game/Assets/...         modeller, dokular
//   Game/scripts.dll        önceden derlenmiş C++ betikleri (varsa)
// Oyuncu ayarları ve ilerleme: %APPDATA%/<Oyun>/settings.json, progress.json.
//
// Komut satırı: --content <klasör>   içerik kökü (varsayılan: exe yanındaki Game)
//               --level <n>          menüyü atlayıp n. bölümü aç (0 tabanlı)
//               --scene <dosya>      game.json olmadan tek sahne oyna (düzenleyicinin "Oyunu test et"i)
//               --scripts <dll>      betik modülü (varsayılan: içerik kökündeki scripts.dll)
//               --windowed           tam ekran ayarı olsa da pencerede başlat (ayar dosyası değişmez)
//               --developer          geliştirici modunu bu oturum için aç (ayar dosyası değişmez)
//               --skymap             gök haritası (M) açık başlar

#include "../Engine/Graphics/PostProcess/PostProcessChain.h"
#include "../Engine/Graphics/Renderer/Renderer.h"
#include "../Engine/Scene/SceneSerializer.h"
#include "../Engine/Scripting/ScriptSystem.h"

#include "../Runtime/App/AppSettings.h"
#include "../Runtime/App/BackendFactory.h"
#include "../Runtime/App/Win32Window.h"
#include "../Runtime/Assets/ModelLibrary.h"
#include "../Runtime/Audio/MidiAudio.h"
#include "../Runtime/Camera/OrbitCamera.h"
#include "../Runtime/Core/Paths.h"
#include "../Runtime/Input/InputReader.h"
#include "../Runtime/Project/GameProject.h"
#include "../Runtime/Rendering/SceneView.h"
#include "../Runtime/Scene/GpuComputeBinding.h"
#include "../Runtime/Scene/SceneRuntime.h"
#include "../Runtime/UI/PilotHud.h"
#include "../Runtime/UI/GameHud.h"
#include "../Runtime/UI/CelestialHud.h"
#include "../Runtime/UI/GameMenu.h"
#include "../Runtime/UI/ImGuiLayer.h"
#include "../Runtime/UI/SystemFonts.h"

#include "imgui.h"
#include "imgui_impl_win32.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <thread>

using namespace NebulaApp;
namespace fs = std::filesystem;

#if defined(_WIN32)
// Çift GPU'lu dizüstülerde (NVIDIA Optimus / AMD PowerXpress) sürücüden yüksek performanslı GPU'yu ister.
extern "C"
{
    __declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

namespace
{
    enum class Mode { Menu, Playing, Paused, Result };

    struct CommandLine
    {
        std::string content;
        std::string scene;
        std::string scripts;
        int level = -1;
        bool windowed = false;
        bool developer = false;
        bool skyMap = false;
    };

    CommandLine ParseCommandLine(int argc, char** argv)
    {
        CommandLine cl;
        for (int i = 1; i < argc; ++i)
        {
            const std::string a = argv[i];
            auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
            if (a == "--content") cl.content = next();
            else if (a == "--scene") cl.scene = next();
            else if (a == "--scripts") cl.scripts = next();
            else if (a == "--windowed") cl.windowed = true;
            else if (a == "--developer") cl.developer = true;
            else if (a == "--skymap") cl.skyMap = true;
            else if (a == "--level") { try { cl.level = std::stoi(next()); } catch (...) {} }
        }
        return cl;
    }

    void ShowFatal(const std::string& text)
    {
        std::cerr << "[Hata] " << text << "\n";
#if defined(_WIN32)
        const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
        std::wstring w(static_cast<size_t>(std::max(n, 1)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, w.data(), n);
        MessageBoxW(nullptr, w.c_str(), L"Nebula", MB_ICONERROR | MB_OK);
#endif
    }

    std::wstring Widen(const std::string& s)
    {
#if defined(_WIN32)
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        std::wstring w(static_cast<size_t>(std::max(n, 1)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
        w.resize(static_cast<size_t>(std::max(n - 1, 0)));
        return w;
#else
        return std::wstring(s.begin(), s.end());
#endif
    }

    // Kamerayı sahneye sığdırır (düzenleyicideki "tüm sahneyi sığdır" ile aynı).
    void FrameScene(OrbitCamera& camera, const Nebula::Scene& scene, PrimitiveCache& primitives, float creaseAngle)
    {
        float radius = 0.5f;
        for (const Nebula::Entity& e : scene.Entities())
            if (e.active) radius = std::max(radius, static_cast<float>(Length(e.transform.position)) + SceneView::EntityRadius(e, primitives, creaseAngle));
        camera = OrbitCamera{};
        camera.Frame(radius);
    }
}

int main(int argc, char** argv)
{
    try
    {
        const CommandLine cl = ParseCommandLine(argc, argv);

        // ---- İçerik kökü ve proje ----
        fs::path content = cl.content.empty() ? Paths::ExecutableDirectory() / "Game" : fs::u8path(cl.content);
        if (cl.content.empty() && !fs::exists(content / GameProject::FileName) && fs::exists(Paths::ExecutableDirectory() / GameProject::FileName))
            content = Paths::ExecutableDirectory();
        if (!Paths::EnterContentRoot(content))
        {
            ShowFatal("Oyun içeriği bulunamadı: " + content.u8string());
            return 1;
        }

        GameProject project;
        std::string error;
        const bool hasProject = fs::exists(GameProject::FileName);
        if (hasProject && !project.Load(GameProject::FileName, &error))
        {
            ShowFatal("game.json okunamadı:\n" + error);
            return 1;
        }
        if (!cl.scene.empty())
        {
            // Tek sahne testi: proje bölüm listesi yerine bu sahne.
            GameLevel level;
            level.scene = cl.scene;
            level.title = fs::u8path(cl.scene).stem().u8string();
            project.levels = { level };
            if (!hasProject) project.name = level.title;
        }
        if (project.levels.empty()) project.menu.showLevelSelect = false;

        const fs::path userDir = Paths::UserDataDirectory(project.name);
        const std::string settingsPath = (userDir / "settings.json").u8string();
        const std::string progressPath = (userDir / "progress.json").u8string();
        PlayerSettings settings = project.defaults;
        {
            Json j;
            if (Json::LoadFile(settingsPath, j, nullptr)) settings.FromJson(j);
        }
        GameProgress progress;
        progress.Load(progressPath);

        // ---- Backend değişimleri arasında korunan durum ----
        MidiAudio audio;                   // betiklerden önce kurulur, sonra yıkılır (betikler sesleri susturur)
        audio.SetVolumes(settings.masterVolume, settings.musicVolume);
        Nebula::ScriptSystem scripts;
        scripts.SetAudio(&audio);
        scripts.SetDeveloperMode(settings.developerMode || cl.developer);
        {
            const fs::path module = cl.scripts.empty() ? Paths::ContentRoot() / "scripts.dll" : fs::u8path(cl.scripts);
            std::error_code ec;
            std::string scriptError;
            if (fs::exists(module, ec) && !scripts.LoadModule(module.u8string(), &scriptError))
                std::cerr << "[Betik] " << scriptError << "\n";
        }
        Nebula::Scene scene;               // oynanan bölüm (ya da menü arka planı)
        int currentLevel = -1;             // -1: menü arka planı
        Mode mode = Mode::Menu;
        GameMenu menu;
        SceneRuntime runtime;
        runtime.audio = &audio;
        KeyboardPoller keyboard;
        OrbitCamera camera;
        SkyMapState skyMap;                // gök haritası (M)
        skyMap.open = cl.skyMap;
        EffectSettings fx;
        fx.renderMode = RenderMode::Realistic;
        bool restart = false;
        bool firstRun = true;

        auto saveSettings = [&]() { std::string e; settings.ToJson().SaveFile(settingsPath, &e); };

        do
        {
            restart = false;
            CreatedBackend created = CreateBackend(IsBackendSupportedOnPlatform(settings.backend) ? settings.backend : std::string(OsDefaultBackend));
            const std::string backendName = GetBackendDisplayName(settings.backend);

#if defined(_WIN32)
            ImGui_ImplWin32_EnableDpiAwareness();
            g_windowEvents = WindowEvents{};
            AppWindow window(settings.width, settings.height, Widen(project.DisplayTitle()));
            if (settings.fullscreen && !cl.windowed) window.SetFullscreen(true);
            uint32_t width = settings.width, height = settings.height;
            window.GetClientSize(width, height);
            const float dpiScale = ImGui_ImplWin32_GetDpiScaleForHwnd(window.GetHandle());
#else
            uint32_t width = settings.width, height = settings.height;
            const float dpiScale = 1.0f;
#endif
            Nebula::Renderer renderer(std::move(created.backend));
            Nebula::BackendInitInfo init{};
            init.width = width;
            init.height = height;
#if defined(_WIN32)
            init.nativeWindow = window.GetHandle();
#endif
            init.antialiasingEnabled = settings.antialiasing;
            init.vsyncEnabled = settings.vsync;
            renderer.Initialize(init);

            ImGuiLayer ui;
#if defined(_WIN32)
            ui.Initialize(window.GetHandle(), renderer, dpiScale, nullptr);
#endif
            ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
            const SystemFonts fonts = LoadSystemFonts(17.0f, 40.0f);

            {
                // GPU kaynakları bu blokta yaşar: renderer.Shutdown()'dan önce serbest kalırlar.
                PrimitiveCache primitives(renderer, CreatePrimitivePipeline());
                GpuComputeBinding gpuCompute(renderer, runtime.physics);
                ModelLibrary models;
                const Nebula::MeshVolumeQuery meshVolume = MakeMeshVolumeQuery(primitives);
                SceneView view;
                view.Initialize(renderer, created.viewerShader);
                Nebula::PostProcessChain post;
                post.Initialize(renderer);
                auto sampleCount = [&]() { return settings.antialiasing ? renderer.GetMaxSampleCount() : 1u; };
                post.Resize(width, height, sampleCount());
                const std::string deviceName = renderer.GetDeviceDescription();

                // ---- Sahne geçişleri ----
                auto loadSceneFile = [&](const std::string& path) -> bool {
                    Nebula::Scene loaded;
                    std::string e;
                    if (!Nebula::SceneSerializer::Load(loaded, path, &e)) { std::cerr << "[Sahne] " << e << "\n"; return false; }
                    scripts.StopAll(&scene);
                    scene = std::move(loaded);
                    models.Resolve(scene, primitives);
                    runtime.Reset();
                    FrameScene(camera, scene, primitives, fx.creaseAngle);
                    return true;
                };
                auto showMenuBackground = [&]() {
                    currentLevel = -1;
                    std::string bg = project.menu.backgroundScene;
                    if (bg.empty() && !project.levels.empty()) bg = project.levels.front().scene;
                    if (bg.empty() || !loadSceneFile(bg)) { scripts.StopAll(&scene); scene = Nebula::Scene{}; }
                    audio.PlayMusic("menu");
                    camera.pitchDeg = 18.0f;
                };
                auto startLevel = [&](int index) {
                    if (index < 0 || index >= static_cast<int>(project.levels.size())) return;
                    if (!loadSceneFile(project.levels[static_cast<size_t>(index)].scene))
                    {
                        menu.ShowResult({ false, "Bölüm açılamadı", project.levels[static_cast<size_t>(index)].scene, index, false });
                        mode = Mode::Result;
                        return;
                    }
                    currentLevel = index;
                    audio.PlayMusic("");
                    progress.lastLevel = project.LevelId(static_cast<size_t>(index));
                    progress.Save(progressPath);
                    menu.Close();
                    mode = Mode::Playing;
                };
                auto finishLevel = [&](bool success, const std::string& detail) {
                    if (currentLevel < 0) return;
                    const Nebula::GameplayState& g = runtime.gameplay.State();
                    if (success)
                    {
                        LevelProgress& p = progress.Get(project.LevelId(static_cast<size_t>(currentLevel)));
                        p.completed = true;
                        if (p.bestTime <= 0.0 || g.time < p.bestTime) p.bestTime = g.time;
                        p.bestScore = std::max(p.bestScore, g.score);
                        progress.Save(progressPath);
                    }
                    LevelResult r;
                    r.success = success;
                    r.title = success ? "Görev tamamlandı" : "Görev başarısız";
                    r.detail = detail;
                    r.level = currentLevel;
                    r.hasNext = currentLevel + 1 < static_cast<int>(project.levels.size());
                    menu.ShowResult(r);
                    mode = Mode::Result;
                };
                auto applySettings = [&](const PlayerSettings& previous) {
                    saveSettings();
                    audio.SetVolumes(settings.masterVolume, settings.musicVolume);
                    scripts.SetDeveloperMode(settings.developerMode || cl.developer);
                    if (settings.backend != previous.backend) { restart = true; return; } // GPU kaynakları yeni API'de kurulur
#if defined(_WIN32)
                    if (settings.fullscreen != previous.fullscreen) window.SetFullscreen(settings.fullscreen);
                    if (!settings.fullscreen && (settings.width != previous.width || settings.height != previous.height))
                        window.SetClientSize(settings.width, settings.height);
#endif
                    if (settings.vsync != previous.vsync) renderer.SetVSyncEnabled(settings.vsync);
                    if (settings.antialiasing != previous.antialiasing)
                    {
                        renderer.SetAntiAliasingEnabled(settings.antialiasing);
                        post.Resize(width, height, sampleCount());
                    }
                };

                if (firstRun)
                {
                    firstRun = false;
                    if (cl.level >= 0 || !cl.scene.empty()) startLevel(std::max(cl.level, 0));
                    else { showMenuBackground(); menu.Open(MenuScreen::Main); }
                }
                else
                {
                    // Backend değişimi: aynı ekrandan sürer (sahne ve kamera korunur).
                    models.Resolve(scene, primitives);
                }

                auto lastFrame = std::chrono::steady_clock::now();
                const auto startTime = lastFrame;
                float fps = 0.0f, fpsTimer = 0.0f;
                int fpsFrames = 0;
                bool quit = false;

                while (!quit && !restart)
                {
#if defined(_WIN32)
                    if (!window.PumpMessages()) break;
                    if (window.IsMinimized())
                    {
                        std::this_thread::sleep_for(std::chrono::milliseconds(16));
                        lastFrame = std::chrono::steady_clock::now();
                        continue;
                    }
                    if (g_windowEvents.resizePending)
                    {
                        g_windowEvents.resizePending = false;
                        if (g_windowEvents.pendingWidth > 0 && g_windowEvents.pendingHeight > 0)
                        {
                            width = g_windowEvents.pendingWidth;
                            height = g_windowEvents.pendingHeight;
                            renderer.Resize(width, height);
                            post.Resize(width, height, sampleCount());
                        }
                    }
#endif
                    const auto now = std::chrono::steady_clock::now();
                    const float dt = std::min(std::chrono::duration<float>(now - lastFrame).count(), 0.1f);
                    lastFrame = now;
                    const float time = std::chrono::duration<float>(now - startTime).count();
                    fpsTimer += dt;
                    ++fpsFrames;
                    if (fpsTimer >= 0.5f) { fps = fpsFrames / fpsTimer; fpsTimer = 0.0f; fpsFrames = 0; }

                    ui.BeginFrame();
                    ImGuiIO& io = ImGui::GetIO();
                    models.Resolve(scene, primitives);
                    SceneRuntime::UpdateDerivedProperties(scene, meshVolume);

                    // ---- Oyun ----
                    if (mode == Mode::Playing)
                    {
                        FrameInput input;
#if defined(_WIN32)
                        keyboard.Poll(input.keys, GetForegroundWindow() == window.GetHandle());
#endif
                        input.game = ReadPlayerInput(camera, &input.keys);
                        if (HasCelestialMarkers(scene)) UpdateSkyMap(skyMap, input.keys);
                        runtime.Update(scene, input, dt, scripts.IsLoaded() ? &scripts : nullptr);
                        SceneRuntime::FollowCamera(scene, camera, dt, &runtime.gameplay);
                        Nebula::UpdateTrails(scene);

                        // Kamera: sol sürükleme döndürür, tekerlek yaklaştırır (oyuncu kontrolü klavyede).
                        if (!io.WantCaptureMouse)
                        {
                            const float k = 0.35f * settings.mouseSensitivity;
                            if (ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right))
                            {
                                // Fareyle döndürmek serbest kameraya geçirir (betiğin takip kamerası bırakır; C ile döner).
                                if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) runtime.gameplay.SetCameraFree(true);
                                camera.yawDeg -= io.MouseDelta.x * k;
                                camera.pitchDeg = std::clamp(camera.pitchDeg + io.MouseDelta.y * k, -85.0f, 85.0f);
                            }
                            if (io.MouseWheel != 0.0f && !skyMap.open) camera.distance = std::clamp(camera.distance * std::pow(0.88f, io.MouseWheel), 0.5f, 2000.0f);
                        }
                        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false) || input.keys.padPressed[7])
                        {
                            mode = Mode::Paused;
                            audio.StopAllTones();
                            menu.Open(MenuScreen::Pause);
                        }
                        const Nebula::GameplayState& g = runtime.gameplay.State();
                        if (g.finished || g.failed)
                        {
                            char detail[320];
                            std::snprintf(detail, sizeof(detail), "%s%sSüre %.1f s   ·   Puan %d", g.message.c_str(), g.message.empty() ? "" : "\n",
                                g.time, g.score);
                            audio.StopAllTones();
                            finishLevel(g.finished, detail);
                        }
                    }
                    else if (mode == Mode::Menu)
                    {
                        // Arka plan: sahne yavaşça döner (simülasyon çalışmaz).
                        camera.yawDeg += project.menu.orbitSpeedDeg * dt;
                    }

                    // ---- Menü ----
                    if (menu.Visible())
                    {
                        MenuContext mc;
                        mc.project = &project;
                        mc.progress = &progress;
                        PlayerSettings previous = settings;
                        mc.settings = &settings;
                        mc.fonts = &fonts;
                        mc.dpiScale = dpiScale;
                        mc.dt = dt;
                        mc.canResume = !progress.lastLevel.empty();
                        mc.deviceName = deviceName;
                        mc.backendName = backendName;
                        mc.audio = &audio;
                        const MenuResult r = menu.Draw(mc);
                        switch (r.action)
                        {
                        case MenuAction::PlayLevel: startLevel(r.level); break;
                        case MenuAction::Resume: menu.Close(); mode = Mode::Playing; break;
                        case MenuAction::Restart: startLevel(currentLevel); break;
                        case MenuAction::MainMenu: showMenuBackground(); menu.Open(MenuScreen::Main); mode = Mode::Menu; break;
                        case MenuAction::ApplySettings: applySettings(previous); break;
                        case MenuAction::Quit: quit = true; break;
                        default: break;
                        }
                    }

                    // ---- Çizim ----
                    Nebula::PostProcessSettings postSettings;
                    postSettings.bloomEnabled = settings.bloom;
                    postSettings.bloomThreshold = 1.0f;   // HDR: yalnız gerçekten parlak yüzeyler (ışık, yayıcı) parlar
                    postSettings.bloomIntensity = 0.8f;
                    postSettings.exposure = settings.exposure;
                    const float aspect = static_cast<float>(width) / static_cast<float>(std::max(1u, height));
                    const float radius = SceneView::SceneRadius(scene, primitives, fx.creaseAngle);
                    SceneViewParams vp;
                    vp.scene = &scene;
                    vp.primitives = &primitives;
                    vp.fx = &fx;
                    vp.camera = &camera;
                    vp.frame = SceneView::MakeFrame(camera, aspect, radius, time, scene.environment.background,
                        static_cast<float>(std::max(1u, height)));
                    vp.dpiScale = dpiScale;
                    vp.showGrid = false;
                    vp.simulationTime = runtime.physics.GetDiagnostics().time;
                    vp.pilot = mode == Mode::Playing ? &runtime.pilot : nullptr;
                    view.Prepare(renderer, vp);
                    const float* bg = scene.environment.background;
                    const float clear[4] = { SrgbToLinear(bg[0]), SrgbToLinear(bg[1]), SrgbToLinear(bg[2]), 1.0f };
                    post.BeginScene(clear);
                    view.Draw(renderer, vp);
                    renderer.Flush();
                    post.Finish(postSettings, nullptr);

                    ImVec4 hudBounds(0.0f, 0.0f, -1.0f, 0.0f);
                    if (mode == Mode::Playing && (Nebula::GameplaySystem::HasGameplay(scene) || !scripts.Hud().empty()))
                        hudBounds = DrawGameHud(ImGui::GetForegroundDrawList(), ImVec2(0.0f, 0.0f), runtime.gameplay.State(), dpiScale, "Esc / Start: menü",
                            &scripts.Hud());
                    if (mode == Mode::Playing)
                    {
                        // Gök cisimleri ve işaretler (▼; HUD panelinden kaçınır), gök haritası (M) en üstte.
                        ImDrawList* fg = ImGui::GetForegroundDrawList();
                        DrawSceneMarkers(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, vp.frame, dpiScale, &hudBounds);
                        DrawSkyMap(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, skyMap, dpiScale);
                        DrawTimeWarpHud(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, runtime.timeWarp, dpiScale);
                        if (!skyMap.open)
                            DrawPilotHud(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, vp.frame, runtime.pilot, runtime.physics.GetDiagnostics().time, dpiScale);
                        if (HasCelestialMarkers(scene) && !skyMap.open)
                        {
                            const char* hint = "M: gök haritası";
                            const ImVec2 ts = ImGui::CalcTextSize(hint);
                            fg->AddText(ImVec2(io.DisplaySize.x - ts.x - 12.0f * dpiScale, io.DisplaySize.y - ts.y - 10.0f * dpiScale), IM_COL32(200, 210, 230, 170), hint);
                        }
                    }
                    if (settings.showFps)
                    {
                        char text[32];
                        std::snprintf(text, sizeof(text), "%.0f FPS", fps);
                        const ImVec2 size = ImGui::CalcTextSize(text);
                        ImGui::GetForegroundDrawList()->AddText(ImVec2(io.DisplaySize.x - size.x - 12.0f * dpiScale, 8.0f * dpiScale),
                            IM_COL32(255, 255, 255, 200), text);
                        // Geliştirici: gezegen LOD öbek sayıları (ağaçtaki, çizilen, kurulmayı bekleyen, toplam kurulan).
                        const PlanetRenderer::Stats ps = view.Pbr().PlanetStats();
                        if ((settings.developerMode || cl.developer) && ps.nodes > 0)
                        {
                            char lod[96];
                            std::snprintf(lod, sizeof(lod), "LOD: %zu öbek, %zu çizilen, %zu bekleyen, %zu kurulan", ps.nodes, ps.drawn, ps.pending, ps.built);
                            const ImVec2 ls = ImGui::CalcTextSize(lod);
                            ImGui::GetForegroundDrawList()->AddText(ImVec2(io.DisplaySize.x - ls.x - 12.0f * dpiScale, 8.0f * dpiScale + size.y + 2.0f * dpiScale),
                                IM_COL32(255, 255, 255, 160), lod);
                        }
                    }
                    ui.Render();
                    renderer.EndFrame();
                }

                if (!restart) scripts.StopAll(&scene);
                gpuCompute.Release();
                primitives.Clear();
                view.Shutdown();
                post.Shutdown();
                if (!restart)
                {
                    ui.Shutdown();
                    renderer.Shutdown();
                    break;
                }
            }
            ui.Shutdown();
            renderer.Shutdown();
        } while (restart);

        saveSettings();
        progress.Save(progressPath);
        return 0;
    }
    catch (const std::exception& e)
    {
        ShowFatal(e.what());
        return 1;
    }
}
