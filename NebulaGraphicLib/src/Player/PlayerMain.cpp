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
//               --capture <json>     yakalama senaryosu: arayüzsüz görüntü + telemetri yazar, bitince çıkar
//                                    (Runtime/Capture/CaptureSession.h)

#include "../Engine/Gameplay/GameplaySystem.h"
#include "../Engine/Physics/CelestialFrame.h"
#include "../Engine/Graphics/PostProcess/PostProcessChain.h"
#include "../Engine/Graphics/Renderer/Renderer.h"
#include "../Engine/Scene/SceneSerializer.h"
#include "../Engine/Scripting/ScriptSystem.h"

#include "../Runtime/Camera/RealScale.h"
#include "../Runtime/App/AppSettings.h"
#include "../Runtime/App/BackendFactory.h"
#include "../Runtime/App/Win32Window.h"
#include "../Runtime/Assets/ModelLibrary.h"
#include "../Runtime/Audio/MidiAudio.h"
#include "../Runtime/Camera/OrbitCamera.h"
#include "../Runtime/Capture/CaptureSession.h"
#include "../Runtime/Capture/SkyTelemetry.h"
#include "../Engine/Vehicle/Thrusters.h"
#include "../Engine/Vehicle/VehicleController.h"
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
#include "../Runtime/UI/LoadingScreen.h"
#include "../Runtime/UI/ImGuiLayer.h"
#include "../Runtime/UI/SystemFonts.h"

#include "imgui.h"
#include "imgui_impl_win32.h"

#include <ctime>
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
    enum class Mode { Menu, Loading, Playing, Paused, Result };

    struct CommandLine
    {
        std::string content;
        std::string scene;
        std::string scripts;
        std::string capture;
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
            else if (a == "--capture") cl.capture = next();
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
        CommandLine cl = ParseCommandLine(argc, argv);

        // Yakalama senaryosu: yol içerik köküne girmeden önce çözülür (göreli yollar başlatılan klasöre göredir).
        CaptureScenario captureScenario;
        CaptureSession capture;
        std::string captureOutput;
        if (!cl.capture.empty())
        {
            std::string e;
            const fs::path file = fs::absolute(fs::u8path(cl.capture));
            if (!captureScenario.Load(file.u8string(), &e))
            {
                std::cerr << "[Yakalama] " << e << "\n";
                return 2;
            }
            if (cl.scene.empty()) cl.scene = captureScenario.scene;
            cl.windowed = true;
        }

        // ---- İçerik kökü ve proje ----
        fs::path content = cl.content.empty() ? Paths::ExecutableDirectory() / "Game" : fs::u8path(cl.content);
        if (cl.content.empty() && !fs::exists(content / GameProject::FileName) && fs::exists(Paths::ExecutableDirectory() / GameProject::FileName))
            content = Paths::ExecutableDirectory();
        if (!Paths::EnterContentRoot(content))
        {
            ShowFatal("Oyun içeriği bulunamadı: " + content.u8string());
            return 1;
        }
        if (!cl.capture.empty())
        {
            const fs::path out = fs::u8path(captureScenario.output);
            captureOutput = (out.is_absolute() ? out : Paths::ContentRoot() / out).u8string();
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
        // Yakalama oyuncunun ilerlemesini değiştirmez: ilerleme geçici klasöre yazılır.
        const std::string progressPath = cl.capture.empty() ? (userDir / "progress.json").u8string()
            : (fs::temp_directory_path() / "nebula_capture_progress.json").u8string();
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
        LoadingState loading;              // bölüm / menü arka planı yüklemesi (adım adım, pencere yanıt verir)
        Nebula::Scene staged;              // yüklenmekte olan sahne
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

        // Yakalamada oyuncu ayarları dosyaya yazılmaz (pencere boyutu, dikey eşitleme yalnız bu oturum için değişir).
        float viewZoom = 1.0f, lastBaseFov = 50.0f, lastAppliedFov = -1.0f;   // Shift + tekerlek yakınlaştırması
        bool simPaused = false;   // oyun içi duraklatma (menü açmadan)
        // Görev başarıyla bitince benzetim durmaz: sonuç alt ortada bildirilir, "Sonraki bölüm" düğmesi çıkar. Sonraki bölüm
        // kendi sahnesinden açılır; bitişten sonra akan benzetim onu etkilemez. Bitişten AutoPauseSeconds (gerçek zaman) sonra
        // benzetim kendiliğinden duraklar (devam: K).
        struct LevelDone { bool active = false; std::string detail; bool hasNext = false; float elapsed = 0.0f; bool autoPaused = false; } levelDone;
        constexpr float AutoPauseSeconds = 180.0f;
        bool captureFinishLogged = false;
        auto saveSettings = [&]() { if (!cl.capture.empty()) return; std::string e; settings.ToJson().SaveFile(settingsPath, &e); };
        if (!cl.capture.empty())
        {
            if (captureScenario.width > 0) settings.width = captureScenario.width;
            if (captureScenario.height > 0) settings.height = captureScenario.height;
            settings.vsync = false;
        }

        do
        {
            restart = false;
            CreatedBackend created = CreateBackend(IsBackendSupportedOnPlatform(settings.backend) ? settings.backend : std::string(OsDefaultBackend));
            const std::string backendName = GetBackendDisplayName(settings.backend);

#if defined(_WIN32)
            ImGui_ImplWin32_EnableDpiAwareness();
            g_windowEvents = WindowEvents{};
            AppWindow window(settings.width, settings.height, Widen(project.WindowTitle()));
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
                // Yükleme isteği: asıl iş döngüde adım adım yapılır (stepLoading); her adımdan sonra kare sunulur.
                auto beginLoad = [&](int index) {
                    levelDone = LevelDone{};
                    simPaused = false;
                    std::string title, description;
                    if (index >= 0)
                    {
                        const GameLevel& l = project.levels[static_cast<size_t>(index)];
                        title = l.title;
                        description = l.description;
                    }
                    loading.Begin(index, title, description);
                    menu.Close();
                    audio.StopAllTones();
                    audio.PlayMusic(index >= 0 ? "" : "menu");
                    mode = Mode::Loading;
                };
                auto showMenuBackground = [&]() { beginLoad(-1); };
                auto startLevel = [&](int index) {
                    if (index < 0 || index >= static_cast<int>(project.levels.size())) return;
                    beginLoad(index);
                };
                auto loadFailed = [&](const std::string& path, const std::string& why) {
                    std::cerr << "[Sahne] " << path << ": " << why << "\n";
                    const int index = loading.level;
                    loading.Finish();
                    if (index >= 0)
                    {
                        menu.ShowResult({ false, "Bölüm açılamadı", path, index, false });
                        mode = Mode::Result;
                    }
                    else
                    {
                        scripts.StopAll(&scene);
                        scene = Nebula::Scene{};
                        currentLevel = -1;
                        menu.Open(MenuScreen::Main);
                        mode = Mode::Menu;
                    }
                };
                auto loadFinished = [&]() {
                    const int index = loading.level;
                    loading.Finish();
                    currentLevel = index;
                    if (index >= 0)
                    {
                        progress.lastLevel = project.LevelId(static_cast<size_t>(index));
                        progress.Save(progressPath);
                        mode = Mode::Playing;
                    }
                    else
                    {
                        menu.Open(MenuScreen::Main);
                        mode = Mode::Menu;
                    }
                };
                // Bir yükleme adımı. Adımlar kısa tutulur (en uzunu ilk çizimdeki doku ve gölge hazırlığı, ~3 s); aralarda
                // pencere mesajları işlenir. Isınma: sahne arkada çizilir, gezegen öbekleri kurulana dek ekran kalkmaz.
                auto stepLoading = [&](float dt) {
                    std::string path;
                    if (loading.level >= 0) path = project.levels[static_cast<size_t>(loading.level)].scene;
                    else
                    {
                        // Menü arka planı: son girilen chapter'ın bölümü (yeri ve tarihi), yoksa projenin arka plan sahnesi.
                        path = project.menu.backgroundScene;
                        for (size_t i = 0; i < project.levels.size(); ++i)
                            if (project.LevelId(i) == progress.lastLevel && project.levels[i].Playable() && !project.levels[i].chapter.empty())
                                path = project.levels[i].scene;
                        if (path.empty() && !project.levels.empty()) path = project.levels.front().scene;
                    }
                    switch (loading.step)
                    {
                    case 0:   // ilk kare: ekran görünsün
                        loading.Advance(0.05f, "Sahne okunuyor");
                        break;
                    case 1:
                    {
                        std::string e;
                        staged = Nebula::Scene{};
                        if (path.empty()) { loadFailed(path, "sahne yok"); return; }
                        if (!Nebula::SceneSerializer::Load(staged, path, &e)) { loadFailed(path, e); return; }
                        loading.Advance(0.2f, "Modeller yükleniyor");
                        break;
                    }
                    case 2:
                        scripts.StopAll(&scene);
                        scene = std::move(staged);
                        staged = Nebula::Scene{};
                        models.Resolve(scene, primitives);
                        runtime.Reset();
                        FrameScene(camera, scene, primitives, fx.creaseAngle);
                        if (loading.level < 0)
                        {
                            // Menü arka planı: kamera ayarı projeden; gök çerçeveli sahnede efemeris tarihi bugün (simülasyon
                            // menüde çalışmaz, gök cisimleri bir kez konur).
                            camera.pitchDeg = project.menu.cameraPitchDeg;
                            if (path != project.menu.backgroundScene)
                            {
                                // Bölüm sahnesi: kamera aracın çevresinde döner (sahnenin tamamı gök cisimleriyle AU ölçeğindedir).
                                if (const Nebula::Entity* v = scene.Find(Nebula::GameplaySystem::CameraTarget(scene)))
                                {
                                    camera.target = v->transform.position;
                                    camera.distance = 40.0f;
                                }
                            }
                            else if (project.menu.cameraDistance > 0.0)
                                camera.distance = static_cast<float>(std::min<double>(project.menu.cameraDistance, OrbitCamera::MaxDistance));
                            if (scene.environment.celestialFrame)
                            {
                                if (project.menu.currentDate)
                                    scene.environment.epochJd = 2440587.5 + static_cast<double>(std::time(nullptr)) / 86400.0;   // Unix çağı = JD 2440587,5
                                Nebula::CelestialFrame::Update(scene, scene.environment.epochJd);
                            }
                        }
                        view.Pbr().SetAssetRoot(Paths::ContentRoot());
                        view.Pbr().BeginWarmUp(scene, primitives);
                        loading.Advance(0.3f, "Modeller ve dokular hazırlanıyor");
                        break;
                    case 3:   // ısınma: aydınlatılmış mesh'ler ve dokular, kare başına ~80 ms
                    {
                        const bool done = view.Pbr().WarmUp(0.08);
                        const size_t n = view.Pbr().WarmUpTotal(), k = view.Pbr().WarmUpDone();
                        char text[96];
                        std::snprintf(text, sizeof(text), "Modeller ve dokular hazırlanıyor (%zu / %zu)", k, n);
                        loading.Advance(n ? 0.3f + 0.3f * float(k) / float(n) : 0.6f, text);
                        if (!done) return;
                        loading.Advance(0.6f, "Arazi ve gölgeler hazırlanıyor");
                        break;
                    }
                    case 4:   // metin ekrana çıksın; ilk sahne çizimi sonraki karede
                        break;
                    default:
                    {
                        ++loading.warmFrames;
                        if (loading.level >= 0) SceneRuntime::FollowCamera(scene, camera, dt, &runtime.gameplay);
                        const PlanetRenderer::Stats ps = view.Pbr().PlanetStats();
                        const size_t total = ps.built + ps.pending;
                        if (total > 0)
                        {
                            char text[96];
                            std::snprintf(text, sizeof(text), "Arazi hazırlanıyor (%zu / %zu öbek)", ps.built, total);
                            loading.Advance(0.6f + 0.4f * float(ps.built) / float(total), text);
                        }
                        else loading.Advance(0.6f, "Arazi hazırlanıyor");
                        // Bekleyen öbeklerin yerinde üst öbekleri çizilir (PlanetRenderer): yüzeyde boşluk kalmaz. Bu yüzden
                        // hepsi beklenmez; %90'ı kurulunca ya da ısınma 8 s'yi geçince oyun başlar.
                        loading.warmSeconds += dt;
                        const bool terrainReady = ps.nodes == 0 || ps.pending == 0 || (total > 0 && ps.built * 10 >= total * 9);
                        if (loading.warmFrames >= 3 && (terrainReady || loading.warmSeconds > 8.0f)) { loadFinished(); return; }
                        break;
                    }
                    }
                    ++loading.step;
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
                    std::cout << "[Görev] " << (success ? "tamamlandı" : "başarısız") << ": " << detail << "\n";
                    if (success)
                    {
                        levelDone.active = true;
                        levelDone.detail = detail;
                        levelDone.hasNext = currentLevel + 1 < static_cast<int>(project.levels.size());
                        return;   // benzetim sürer (sonuç ekranı yok)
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
                    else showMenuBackground();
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

                // ---- Yakalama senaryosu (--capture) ----
                Nebula::EntityId captureTarget = Nebula::InvalidEntity;
                bool captureObserverSet = false;
                DVec3 captureObserver{ 0, 0, 0 };
                std::string captureNote;
                CaptureSession::FrameDirective captureDirective;
                Nebula::PostProcessSettings lastPostSettings;
                CaptureHost captureHost;
                captureHost.simulationTime = [&]() { return runtime.physics.GetDiagnostics().time; };
                captureHost.step = [&](double h) {
                    FrameInput none;
                    runtime.Update(scene, none, static_cast<float>(h), scripts.IsLoaded() ? &scripts : nullptr);
                };
                captureHost.applyShot = [&](const CaptureShot& shot) {
                    captureTarget = Nebula::InvalidEntity;
                    captureNote.clear();
                    Nebula::Thrusters::SetPreviewGroup(shot.thrusterPreview);
                    if (shot.site.set)
                    {
                        // Gözlemci: yer ve an değişir, kamera gözlemcinin başında.
                        const double t = runtime.physics.GetDiagnostics().time;
                        captureObserverSet = ApplyObserverSite(scene, shot.site.latitudeDeg, shot.site.longitudeDeg, shot.site.heightM,
                            shot.site.utcJd, t, captureObserver);
                        if (!captureObserverSet) captureNote = "sahne gök çerçeveli Dünya sahnesi değil: site uygulanmadı";
                        runtime.gameplay.SetCameraFree(true);
                        camera.distance = 0.5f;
                        camera.target = captureObserver;
                    }
                    if (shot.camera.fovDeg > 0.0f) camera.fovDeg = shot.camera.fovDeg;
                    if (shot.look.set)
                    {
                        const DVec3 eye = captureObserverSet ? captureObserver : camera.EyeWorld();
                        double az = shot.look.azimuthDeg, alt = shot.look.altitudeDeg;
                        if (!shot.look.body.empty() && !BodyHorizon(scene, shot.look.body, eye, az, alt))
                            captureNote = "cisim bulunamadı: " + shot.look.body;
                        else if (!shot.look.body.empty() && alt < 0.0)
                            captureNote = shot.look.body + " ufkun altında (" + std::to_string(alt) + "°)";
                        LookAtHorizon(camera, az, alt);
                        runtime.gameplay.SetCameraFree(true);
                    }
                    if (!shot.camera.set) return;
                    runtime.gameplay.SetCameraFree(true);
                    if (!shot.look.set)   // bakış (look) verildiyse yön ondan gelir
                    {
                        camera.yawDeg = shot.camera.yawDeg;
                        camera.pitchDeg = std::clamp(shot.camera.pitchDeg, -89.0f, 89.0f);
                    }
                    if (shot.camera.distance > 0.0f && !shot.site.set) camera.distance = shot.camera.distance;
                    if (shot.camera.fovDeg > 0.0f) camera.fovDeg = shot.camera.fovDeg;
                    if (!shot.camera.target.empty())
                        for (const Nebula::Entity& e : scene.Entities())
                            if (e.name == shot.camera.target) { captureTarget = e.id; break; }
                };
                captureHost.streamingIdle = [&]() { return view.Pbr().PlanetStats().pending == 0; };
                captureHost.grab = [&](const CaptureShot& shot, bool wantHdr, std::vector<float>& ldr, std::vector<float>& hdr, uint32_t& w,
                                       uint32_t& h, Json& t) {
                    if (!renderer.ReadRenderTarget(nullptr, ldr, w, h)) return false;
                    if (wantHdr)
                    {
                        uint32_t hw = 0, hh = 0;
                        if (!renderer.ReadRenderTarget(post.SceneColor(), hdr, hw, hh) || hw != w || hh != h) hdr.clear();
                    }
                    const double simTime = runtime.physics.GetDiagnostics().time;
                    t.Set("time", simTime);
                    t.Set("backend", backendName);
                    t.Set("device", deviceName);
                    Json cam = Json::MakeObject();
                    const DVec3 eye = camera.EyeWorld();
                    const Vec3 fwd = camera.Forward();
                    Json eyeJ = Json::MakeArray(); eyeJ.Push(eye.x); eyeJ.Push(eye.y); eyeJ.Push(eye.z);
                    Json tgtJ = Json::MakeArray(); tgtJ.Push(camera.target.x); tgtJ.Push(camera.target.y); tgtJ.Push(camera.target.z);
                    Json fwdJ = Json::MakeArray(); fwdJ.Push(fwd.x); fwdJ.Push(fwd.y); fwdJ.Push(fwd.z);
                    cam.Set("eye", eyeJ);
                    cam.Set("target", tgtJ);
                    cam.Set("forward", fwdJ);
                    cam.Set("yawDeg", camera.yawDeg);
                    cam.Set("pitchDeg", camera.pitchDeg);
                    cam.Set("distance", camera.distance);
                    cam.Set("fovDeg", camera.fovDeg);
                    cam.Set("firstPerson", camera.firstPerson);
                    t.Set("camera", cam);
                    Json ex = Json::MakeObject();
                    ex.Set("auto", lastPostSettings.autoExposure);
                    ex.Set("compensation", lastPostSettings.exposure);
                    float logE = 0.0f, logL = 0.0f;
                    if (lastPostSettings.autoExposure && post.ReadExposure(logE, logL))
                    {
                        ex.Set("log2E", logE);
                        ex.Set("log2MeasuredLuminance", logL);
                    }
                    if (lastPostSettings.autoExposure && post.ReadExposure(logE, logL))
                        ex.Set("ev100", Nebula::PostProcessChain::EV100FromLog2E(logE, lastPostSettings.luminanceScale));
                    ex.Set("luminanceScale", lastPostSettings.luminanceScale);
                    ex.Set("sensor", Nebula::SensorModelName(lastPostSettings.sensor));
                    ex.Set("toneMapper", Nebula::ToneMapperName(lastPostSettings.toneMapper));
                    ex.Set("bloom", lastPostSettings.bloomEnabled);
                    t.Set("exposure", ex);
                    if (!captureNote.empty()) t.Set("note", captureNote);
                    if (scene.environment.celestialFrame)
                    {
                        Json sky = SkyToJson(scene, camera, simTime, w, h, scene.environment.starCatalog);
                        if (shot.site.set)
                        {
                            Json site = Json::MakeObject();
                            site.Set("label", shot.site.label);
                            site.Set("latitudeDeg", shot.site.latitudeDeg);
                            site.Set("longitudeDeg", shot.site.longitudeDeg);
                            site.Set("heightM", shot.site.heightM);
                            site.Set("utcJulianDate", shot.site.utcJd);
                            sky.Set("site", site);
                        }
                        t.Set("sky", sky);
                    }
                    if (Nebula::Entity* v = scene.Find(runtime.pilot.vehicle))
                        if (v->active && v->vehicle)
                        {
                            Nebula::VehicleObservation o = Nebula::VehicleController::Observe(scene, *v, &runtime.pilot, simTime);
                            o.timeWarp = runtime.timeWarp.Rate();
                            Json obs = ObservationToJson(o);
                            obs.Set("entity", v->name);
                            obs.Set("freeStages", FreeStagesToJson(scene, *v));
                            // RCS eyleyicileri (Physics/Actuators): son adımda yanan nozul sayısı ve toplam düzey.
                            int lit = 0;
                            double sum = 0.0;
                            for (float l : v->vehicle->state.rcsLevels) { lit += l > 0.0f; sum += l; }
                            obs.Set("rcsActuators", static_cast<double>(v->vehicle->spec.rcs.Size()));
                            obs.Set("rcsLit", static_cast<double>(lit));
                            obs.Set("rcsLevelSum", sum);
                            t.Set("vehicle", obs);
                            t.Set("particles", static_cast<double>(scene.particles.Items().size()));
                            t.Set("particleCapacity", static_cast<double>(scene.particles.capacity));
                        }
                    return true;
                };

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
                    captureDirective = CaptureSession::FrameDirective{};
                    if (mode == Mode::Playing && !cl.capture.empty() && !capture.Active() && !capture.Finished())
                    {
                        capture.Start(captureScenario, captureOutput);
                        std::cout << "[Yakalama] " << captureScenario.name << ": " << captureScenario.shots.size() << " çekim -> " << captureOutput << "\n";
                    }
                    if (mode == Mode::Playing && capture.Active())
                    {
                        // Simülasyonu yalnız oturum ilerletir; girdi ve menü yok.
                        captureDirective = capture.BeginFrame(captureHost);
                        // Başarılı bitiş yakalamada da bildirilir (benzetim sürer; arayüzlü çekimde bildirim görünür).
                        if ((runtime.gameplay.State().finished || runtime.gameplay.State().failed) && !levelDone.active && currentLevel >= 0 && !captureFinishLogged)
                        {
                            captureFinishLogged = true;
                            if (runtime.gameplay.State().failed) std::cout << "[Görev] başarısız: " << runtime.gameplay.State().message << "\n";
                        }
                        if (runtime.gameplay.State().finished && !levelDone.active)
                            finishLevel(true, runtime.gameplay.State().message);
                        SceneRuntime::FollowCamera(scene, camera, dt, &runtime.gameplay);
                        if (captureObserverSet)
                        {
                            camera.target = captureObserver;
                            camera.followId = 0;
                            camera.followOffset = Vec3{ 0, 0, 0 };
                        }
                        else if (const Nebula::Entity* e = scene.Find(captureTarget))
                        {
                            camera.target = e->transform.position;
                            camera.followId = e->id;
                            camera.followOffset = Vec3{ 0, 0, 0 };
                        }
                        Nebula::UpdateTrails(scene);
                    }
                    else if (mode == Mode::Playing && capture.Finished())
                    {
                        for (const std::string& line : capture.Log()) std::cout << "[Yakalama] " << line << "\n";
                        quit = true;
                    }
                    else if (mode == Mode::Playing)
                    {
                        FrameInput input;
#if defined(_WIN32)
                        keyboard.Poll(input.keys, GetForegroundWindow() == window.GetHandle());
#endif
                        input.game = ReadPlayerInput(camera, &input.keys);
                        if (HasCelestialMarkers(scene)) UpdateSkyMap(skyMap, input.keys);
                        // Duraklat / devam (K ya da Pause; üstteki düğme): benzetim zamanı durur, kamera serbest kalır.
                        if (!io.WantTextInput && (ImGui::IsKeyPressed(ImGuiKey_K, false) || ImGui::IsKeyPressed(ImGuiKey_Pause, false)))
                            simPaused = !simPaused;
                        if (simPaused) audio.StopAllTones();
                        else runtime.Update(scene, input, dt, scripts.IsLoaded() ? &scripts : nullptr);
                        SceneRuntime::FollowCamera(scene, camera, simPaused ? 0.0f : dt, &runtime.gameplay);
                        if (!simPaused) Nebula::UpdateTrails(scene);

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
                            // Shift + tekerlek: yakınlaştırma (dürbün gibi görüş açısını daraltır, ×1–×64); orta tuş sıfırlar.
                            if (io.MouseWheel != 0.0f && io.KeyShift) viewZoom = std::clamp(viewZoom * std::pow(1.25f, io.MouseWheel), 1.0f, 64.0f);
                            else if (io.MouseWheel != 0.0f && !skyMap.open) camera.distance = std::clamp(camera.distance * std::pow(0.88f, io.MouseWheel), 0.5f, 2000.0f);
                            if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) viewZoom = 1.0f;
                        }
                        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false) || input.keys.padPressed[7])
                        {
                            mode = Mode::Paused;
                            audio.StopAllTones();
                            menu.Open(MenuScreen::Pause);
                        }
                        const Nebula::GameplayState& g = runtime.gameplay.State();
                        if (levelDone.active && !simPaused)
                        {
                            levelDone.elapsed += dt;
                            if (levelDone.elapsed >= AutoPauseSeconds && !levelDone.autoPaused) { simPaused = true; levelDone.autoPaused = true; }
                        }
                        if ((g.finished || g.failed) && !levelDone.active)
                        {
                            char detail[320];
                            std::snprintf(detail, sizeof(detail), "%s%sSüre %.1f s   ·   Puan %d", g.message.c_str(), g.message.empty() ? "" : "\n",
                                g.time, g.score);
                            audio.StopAllTones();
                            finishLevel(g.finished, detail);
                        }
                    }
                    else if (mode == Mode::Loading)
                    {
                        stepLoading(dt);
                    }
                    else if (mode == Mode::Result && !cl.capture.empty())
                    {
                        std::cerr << "[Yakalama] bölüm açılamadı\n";
                        quit = true;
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
                        case MenuAction::MainMenu: showMenuBackground(); break;
                        case MenuAction::ApplySettings: applySettings(previous); break;
                        case MenuAction::Quit: quit = true; break;
                        default: break;
                        }
                    }

                    // ---- Çizim ----
                    Nebula::PostProcessSettings postSettings;
                    postSettings.bloomEnabled = settings.bloom;
                    // Algılayıcı ve ton eşleme (oyuncu ayarı; yakalamada çekimin/senaryonun değeri öncelikli).
                    std::string sensorName = settings.sensor, toneName = settings.toneMapper;
                    if (const CaptureShot* shot = capture.CurrentShot())
                    {
                        if (!shot->sensor.empty()) sensorName = shot->sensor;
                        else if (!captureScenario.sensor.empty()) sensorName = captureScenario.sensor;
                        if (!captureScenario.toneMapper.empty()) toneName = captureScenario.toneMapper;
                    }
                    Nebula::ParseSensorModel(sensorName, postSettings.sensor);
                    Nebula::ParseToneMapper(toneName, postSettings.toneMapper);
                    postSettings.luminanceScale = scene.environment.LuminanceScale();
                    // Enerji korunumlu bloom: mercek (kamera) ya da göz içi saçılım (göz) çekirdeği; eşik yok.
                    postSettings.bloomEnergyConserving = true;
                    postSettings.bloomStrength = postSettings.sensor == Nebula::SensorModel::Eye ? 0.05f : 0.012f;   // kamera: iyi merceğin örtü parlaması ~%1
                    // Göz parlaması (gözün nokta yayılım işlevi): yalnız göz algılayıcısında; göz içi saçılımın Gauss yaklaşığı
                    // (bloom) kapanır. Kamerada merceğin saçılımı bloom'dur.
                    postSettings.glare = settings.glare && postSettings.sensor == Nebula::SensorModel::Eye;
                    if (postSettings.glare) postSettings.bloomEnabled = false;
                    postSettings.exposure = settings.exposure;
                    postSettings.autoExposure = scene.environment.autoExposure;
                    postSettings.exposureKey = scene.environment.exposureKey; postSettings.exposureCenterWeighted = scene.environment.exposureCenterWeighted; postSettings.exposureCenterSigma = scene.environment.exposureCenterSigma; postSettings.exposureLowPercent = scene.environment.exposureLowPercent; postSettings.exposureHighPercent = scene.environment.exposureHighPercent;
                    postSettings.deltaTime = capture.Active() ? captureDirective.exposureDt : dt;
                    lastPostSettings = postSettings;
                    view.Pbr().SetExposure(post.Exposure(postSettings));
                    const float aspect = static_cast<float>(width) / static_cast<float>(std::max(1u, height));
                    if (!capture.Active())
                    {
                        // Temel görüş açısı: başkası (kokpit, betik) değiştirdiyse onun değeri, değilse önceki temel; gerçek ölçek
                        // açıksa (kokpit dışında) ekrandan. Yakınlaştırmaya bölünür.
                        float baseFov = camera.fovDeg != lastAppliedFov ? camera.fovDeg : lastBaseFov;
                        if (settings.realScaleFov && !camera.firstPerson)
                        {
                            double screenM = 0.0, screenPx = 0.0;
                            const bool known = Nebula::RealScale::MonitorHeight(window.GetHandle(), screenM, screenPx);
                            if (settings.screenHeightCm > 0.0f) { screenM = settings.screenHeightCm / 100.0; if (!known) screenPx = height; }
                            if (screenM > 0.0 && screenPx > 0.0)
                                baseFov = static_cast<float>(Nebula::RealScale::VerticalFovDeg(height, screenPx, screenM, settings.eyeDistanceCm / 100.0));
                        }
                        lastBaseFov = baseFov;
                        camera.fovDeg = baseFov / viewZoom;
                        lastAppliedFov = camera.fovDeg;
                    }
                    postSettings.tanHalfFovY = std::tan(camera.fovDeg * 0.5f * 3.14159265f / 180.0f);
                    postSettings.tanHalfFovX = postSettings.tanHalfFovY * aspect;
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
                    // Yüklemenin ilk adımlarında sahne çizilmez (yalnız yükleme ekranı); sonra arkada ısınır.
                    const bool sceneHidden = mode == Mode::Loading && loading.step < 5;
                    if (!sceneHidden) view.Prepare(renderer, vp);
                    const float* bg = scene.environment.background;
                    const float clear[4] = { SrgbToLinear(bg[0]), SrgbToLinear(bg[1]), SrgbToLinear(bg[2]), 1.0f };
                    post.BeginScene(clear);
                    if (!sceneHidden) view.Draw(renderer, vp);
                    renderer.Flush();
                    post.Finish(postSettings, nullptr);
                    const bool captureHud = capture.Scenario().hud;
                    if (captureDirective.grabAfterDraw && !captureHud) capture.EndFrame(captureHost);

                    ImVec4 hudBounds(0.0f, 0.0f, -1.0f, 0.0f);
                    // F1: arayüzü gizle (fotoğraf kipi; oyun ve kumanda sürer).
                    static bool hideHud = false;
                    if (ImGui::IsKeyPressed(ImGuiKey_F1, false)) hideHud = !hideHud;
                    const bool sceneOnly = (hideHud && mode == Mode::Playing) || (!cl.capture.empty() && !captureHud);
                    if (sceneOnly) { /* yalnız sahne (F1 ya da yakalama) */ }
                    else if (mode == Mode::Playing && (Nebula::GameplaySystem::HasGameplay(scene) || !scripts.Hud().empty()))
                        hudBounds = DrawGameHud(ImGui::GetForegroundDrawList(), ImVec2(0.0f, 0.0f), runtime.gameplay.State(), dpiScale, "Esc / Start: menü",
                            &scripts.Hud());
                    if (mode == Mode::Playing && !sceneOnly)
                    {
                        // Gök cisimleri ve işaretler (▼; HUD panelinden kaçınır), gök haritası (M) en üstte.
                        ImDrawList* fg = ImGui::GetForegroundDrawList();
                        DrawSceneMarkers(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, vp.frame, dpiScale, &hudBounds);
                        DrawSkyMap(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, skyMap, dpiScale);
                        DrawTimeWarpHud(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, runtime.timeWarp, dpiScale);
                        if (DrawPauseButton(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, simPaused, dpiScale)) simPaused = !simPaused;
                        if (levelDone.active)
                        {
                            const float left = std::max(0.0f, AutoPauseSeconds - levelDone.elapsed);
                            const bool next = DrawLevelDoneBanner(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, levelDone.detail, levelDone.hasNext,
                                levelDone.autoPaused ? -1.0f : left, dpiScale);
                            if (levelDone.hasNext && (next || (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_N, false))))
                                startLevel(currentLevel + 1);
                        }
                        if (!skyMap.open)
                            DrawPilotHud(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, vp.frame, runtime.pilot, runtime.physics.GetDiagnostics().time, dpiScale,
                                hudBounds.z >= hudBounds.x ? hudBounds.w + 8.0f * dpiScale : 0.0f);
                        if (HasCelestialMarkers(scene) && !skyMap.open)
                        {
                            const char* hint = "M: gök haritası";
                            const ImVec2 ts = ImGui::CalcTextSize(hint);
                            fg->AddText(ImVec2(io.DisplaySize.x - ts.x - 12.0f * dpiScale, io.DisplaySize.y - ts.y - 10.0f * dpiScale), IM_COL32(200, 210, 230, 170), hint);
                        }
                    }
                    DrawLoadingScreen(ImGui::GetForegroundDrawList(), io.DisplaySize, loading, project.menu, project.DisplayTitle(), fonts, dpiScale, dt);
                    if (settings.showFps && cl.capture.empty())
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
                    if (captureDirective.grabAfterDraw && captureHud) capture.EndFrame(captureHost);   // göstergelerle birlikte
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
        if (!cl.capture.empty()) return capture.Finished() && capture.Failures() == 0 ? 0 : 3;
        return 0;
    }
    catch (const std::exception& e)
    {
        ShowFatal(e.what());
        return 1;
    }
}
