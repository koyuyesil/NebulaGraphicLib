// NebulaPlayerLib — oyunun çalışma zamanı (Nebula::RunGame; include/NebulaPlayer.h).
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
//               --scripts <dll>      betik modülü (varsayılan: içerik kökündeki, yoksa exe yanındaki scripts.dll)
//               --windowed           tam ekran ayarı olsa da pencerede başlat (ayar dosyası değişmez)
//               --developer          geliştirici modunu bu oturum için aç (ayar dosyası değişmez)
//               --skymap             gök haritası (M) açık başlar
//               --capture <json>     yakalama senaryosu: arayüzsüz görüntü + telemetri yazar, bitince çıkar
//                                    (Runtime/Capture/CaptureSession.h)

//               --check              pencere açmadan içeriği denetler (bölüm sahneleri, varlık dosyaları, görev paketleri,
//                                    betik sınıfları); sorunları standart çıktıya yazar. Çıkış kodu 0: sorun yok

#include "NebulaPlayer.h"

#include "../Engine/Physics/Ephemeris.h"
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
#include "../Runtime/Audio/SynthAudio.h"
#include "../Runtime/Camera/OrbitCamera.h"
#include "../Runtime/Capture/CaptureSession.h"
#include "../Runtime/Capture/SkyTelemetry.h"
#include "../Engine/Vehicle/Thrusters.h"
#include "../Engine/Vehicle/VehicleController.h"
#include "../Engine/Orbital/OrbitSelection.h"
#include "../Runtime/Core/Paths.h"
#include "../Runtime/Input/InputReader.h"
#include "../Runtime/Project/GameProject.h"
#include "../Runtime/Rendering/SceneView.h"
#include "../Runtime/Scene/GpuComputeBinding.h"
#include "../Runtime/Scene/SceneRuntime.h"
#include "../Runtime/UI/RoutePanel.h"
#include "../Engine/Gameplay/AutonomyTimeline.h"
#include "../Runtime/UI/PilotHud.h"
#include "../Engine/Vehicle/CabinWalk.h"
#include "../Runtime/UI/CabinDisplays.h"
#include "../Runtime/UI/CombatHud.h"
#include "../Runtime/UI/OrbitOverlay.h"
#include "../Runtime/UI/KeyHelp.h"
#include "../Runtime/Rendering/IncidentMeter.h"
#include "../Engine/Control/KeyLayout.h"
#include "../Runtime/UI/GameHud.h"
#include "../Runtime/UI/CelestialHud.h"
#include "../Runtime/Camera/MapView.h"
#include "../Runtime/UI/MapOverlay.h"
#include "../Runtime/UI/ViewToolbar.h"
#include "../Runtime/UI/GameMenu.h"
#include "../Runtime/UI/LoadingScreen.h"
#include "../Runtime/UI/MissionTimelineHud.h"
#include "../Runtime/UI/SeparationCallouts.h"
#include "../Runtime/Project/MissionPackage.h"
#include "../Runtime/Scene/SceneHandoff.h"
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
#include <map>
#include <memory>
#include <string>
#include <thread>

using namespace NebulaApp;
namespace fs = std::filesystem;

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
        bool check = false;
        std::string backend;    // --backend d3d11|opengl: yalnız yakalamada (ayar dosyası değişmez)
        bool hidden = false;    // --hidden: pencere hiç gösterilmez, ses kapalı (yakalama ve otomatik deneme)
    };

    CommandLine ParseCommandLine(const std::vector<std::string>& argv)
    {
        const int argc = static_cast<int>(argv.size());
        CommandLine cl;
        for (int i = 1; i < argc; ++i)
        {
            const std::string& a = argv[static_cast<size_t>(i)];
            auto next = [&]() { return i + 1 < argc ? argv[static_cast<size_t>(++i)] : std::string(); };
            if (a == "--content") cl.content = next();
            else if (a == "--scene") cl.scene = next();
            else if (a == "--scripts") cl.scripts = next();
            else if (a == "--windowed") cl.windowed = true;
            else if (a == "--developer") cl.developer = true;
            else if (a == "--skymap") cl.skyMap = true;
            else if (a == "--check") cl.check = true;
            else if (a == "--hidden") cl.hidden = true;
            else if (a == "--backend") cl.backend = next();
            else if (a == "--capture") cl.capture = next();
            else if (a == "--level") { try { cl.level = std::stoi(next()); } catch (...) {} }
        }
        return cl;
    }

    bool g_silent = false;   // --check, --hidden: hata iletişim kutusu açılmaz, yalnız standart hataya yazılır

    void ShowFatal(const std::string& text)
    {
        std::cerr << "[Hata] " << text << "\n";
        if (g_silent) return;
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

    // İçerik denetimi (--check): çizim aygıtı ve pencere gerekmez.
    int CheckContent(const GameProject& project, const Nebula::ScriptSystem& scripts, const std::string& scriptError)
    {
        int problems = 0;
        auto problem = [&](const std::string& text) { ++problems; std::cout << "[Sorun] " << text << "\n"; };
        if (!scriptError.empty()) problem("betik modülü: " + scriptError);
        std::vector<std::string> scenes;
        int pending = 0;
        for (const GameLevel& l : project.levels)
        {
            if (l.Playable()) scenes.push_back(l.scene);
            else ++pending;
            MissionPackage package;
            if (!l.mission.empty() && !package.Load((Paths::ContentRoot() / fs::u8path(l.mission)).u8string())) problem(l.title + ": görev paketi okunamadı: " + l.mission);
        }
        if (scenes.empty()) problem("oynanabilir bölüm yok");
        const size_t playable = scenes.size();
        if (!project.menu.backgroundScene.empty()) scenes.push_back(project.menu.backgroundScene);
        for (const std::string& path : scenes)
        {
            Nebula::Scene scene;
            std::string error;
            if (!Nebula::SceneSerializer::Load(scene, path, &error)) { problem(path + ": " + error); continue; }
            if (!Nebula::Ephemeris::Use(scene.environment.ephemeris, &error)) problem(path + ": " + error);
            for (const Nebula::Entity& e : scene.Entities())
            {
                if (e.script && !e.script->className.empty() && !scripts.HasClass(e.script->className))
                    problem(path + ": '" + e.name + "' nesnesinin betik sınıfı yok: " + e.script->className);
                std::error_code ec;
                if (e.meshRenderer && ModelLibrary::IsModelMesh(e.meshRenderer->mesh) && !fs::exists(fs::u8path(ModelLibrary::PathOf(e.meshRenderer->mesh)), ec))
                    problem(path + ": '" + e.name + "' nesnesinin modeli yok: " + ModelLibrary::PathOf(e.meshRenderer->mesh));
            }
        }
        std::cout << "[Denetim] " << project.name << ": " << playable << " bölüm, " << pending << " hazırlanan, "
            << scripts.Classes().size() << " betik sınıfı, " << problems << " sorun\n";
        return problems == 0 ? 0 : 6;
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

#if defined(_WIN32)
#include <atomic>
#include <csignal>
#include <thread>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
namespace
{
    // Çökme izi (yakalama kipi): abort'ta iletişim kutusu açılmaz, çağrı yığını standart hataya yazılır; süreç beklemeden çıkar.
    void PrintStack(const char* why)
    {
        std::fprintf(stderr, "[Çökme] %s\n", why);
        HANDLE proc = GetCurrentProcess();
        SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        SymInitialize(proc, nullptr, TRUE);
        void* frames[48];
        const USHORT n = CaptureStackBackTrace(1, 48, frames, nullptr);
        alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256];
        SYMBOL_INFO* sym = reinterpret_cast<SYMBOL_INFO*>(buffer);
        for (USHORT i = 0; i < n; ++i)
        {
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            DWORD64 disp = 0;
            IMAGEHLP_LINE64 line{};
            line.SizeOfStruct = sizeof(line);
            DWORD ldisp = 0;
            const bool hasSym = SymFromAddr(proc, DWORD64(frames[i]), &disp, sym) != FALSE;
            const bool hasLine = SymGetLineFromAddr64(proc, DWORD64(frames[i]), &ldisp, &line) != FALSE;
            std::fprintf(stderr, "  #%u %s  %s:%lu\n", unsigned(i), hasSym ? sym->Name : "?", hasLine ? line.FileName : "", hasLine ? line.LineNumber : 0ul);
        }
        std::fflush(stderr);
    }
    void OnAbortSignal(int) { PrintStack("abort"); std::_Exit(3); }
    void OnTerminate()
    {
        const char* what = "terminate";
        try { if (std::current_exception()) std::rethrow_exception(std::current_exception()); }
        catch (const std::exception& e) { std::fprintf(stderr, "[Çökme] yakalanmayan istisna: %s\n", e.what()); }
        catch (...) {}
        PrintStack(what);
        std::_Exit(3);
    }
    LONG WINAPI OnSehException(EXCEPTION_POINTERS* info)
    {
        char text[64];
        std::snprintf(text, sizeof(text), "SEH istisnası 0x%08lX", info->ExceptionRecord->ExceptionCode);
        PrintStack(text);
        std::_Exit(4);
    }
    // Donma bekçisi: ana döngü her karede kalp atışını, benzetim saatini (ms) yazar. Kalp atışı 15 s durursa ya da benzetim
    // saati 20 s ilerlemezse ana iş parçacığının yığını örneklenir (yavaşlıkta 3 örnek), sonra süreç çıkar.
    std::atomic<uint64_t> g_heartbeat{ 0 };
    std::atomic<int64_t> g_simMs{ 0 };
    std::atomic<uint64_t> g_settleFrames{ 0 };   // yakalamada donmuş anın yerleşme kareleri (benzetim saati bilerek durur)
    HANDLE g_mainThread = nullptr;
    void WatchdogLoop()
    {
#if defined(__SANITIZE_ADDRESS__)
        constexpr int Slowdown = 10;   // AddressSanitizer derlemesi (bellek denetimi) çok yavaş çalışır
#else
        constexpr int Slowdown = 1;
#endif
        uint64_t last = g_heartbeat.load();
        int64_t lastSim = g_simMs.load();
        uint64_t lastSettle = g_settleFrames.load();
        int still = 0, simStill = 0, samples = 0;
        for (;;)
        {
            Sleep(1000);
            const uint64_t now = g_heartbeat.load();
            const int64_t sim = g_simMs.load();
            const uint64_t settle = g_settleFrames.load();
            // Yerleşme kareleri de ilerlemedir (CaptureSession en çok settleFrames + 600 kare bekler, sonsuz sürmez).
            if (sim != lastSim || settle != lastSettle) { lastSim = sim; lastSettle = settle; simStill = 0; } else ++simStill;
            const bool beat = now != last;
            if (beat) { last = now; still = 0; } else ++still;
            const bool frozen = still >= 15 * Slowdown, slow = simStill >= 20 * Slowdown && simStill % 5 == 0;
            if (!frozen && !slow) continue;
            SuspendThread(g_mainThread);
            CONTEXT ctx{};
            ctx.ContextFlags = CONTEXT_FULL;
            GetThreadContext(g_mainThread, &ctx);
            HANDLE proc = GetCurrentProcess();
            SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
            SymInitialize(proc, nullptr, TRUE);
            STACKFRAME64 frame{};
            frame.AddrPC.Offset = ctx.Rip; frame.AddrPC.Mode = AddrModeFlat;
            frame.AddrFrame.Offset = ctx.Rbp; frame.AddrFrame.Mode = AddrModeFlat;
            frame.AddrStack.Offset = ctx.Rsp; frame.AddrStack.Mode = AddrModeFlat;
            if (frozen) std::fprintf(stderr, "[Donma] ana döngü %d s ilerlemedi (t = %.1f s); yığın:\n", still, double(sim) / 1000.0);
            else std::fprintf(stderr, "[Yavaş] benzetim saati %d s ilerlemedi (t = %.1f s, kare %llu); yığın örneği:\n", simStill,
                double(sim) / 1000.0, (unsigned long long)now);
            alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256];
            SYMBOL_INFO* sym = reinterpret_cast<SYMBOL_INFO*>(buffer);
            for (int i = 0; i < 40 && StackWalk64(IMAGE_FILE_MACHINE_AMD64, proc, g_mainThread, &frame, &ctx, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr); ++i)
            {
                sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                sym->MaxNameLen = 255;
                DWORD64 disp = 0;
                IMAGEHLP_LINE64 line{};
                line.SizeOfStruct = sizeof(line);
                DWORD ldisp = 0;
                const bool hasSym = SymFromAddr(proc, frame.AddrPC.Offset, &disp, sym) != FALSE;
                const bool hasLine = SymGetLineFromAddr64(proc, frame.AddrPC.Offset, &ldisp, &line) != FALSE;
                std::fprintf(stderr, "  #%d %s  %s:%lu\n", i, hasSym ? sym->Name : "?", hasLine ? line.FileName : "", hasLine ? line.LineNumber : 0ul);
            }
            std::fflush(stderr);
            ResumeThread(g_mainThread);
            if (frozen || ++samples >= 3) std::_Exit(5);
        }
    }
    void InstallCrashReporter()
    {
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
        std::thread(WatchdogLoop).detach();
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        std::signal(SIGABRT, OnAbortSignal);
        std::set_terminate(OnTerminate);
        SetUnhandledExceptionFilter(OnSehException);
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    }
}
#endif

int Nebula::RunGame(int argc, char** argv, const GameLaunch& launch)
{
    try
    {
        CommandLine cl = ParseCommandLine(Paths::CommandLineArguments(argc, argv));
        g_silent = cl.check || cl.hidden;
#if defined(_WIN32)
        if (!cl.capture.empty()) InstallCrashReporter();
#endif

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
        if (cl.content.empty() && launch.contentRoot) cl.content = launch.contentRoot;
        const fs::path content = cl.content.empty() ? Paths::FindContentRoot(Paths::ExecutableDirectory(), GameProject::FileName) : fs::u8path(cl.content);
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
            // Sahne projenin bir bölümüyse o bölüm açılır (görev paketi, sonraki bölüme geçiş); değilse tek bölümlük liste.
            int match = -1;
            for (size_t i = 0; i < project.levels.size(); ++i)
                if (fs::u8path(project.levels[i].scene).lexically_normal() == fs::u8path(cl.scene).lexically_normal()) match = int(i);
            if (match >= 0 && cl.level < 0) cl.level = match;
            else
            {
                GameLevel level;
                level.scene = cl.scene;
                level.title = fs::u8path(cl.scene).stem().u8string();
                project.levels = { level };
                if (!hasProject) project.name = level.title;
            }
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
        SynthAudio audio;                  // betiklerden önce kurulur, sonra yıkılır (betikler sesleri susturur)
        auto applyVolumes = [&]() {
            audio.SetVolumes(cl.hidden ? 0.0f : settings.masterVolume, cl.hidden ? 0.0f : settings.musicVolume);
            audio.SetEffectsVolume(cl.hidden ? 0.0f : settings.effectsVolume);
        };
        applyVolumes();
        // Pilot profili (Runtime/Combat/PilotProfile): savaş bölümlerinin kalıcı ilerlemesi. Yakalamada kaydedilmez, bütün silahlar açık.
        PilotProfile pilotProfile;
        const std::string pilotPath = (userDir / "pilot.json").u8string();
        if (cl.capture.empty()) pilotProfile.Load(pilotPath); else pilotProfile.UnlockAll();
        auto savePilot = [&]() { if (cl.capture.empty() && pilotProfile.dirty) pilotProfile.Save(pilotPath); };
        Nebula::ScriptSystem scripts;
        scripts.SetAudio(&audio);
        scripts.SetDeveloperMode(settings.developerMode || cl.developer);
        {
            std::error_code ec;
            fs::path module = cl.scripts.empty() ? Paths::ContentRoot() / "scripts.dll" : fs::u8path(cl.scripts);
            if (cl.scripts.empty() && !fs::exists(module, ec)) module = Paths::ExecutableDirectory() / "scripts.dll";   // VS çıktı klasörü
            std::string scriptError;
            if (fs::exists(module, ec) && !scripts.LoadModule(module.u8string(), &scriptError))
                std::cerr << "[Betik] " << scriptError << "\n";
            if (cl.check) return CheckContent(project, scripts, scriptError);
        }
        Nebula::Scene scene;               // oynanan bölüm (ya da menü arka planı)
        int currentLevel = -1;             // -1: menü arka planı
        Mode mode = Mode::Menu;
        GameMenu menu;
        LoadingState loading;              // bölüm / menü arka planı yüklemesi (adım adım, pencere yanıt verir)
        // Görev zaman çizelgesi (alt yay): bölümün görev paketinden; aynı görevin bölümleri arasında aşama durumları sürer.
        Nebula::MissionTimeline missionTimeline;
        SeparationCallouts separationCallouts;   // "LAS ayrıldı" gibi ayrılma yazıları (Runtime/UI/SeparationCallouts)
        MissionTimelineView timelineView;
        std::string timelineMission;
        Nebula::Scene staged;              // yüklenmekte olan sahne
        SceneRuntime runtime;
        runtime.audio = &audio;
        runtime.encounter.profile = &pilotProfile;
        CombatHudState combatHud;
        CabinDisplays cabinDisplays;
        bool hangarOpen = false;           // hangar (U): benzetim durur
        auto applyFeedback = [&]() {
            runtime.feedback.shakeScale = settings.cameraShake;
            runtime.feedback.flashScale = settings.screenFlash;
            runtime.feedback.rumbleScale = settings.vibration;
            runtime.feedback.cameraEffects = settings.cameraEffects;
            runtime.humanInput.invertPitch = settings.invertPitch;
        };
        applyFeedback();
        KeyboardPoller keyboard;
#if defined(_WIN32)
        ShortcutKeyGuard shortcutKeys;
#endif
        float dragLook = -1.0f;            // s: savaş aracında fareyle bakıştan sonra takip kamerasına dönüşe kalan süre
        OrbitCamera camera;
        SkyMapState skyMap;                // gök haritası (F4)
        MapViewState mapView;              // harita görünümü (F3): yörünge, rota öngörüsü, odak seçimi
        Nebula::TrajectoryForecaster forecaster;   // haritadaki rota (yalnız harita açıkken hesaplanır)
        HudInput hud;                      // tıklanabilir göstergeler ve farenin bir göstergenin üstünde olup olmadığı
        bool dragOnHud = false;            // süren fare basışı bir göstergede başladı: kamera dönmez
        ImVec2 worldClickAt(-1.0f, -1.0f); // sahnede başlayan sol basış (x < 0: yok)
        // Görev çizgisi: aşamalar fizikten, otonom görevler güdümün durumundan (AutonomyTimeline).
        Nebula::AutonomyTimeline autonomyTimeline;
        RouteNoticeView routeNotice;
        int routeRequest = 0;              // rota panelinden gelen kurtarma isteği (bir sonraki karede komuta girer)
        const auto updateTimeline = [&](double simTime) {
            missionTimeline.Update(scene, simTime);
            const Nebula::Entity* craft = scene.Find(runtime.pilot.vehicle);
            if (!craft || !craft->vehicle) return;
            Nebula::AutonomyTimelineInput in;
            in.time = simTime;
            in.met = missionTimeline.Met(scene, simTime);
            in.maneuver = &runtime.maneuver;
            in.entry = &runtime.entry;
            const Nebula::ManeuverPhase phase = runtime.maneuver.Status().phase;
            const bool busy = runtime.ascent.Active() || (runtime.maneuver.Active() && phase != Nebula::ManeuverPhase::Coast);
            in.sunTail = !busy && runtime.pilot.DisplayMode(scene) == Nebula::AttitudeMode::Coast;
            // Kuyruk (gövde −Y) ile Güneş yönü arasındaki açı (azimut +Z'den +X'e, yükseklik +Y'ye).
            constexpr double Rad = 3.14159265358979323846 / 180.0;
            double R[9];
            Nebula::VehicleDynamics::BodyToWorld(craft->vehicle->state, R);
            const double az = scene.environment.sunAzimuthDeg * Rad, el = scene.environment.sunElevationDeg * Rad;
            const double c = -(R[1] * std::cos(el) * std::sin(az) + R[4] * std::sin(el) + R[7] * std::cos(el) * std::cos(az));
            in.tailAngleDeg = std::acos(std::clamp(c, -1.0, 1.0)) / Rad;
            in.turnRateDeg = craft->vehicle->spec.maxRate / Rad;
            autonomyTimeline.Update(missionTimeline, in);
        };
        // Rota öngörüsünü yeniler; harita kadrajı rotayı kapsasın diye boyutunu görünüme yazar.
        const auto updateForecast = [&]() {
            const Nebula::TrajectoryForecast& f = forecaster.Update(scene, scene.Find(runtime.pilot.vehicle), runtime.physics.GetDiagnostics().time, runtime.PlannedImpulse());
            SetMapRoute(mapView, f, scene, runtime.physics.GetDiagnostics().time);
        };
        CockpitDisplays cockpitDisplays;   // kokpit ekran birimleri (DU1–DU3) sayfa durumu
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
        // F2: arayüzü gizle (fotoğraf kipi; oyun ve kumanda sürer). F1: tuş düzeni paneli.
        bool hideHud = false;
        bool keyHelp = false;
        // Gösterim uzaklığı (L): ayar (yakalamada senaryonun değeri) ve kameranın uzaklığından metre; 0 sınırsız.
        const auto stepRange = [&](int direction) {
            namespace OSel = Nebula::OrbitSelection;
            const int n = OSel::RangeStepCount + 2;   // otomatik + basamaklar + sınırsız
            const int cur = OSel::ParseRangeSetting(settings.displayRange) + 1;
            settings.displayRange = OSel::RangeSettingName(((cur + direction) % n + n) % n - 1);
            saveSettings();
        };
        auto displayRangeNow = [&]() {
            const std::string& id = !cl.capture.empty() && !captureScenario.displayRange.empty() ? captureScenario.displayRange : settings.displayRange;
            return Nebula::OrbitSelection::RangeOfSetting(Nebula::OrbitSelection::ParseRangeSetting(id), camera.distance);
        };
        // Uzaklığın ölçüldüğü nokta: oyuncunun aracı, yoksa kamera.
        auto rangeOrigin = [&](const FrameContext& frame) {
            if (const Nebula::Entity* own = scene.Find(runtime.pilot.vehicle)) return own->transform.position;
            return frame.origin;
        };
        if (!cl.capture.empty())
        {
            if (captureScenario.width > 0) settings.width = captureScenario.width;
            if (captureScenario.height > 0) settings.height = captureScenario.height;
            if (captureScenario.antialiasing >= 0) settings.antialiasing = captureScenario.antialiasing != 0;
            settings.vsync = false;
            if (!cl.backend.empty()) settings.backend = cl.backend;
        }

        do
        {
            restart = false;
            CreatedBackend created = CreateBackend(IsBackendSupportedOnPlatform(settings.backend) ? settings.backend : std::string(OsDefaultBackend));
            const std::string backendName = GetBackendDisplayName(settings.backend);

#if defined(_WIN32)
            ImGui_ImplWin32_EnableDpiAwareness();
            g_windowEvents = WindowEvents{};
            // Pencere gizli kurulur ve ilk kare sunulunca gösterilir: açılışta beyaz/boş pencere ve yeniden boyutlanma şeridi görünmez.
            AppWindow window(settings.width, settings.height, Widen(project.WindowTitle()), CW_USEDEFAULT, CW_USEDEFAULT, false);
            // Yakalama her zaman pencerelidir (ekran kipi değişmez, kullanıcının pencereleri küçülmez).
            if (settings.fullscreen && !cl.windowed && cl.capture.empty()) window.SetFullscreen(true);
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
                auto beginLoad = [&](int index, bool seamless = false) {
                    levelDone = LevelDone{};
                    simPaused = false;
                    hangarOpen = false;
                    combatHud.Reset();
                    savePilot();
                    std::string title, description;
                    if (index >= 0)
                    {
                        const GameLevel& l = project.levels[static_cast<size_t>(index)];
                        title = l.title;
                        description = l.description;
                    }
                    loading.Begin(index, title, description);
                    loading.seamless = seamless;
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
                // Sonraki bölüm: aynı görev paketindeyse kesintisiz (açık dünya): dünya sürer, yeni bölümün içeriği eklenir.
                auto continueLevel = [&](int index) {
                    if (index < 0 || index >= static_cast<int>(project.levels.size())) return;
                    const bool sameMission = currentLevel >= 0 && !project.levels[size_t(index)].mission.empty()
                        && project.levels[size_t(index)].mission == project.levels[size_t(currentLevel)].mission
                        && project.levels[size_t(index)].Playable();
                    beginLoad(index, sameMission);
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
                        const GameLevel& level = project.levels[static_cast<size_t>(index)];
                        if (level.mission != timelineMission)
                        {
                            timelineMission = level.mission;
                            missionTimeline = Nebula::MissionTimeline{};
                            autonomyTimeline.Reset();
                            timelineView = MissionTimelineView{};
                            MissionPackage package;
                            if (!level.mission.empty() && package.Load((Paths::ContentRoot() / fs::u8path(level.mission)).u8string()))
                            {
                                std::vector<Nebula::TimelineEvent> events;
                                for (const MissionTimelineItem& it : package.timeline)
                                {
                                    Nebula::TimelineEvent ev;
                                    ev.label = it.label;
                                    ev.plannedMet = it.tPlus;
                                    ev.detect = it.detect;
                                    events.push_back(std::move(ev));
                                }
                                missionTimeline.SetEvents(std::move(events));
                                missionTimeline.SetLaunchJd(package.launchJd);
                            }
                        }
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
                    {
                        // Kesintisiz geçiş: canlı dünyanın durumu yeni bölümün sahnesine devredilir (SceneHandoff).
                        HandoffResult handoff;
                        const double liveTime = runtime.physics.GetDiagnostics().time;
                        if (loading.seamless) handoff = HandoffScene(scene, liveTime, staged);
                        scripts.StopAll(&scene);
                        scene = std::move(staged);
                        staged = Nebula::Scene{};
                        models.Resolve(scene, primitives);
                        const bool cockpitView = runtime.gameplay.State().cockpitView;
                        const Nebula::EntityId pilotTarget = runtime.pilot.target;
                        const bool rescue = handoff.ok && (runtime.RescueActive() || runtime.FlybyAbandoned()), abandoned = runtime.FlybyAbandoned();
                        const Nebula::ApsisManeuver rescueBurn = runtime.maneuver;
                        runtime.Reset();
                        if (rescue) runtime.ResumeRescue(rescueBurn, abandoned);
                        forecaster.Reset();
                        if (!handoff.ok)   // yeni sahnede açılar dünya eksenlerinden başlar; harita kapanır (cisim kimlikleri eski sahnenindi)
                        {
                            const MapCameraMode mode = mapView.mode;
                            mapView = MapViewState{};
                            mapView.mode = mode;
                            camera.chase = camera.framed = false;
                        }
                        if (handoff.ok)
                        {
                            runtime.physics.SetTime(liveTime);   // benzetim saati sürer
                            runtime.KeepCamera();                // kadraj, kokpit görünümü ve seçili hedef de sürer
                            runtime.gameplay.SetCockpitView(cockpitView);
                            runtime.pilot.target = scene.Find(pilotTarget) ? pilotTarget : Nebula::InvalidEntity;
                            // Kamera: hedef, uzaklık ve bakış yönü korunur (eksenler farklıysa yön döndürülür).
                            if (!camera.firstPerson)   // kokpitte açılar gövdeye göredir
                            {
                            // Harita açıkken bakış yıldızlara göredir (sürer); döndürülecek olan, kapanınca dönülecek dış görünümdür.
                            float& yawDeg = mapView.open ? mapView.savedYawDeg : camera.yawDeg;
                            float& pitchDeg = mapView.open ? mapView.savedPitchDeg : camera.pitchDeg;
                            const float y = yawDeg * OrbitCamera::DegToRad, p = pitchDeg * OrbitCamera::DegToRad;
                            const double d[3] = { std::cos(p) * std::sin(y), std::sin(p), std::cos(p) * std::cos(y) };
                            double r[3];
                            for (int k = 0; k < 3; ++k) r[k] = handoff.rotation[k * 3] * d[0] + handoff.rotation[k * 3 + 1] * d[1] + handoff.rotation[k * 3 + 2] * d[2];
                            yawDeg = float(std::atan2(r[0], r[2]) / OrbitCamera::DegToRad);
                            pitchDeg = float(std::asin(std::clamp(r[1], -1.0, 1.0)) / OrbitCamera::DegToRad);
                            }
                            camera.followId = 0;   // yeni sahnedeki hedefe yeniden kilitlenir
                        }
                        else
                        {
                            loading.seamless = false;
                            separationCallouts.Reset();
                            FrameScene(camera, scene, primitives, fx.creaseAngle);
                        }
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
                    }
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
                    savePilot();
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
                    applyVolumes();
                    applyFeedback();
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
                double frameMsPeak = 0.0;
                int framePeakSkip = 3;
                double frameMsAverage = 0.0;   // kare süresi, üstel ortalama (α = 0,1; yakalama kaydına "frameMs")
                bool captureObserverSet = false;
                DVec3 captureObserver{ 0, 0, 0 };
                std::string captureNote;
                CaptureSession::FrameDirective captureDirective;
                Nebula::PostProcessSettings lastPostSettings;
                CaptureHost captureHost;
                // Süre dökümü (senaryoda "profile": true): donmuş anda, arazi öbekleri yerleştikten sonraki kareler ölçülür.
                // CPU aşamaları {toplam ms, kare}; fizik süresi çekimden önceki canlı adımlardandır.
                // Isınma, GPU'nun boştaki düşük saat hızından çıkmasını bekler (GTX 950M: kısa ölçüm ~1,5 kat yavaş görünüyordu).
                constexpr int ProfileWarmFrames = 150;
                constexpr uint64_t ProfileFrames = 150;
                const bool profiling = !cl.capture.empty() && captureScenario.profile;
                struct CpuStage { double ms = 0.0; uint64_t count = 0; };
                std::map<std::string, CpuStage> cpuStages;
                int profileIdleFrames = 0;
                if (profiling) renderer.SetGpuProfiling(true);
                auto timed = [&](const char* stage, auto&& work) {
                    if (!profiling) { work(); return; }
                    const auto t0 = std::chrono::steady_clock::now();
                    work();
                    CpuStage& s = cpuStages[stage];
                    s.ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                    ++s.count;
                };
                auto profileToJson = [&]() {
                    Json p = Json::MakeObject();
                    const Nebula::GpuProfile& g = renderer.GetGpuProfile();
                    const double frames = double(std::max<uint64_t>(g.frames, 1));
                    p.Set("frames", double(g.frames));
                    double total = 0.0;
                    Json gpu = Json::MakeObject();
                    for (const auto& [label, e] : g.entries)
                    {
                        Json j = Json::MakeObject();
                        j.Set("ms", e.milliseconds / frames);
                        j.Set("draws", double(e.draws) / frames);
                        j.Set("triangles", double(e.triangles) / frames);
                        gpu.Set(label, j);
                        total += e.milliseconds / frames;
                    }
                    p.Set("gpuMs", total);
                    p.Set("gpu", gpu);
                    Json cpu = Json::MakeObject();
                    for (const auto& [label, s] : cpuStages) cpu.Set(label, s.ms / double(std::max<uint64_t>(s.count, 1)));
                    p.Set("cpu", cpu);
                    const Nebula::Pbr::FrameStats& fs = view.Pbr().Stats();
                    p.Set("items", double(fs.items));
                    p.Set("culled", double(fs.culledItems));
                    p.Set("slices", double(fs.slices));
                    p.Set("settled", profileIdleFrames >= ProfileWarmFrames);   // false: arazi öbekleri hâlâ yükleniyordu
                    p.Set("entities", double(scene.Entities().size()));
                    return p;
                };
                captureHost.simulationTime = [&]() { return runtime.physics.GetDiagnostics().time; };
                // Test (yakalama) kipinde "Sonraki bölüm" düğmesi beklenmez: bölüm sonuna dek ilerler, bitince (ya da senaryonun
                // "continueAt" anında) oyundaki düğmeyle aynı yoldan (continueLevel) sonraki bölüme geçilir. Geçiş isteği varken
                // benzetim adımlanmaz; geçiş ana döngüde yapılır.
                bool captureContinueRequest = false, captureContinueAtUsed = false;
                captureHost.step = [&](double h) {
                    if (captureContinueRequest) return;
                    const double now = runtime.physics.GetDiagnostics().time;
                    if (captureScenario.continueAt >= 0.0 && !captureContinueAtUsed && now >= captureScenario.continueAt
                        && currentLevel >= 0 && currentLevel + 1 < static_cast<int>(project.levels.size()))
                    {
                        captureContinueAtUsed = true;
                        captureContinueRequest = true;
                        return;
                    }
                    FrameInput none;
                    for (const CaptureScenario::KeyHold& k : captureScenario.input)
                    {
                        if (now + 1e-9 < k.from) continue;
                        const bool first = now - h < k.from - 1e-9;   // from anına rastlayan adım
                        if (first) none.keys.pressed[k.vk] = true;
                        if (first || now <= k.to) none.keys.down[k.vk] = true;
                    }
                    runtime.CabinLook(scene, camera, none.keys, static_cast<float>(h));
                    timed("fizik ve oyun", [&] { runtime.Update(scene, none, static_cast<float>(h), scripts.IsLoaded() ? &scripts : nullptr); });
                };
                captureHost.applyShot = [&](const CaptureShot& shot) {
                    captureTarget = Nebula::InvalidEntity;
                    captureNote.clear();
                    Nebula::Thrusters::SetPreviewGroup(shot.thrusterPreview);
                    if (shot.pilotTarget == "-") runtime.pilot.target = Nebula::InvalidEntity;
                    else if (!shot.pilotTarget.empty())
                        for (const Nebula::Entity& e : scene.Entities())
                            if (e.name == shot.pilotTarget) { runtime.pilot.target = e.id; break; }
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
                    if (shot.cockpit >= 0) runtime.gameplay.SetCockpitView(shot.cockpit == 1);
                    if (shot.du2Page >= 0) cockpitDisplays.du2Page = shot.du2Page;
                    if (shot.du3Page >= 0) cockpitDisplays.du3Page = shot.du3Page;
                    // Harita aç/kapat kameradan önce: kamera verilen çekimde de "mapView": false haritayı kapatır.
                    if (shot.keyHelp >= 0) keyHelp = shot.keyHelp == 1;
                    if (shot.mapView == 1 || mapView.open) updateForecast();
                    if (shot.mapView >= 0 && (shot.mapView == 1) != mapView.open)
                        ToggleMapView(mapView, scene, runtime.pilot, camera, runtime.gameplay.State().cockpitView, runtime.physics.GetDiagnostics().time);
                    if (const Nebula::Entity* craft = scene.Find(runtime.pilot.vehicle); shot.rescue != 0 && craft)
                        runtime.Rescue(scene, *craft, shot.rescue, runtime.physics.GetDiagnostics().time);
                    if (!shot.mapFocus.empty())
                    {
                        Nebula::EntityId focus = Nebula::InvalidEntity;
                        for (const Nebula::Entity& e : scene.Entities()) if (e.name == shot.mapFocus) focus = e.id;
                        SelectMapFocus(mapView, focus, scene, runtime.pilot, camera, runtime.physics.GetDiagnostics().time);
                    }
                    if (!shot.mapCamera.empty())
                        SelectMapCamera(mapView, shot.mapCamera == "orbit" ? MapCameraMode::Orbit : shot.mapCamera == "observer" ? MapCameraMode::Observer : MapCameraMode::Inertial,
                            scene, runtime.pilot, camera, runtime.physics.GetDiagnostics().time);
                    if (!shot.camera.set)
                    {
                        if (mapView.open) runtime.gameplay.SetCameraFree(true);
                        return;
                    }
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
                captureHost.streamingIdle = [&]() {
                    ++g_settleFrames;
                    const bool idle = view.Pbr().PlanetStats().pending == 0 && view.Pbr().RockStats().pending == 0 && !view.Pbr().CloudsPending();
                    if (!profiling) return idle;
                    if (!idle) profileIdleFrames = 0;
                    else if (++profileIdleFrames == ProfileWarmFrames)
                    {
                        renderer.ResetGpuProfile();
                        for (auto it = cpuStages.begin(); it != cpuStages.end();) it = it->first == "fizik ve oyun" ? std::next(it) : cpuStages.erase(it);
                    }
                    return profileIdleFrames > ProfileWarmFrames && renderer.GetGpuProfile().frames >= ProfileFrames;
                };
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
                    if (profiling) { t.Set("profile", profileToJson()); cpuStages.clear(); profileIdleFrames = 0; }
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
                            t.Set("frameMs", frameMsAverage);
                            t.Set("frameMsMax", frameMsPeak);   // önceki çekimden beri en uzun kare
                            frameMsPeak = 0.0;
                            framePeakSkip = 3;                  // çekimin kendi kareleri ölçüme girmez
                        }
                    return true;
                };

                while (!quit && !restart)
                {
#if defined(_WIN32)
                    g_heartbeat.fetch_add(1);
                    // Yüklemede benzetim durur: ilerleme ölçüsü kare sayısıdır (tek işin takılmasını kalp atışı yakalar).
                    if (mode == Mode::Loading) g_simMs.store(-int64_t(g_heartbeat.load()));
                    else g_simMs.store(int64_t(runtime.physics.GetDiagnostics().time * 1000.0));
#endif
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
                    const float frameSeconds = std::chrono::duration<float>(now - lastFrame).count();
                    const float dt = std::min(frameSeconds, 0.1f);
                    lastFrame = now;
                    frameMsAverage = frameMsAverage <= 0.0 ? frameSeconds * 1000.0 : 0.9 * frameMsAverage + 0.1 * frameSeconds * 1000.0;
                    if (framePeakSkip > 0) --framePeakSkip;
                    else frameMsPeak = std::max(frameMsPeak, double(frameSeconds) * 1000.0);
                    const float time = std::chrono::duration<float>(now - startTime).count();
                    fpsTimer += dt;
                    ++fpsFrames;
                    if (fpsTimer >= 0.5f) { fps = fpsFrames / fpsTimer; fpsTimer = 0.0f; fpsFrames = 0; }

                    ui.BeginFrame();
                    ImGuiIO& io = ImGui::GetIO();
                    models.Resolve(scene, primitives);
                    SceneRuntime::UpdateDerivedProperties(scene, meshVolume);

#if defined(_WIN32)
                    shortcutKeys.Suspend(mode == Mode::Playing && cl.capture.empty() && GetForegroundWindow() == window.GetHandle());
#endif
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
                        {
                            finishLevel(true, runtime.gameplay.State().message);
                            if (levelDone.hasNext) captureContinueRequest = true;   // düğme beklenmez
                        }
                        SceneRuntime::FollowCamera(scene, camera, dt, &runtime.gameplay, !mapView.open && !captureObserverSet && captureTarget == Nebula::InvalidEntity);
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
                        ApplyMapView(mapView, scene, runtime.pilot, camera, runtime.physics.GetDiagnostics().time);
                        Nebula::UpdateTrails(scene);
                        if (captureContinueRequest)
                        {
                            captureContinueRequest = false;
                            std::cerr << "[Yakalama] T=" << runtime.physics.GetDiagnostics().time << " s: sonraki bölüme geçiliyor\n";
                            continueLevel(currentLevel + 1);
                        }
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
                        // Haritada her zaman; dış görünümde seçili hedef bir gök cismiyken (rotası çizilir).
                        const Nebula::Entity* chosenBody = scene.Find(runtime.pilot.target);
                        if (mapView.open || (chosenBody && chosenBody->celestial) || Nebula::KeyLayout::Pressed(input.keys, Nebula::GameAction::Map)) updateForecast();
                        if (!skyMap.open) UpdateMapView(mapView, input.keys, scene, runtime.pilot, camera, runtime.gameplay.State().cockpitView, runtime.physics.GetDiagnostics().time);
                        if (mapView.open) runtime.gameplay.SetCameraFree(true);   // takip kamerası yönü araçtan almasın
                        // Duraklat / devam (F7 ya da Pause; üstteki düğme): benzetim zamanı durur, kamera serbest kalır.
                        if (!io.WantTextInput && (Nebula::KeyLayout::Pressed(input.keys, Nebula::GameAction::Pause) || ImGui::IsKeyPressed(ImGuiKey_Pause, false)))
                            simPaused = !simPaused;
                        // Gösterim uzaklığı (F9 büyüt / F8 küçült; Control/KeyLayout): işaretler, hedef adayları, "tümü" yörüngeleri.
                        if (!io.WantTextInput && Nebula::KeyLayout::Pressed(input.keys, Nebula::GameAction::RangeUp)) stepRange(1);
                        else if (!io.WantTextInput && Nebula::KeyLayout::Pressed(input.keys, Nebula::GameAction::RangeDown)) stepRange(-1);
                        runtime.pilot.selectionRange = displayRangeNow();
                        const Nebula::Entity* combatant = scene.Find(runtime.pilot.vehicle);
                        const bool canHangar = combatant && combatant->combat && combatant->combat->energyMax > 0.0;
                        const bool hangarKey = !io.WantTextInput && Nebula::KeyLayout::Pressed(input.keys, Nebula::GameAction::Hangar);
                        const bool hangarWasOpen = hangarOpen;
                        if (canHangar && (hangarKey || combatHud.hangarRequested)) hangarOpen = !hangarOpen;
                        if (hangarOpen && hangarWasOpen && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) hangarOpen = false;
                        if (!canHangar) hangarOpen = false;
                        combatHud.hangarRequested = false;
                        if (!hangarOpen && hangarWasOpen) savePilot();
                        runtime.uiCommand = combatHud.ui;
                        combatHud.ui = Nebula::VehicleCommand{};
                        runtime.uiCommand.rescue = std::exchange(routeRequest, 0);
                        if (simPaused || hangarOpen) audio.StopAllTones();
                        else
                        {
                            runtime.CabinLook(scene, camera, input.keys, dt);
                            runtime.Update(scene, input, dt, scripts.IsLoaded() ? &scripts : nullptr);
                        }
                        SceneRuntime::FollowCamera(scene, camera, simPaused || hangarOpen ? 0.0f : dt, &runtime.gameplay, !mapView.open);
                        runtime.feedback.SetListener(camera);
#if defined(_WIN32)
                        const bool quiet = simPaused || hangarOpen;
                        keyboard.Vibrate(quiet ? 0.0f : runtime.feedback.RumbleLow(), quiet ? 0.0f : runtime.feedback.RumbleHigh());
#endif
                        ApplyMapView(mapView, scene, runtime.pilot, camera, runtime.physics.GetDiagnostics().time);
                        if (!simPaused && !hangarOpen) Nebula::UpdateTrails(scene);

                        // Savaşta fareyle bakış geçicidir: bırakınca kamera aracın arkasına döner (yoksa tuşların yönü ekranla uyuşmaz).
                        // C ile seçilen serbest kamera kalıcıdır.
                        if (Nebula::KeyLayout::Pressed(input.keys, Nebula::GameAction::CameraFree) || !canHangar) dragLook = -1.0f;
                        else if (dragLook >= 0.0f && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseDown(ImGuiMouseButton_Right))
                        {
                            dragLook -= dt;
                            if (dragLook < 0.0f) runtime.gameplay.SetCameraFree(false);
                        }
                        // Kamera: sol sürükleme döndürür, tekerlek yaklaştırır (oyuncu kontrolü klavyede).
                        // Göstergede başlayan basış, fare göstergeden çıksa da kamerayı döndürmez.
                        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) dragOnHud = hud.hovered;
                        else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) dragOnHud = false;
                        // Basış karesinde dönülmez: farenin göstergede olup olmadığı o karenin çiziminde belli olur.
                        const bool pressedNow = ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
                        if (!io.WantCaptureMouse && !hangarOpen && !combatHud.hovering && !hud.hovered && !dragOnHud && !pressedNow)
                        {
                            const float k = 0.35f * settings.mouseSensitivity;
                            if (mapView.open && mapView.mode == MapCameraMode::Observer && ImGui::IsMouseDown(ImGuiMouseButton_Right))
                                PanMapView(mapView, camera, io.MouseDelta.x, io.MouseDelta.y, io.DisplaySize.y);
                            else if (ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right))
                            {
                                // Fareyle döndürmek serbest kameraya geçirir (betiğin takip kamerası bırakır; C ile döner).
                                if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)
                                {
                                    if (canHangar && (!runtime.gameplay.State().cameraFree || dragLook >= 0.0f)) dragLook = 1.5f;
                                    runtime.gameplay.SetCameraFree(true);
                                }
                                camera.yawDeg -= io.MouseDelta.x * k;
                                camera.pitchDeg = std::clamp(camera.pitchDeg + (camera.cabin ? -1.0f : 1.0f) * io.MouseDelta.y * k, -85.0f, 85.0f);
                            }
                            // Sağ tık + tekerlek: yakınlaştırma (dürbün gibi görüş açısını daraltır, ×1–×64); orta tuş sıfırlar.
                            // (Ctrl ters itici, Shift ileri itkidir: Control/KeyLayout.)
                            if (io.MouseWheel != 0.0f && ImGui::IsMouseDown(ImGuiMouseButton_Right)) viewZoom = std::clamp(viewZoom * std::pow(1.25f, io.MouseWheel), 1.0f, 64.0f);
                            else if (io.MouseWheel != 0.0f && !skyMap.open)
                                camera.distance = std::clamp(camera.distance * std::pow(0.88f, io.MouseWheel), mapView.open ? mapView.minDistance : 0.5f,
                                    mapView.open ? 1.0e12f : 2000.0f);
                            if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) viewZoom = 1.0f;
                        }
                        if (!keyHelp && !hangarOpen && !hangarWasOpen && (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false) || input.keys.padPressed[7]))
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

#if defined(_WIN32)
                    if (mode != Mode::Playing) keyboard.Vibrate(0.0f, 0.0f);
#endif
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
                    hud.Begin(mode == Mode::Playing && !capture.Active() && !io.WantCaptureMouse && !hangarOpen);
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
                    const bool glareSetting = captureScenario.glare >= 0 && !cl.capture.empty() ? captureScenario.glare == 1 : settings.glare;
                    if (captureScenario.bloom >= 0 && !cl.capture.empty()) postSettings.bloomEnabled = captureScenario.bloom == 1;
                    postSettings.glare = glareSetting && postSettings.sensor == Nebula::SensorModel::Eye;
                    if (postSettings.glare) postSettings.bloomEnabled = false;
                    postSettings.exposure = captureScenario.hasExposureEv && !cl.capture.empty() ? float(std::exp2(captureScenario.exposureEv))
                                                                                                : settings.exposure;
                    postSettings.exposure *= std::exp2(scene.environment.exposureCompensationEV);
                    postSettings.autoExposure = scene.environment.autoExposure;
                    // Uzayda kamera pozlaması gelen ışıkla (Rendering/IncidentMeter): kadrajın siyah uzayı ölçümü bozmasın.
                    postSettings.incidentIlluminance = float(IncidentIlluminance(scene, camera.EyeWorld()));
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
                        if (settings.realScaleFov && !camera.firstPerson && !camera.chase)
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
                    // Çizim kamerası: oyun kamerasının kopyası (sarsıntı ve hızlanma görüş açısı fiziği ve takibi etkilemez).
                    OrbitCamera drawCamera = camera;
                    if (mode == Mode::Playing && !simPaused && !hangarOpen && !capture.Active() && !mapView.open) runtime.feedback.ApplyCamera(drawCamera);
                    SceneViewParams vp;
                    vp.scene = &scene;
                    vp.primitives = &primitives;
                    vp.clouds = Nebula::Pbr::ParseCloudMode(!cl.capture.empty() && !captureScenario.clouds.empty() ? captureScenario.clouds : settings.clouds);
                    vp.fx = &fx;
                    vp.camera = &drawCamera;
                    vp.frame = SceneView::MakeFrame(drawCamera, aspect, radius, time, scene.environment.background,
                        static_cast<float>(std::max(1u, height)));
                    vp.dpiScale = dpiScale;
                    vp.showGrid = false;
                    vp.simulationTime = runtime.physics.GetDiagnostics().time;
                    vp.pilot = mode == Mode::Playing ? &runtime.pilot : nullptr;
                    // Seçili hedef: pilot hedefi (Tab) varsa o, yoksa kameranın izlediği nesne (Orbital/OrbitSelection.h).
                    // Haritada oyuncunun seçtiği odak (gezegen, uydu, araç) ikisinden de önce gelir: yörüngesi çizilir.
                    const Nebula::EntityId chosenTarget = mode != Mode::Playing ? Nebula::InvalidEntity
                        : mapView.open && mapView.manual ? mapView.body : runtime.pilot.target;
                    vp.selectedTarget = Nebula::OrbitSelection::Selected(chosenTarget, camera.followId);
                    {
                        const std::string& od = !cl.capture.empty() && !captureScenario.orbitDisplay.empty() ? captureScenario.orbitDisplay
                                                                                                              : settings.orbitDisplay;
                        vp.orbitDisplay = Nebula::OrbitSelection::ParseOrbitDisplay(od);
                        vp.ownVehicle = mode == Mode::Playing ? runtime.pilot.vehicle : Nebula::InvalidEntity;
                        vp.mapView = mode == Mode::Playing && mapView.open;
                        vp.displayRange = displayRangeNow();
                        vp.rangeFrom = rangeOrigin(vp.frame);
                        // Yörünge çizgileri ekran göstergesinde (UI/OrbitOverlay); göstergeler gizliyken (F1, HUD'suz yakalama) sahnede.
                        vp.orbitLinesOnHud = mode == Mode::Playing && !(hideHud || (!cl.capture.empty() && !capture.Scenario().hud));
                    }
                    // Yüklemenin ilk adımlarında sahne çizilmez (yalnız yükleme ekranı); sonra arkada ısınır.
                    const bool sceneHidden = mode == Mode::Loading && loading.step < 5 && !loading.seamless;
                    if (!sceneHidden && view.Pbr().Textures())
                    {
                        // Kabin ekranları (yalnız gezilebilir kabini olan araçta).
                        CabinDisplayInput cd;
                        cd.scene = &scene; cd.combat = &runtime.combat; cd.encounter = &runtime.encounter;
                        cd.player = runtime.pilot.vehicle; cd.target = runtime.pilot.target;
                        cd.time = runtime.physics.GetDiagnostics().time;
                        cd.flightAssist = runtime.flightAssist;
                        cabinDisplays.Update(renderer, *view.Pbr().Textures(), cd);
                    }
                    if (!sceneHidden) timed("çizim hazırlığı", [&] { view.Prepare(renderer, vp); });
                    const float* bg = scene.environment.background;
                    const float clear[4] = { SrgbToLinear(bg[0]), SrgbToLinear(bg[1]), SrgbToLinear(bg[2]), 1.0f };
                    post.BeginScene(clear);
                    timed("sahne çizimi", [&] { if (!sceneHidden) view.Draw(renderer, vp); renderer.Flush(); });
                    timed("son işlem", [&] { post.Finish(postSettings, nullptr); });
                    const bool captureHud = capture.Scenario().hud;
                    if (captureDirective.grabAfterDraw && !captureHud) capture.EndFrame(captureHost);

                    ImVec4 hudBounds(0.0f, 0.0f, -1.0f, 0.0f);
                    // F2: arayüzü gizle (fotoğraf kipi; oyun ve kumanda sürer). F1: tuş düzeni (her ekranda).
                    if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) hideHud = !hideHud;   // GameAction::HideHud
                    if (ImGui::IsKeyPressed(ImGuiKey_F1, false)) keyHelp = !keyHelp;
                    const bool sceneOnly = ((hideHud || keyHelp || hangarOpen) && mode == Mode::Playing) || (!cl.capture.empty() && !captureHud);   // F1 paneli göstergelerin üstünde kalsın
                    if (sceneOnly) { /* yalnız sahne (F1 ya da yakalama) */ }
                    else if (mode == Mode::Playing && (Nebula::GameplaySystem::HasGameplay(scene) || !scripts.Hud().empty()))
                        hudBounds = DrawGameHud(ImGui::GetForegroundDrawList(), ImVec2(0.0f, 0.0f), runtime.gameplay.State(), dpiScale, "Esc / Start: menü",
                            &scripts.Hud());
                    if (mode == Mode::Playing && !sceneOnly)
                    {
                        // Gök cisimleri ve işaretler (▼; HUD panelinden kaçınır), gök haritası (M) en üstte.
                        ImDrawList* fg = ImGui::GetForegroundDrawList();
                        // Savaş bölümü: yörünge panelleri ve çizgileri yalnız haritada (F3); ekran savaş göstergelerine kalır.
                        const Nebula::Entity* own = scene.Find(runtime.pilot.vehicle);
                        const bool arcade = own && own->combat && own->combat->energyMax > 0.0 && !mapView.open;
                        const bool timelineShown = missionTimeline.Valid() && !skyMap.open;
                        // Kabinde gezerken gök işaretleri ve ipuçları çizilmez (duvarların önüne düşerdi).
                        const bool inCabin = own && own->cabin && runtime.gameplay.State().cockpitView && !mapView.open;
                        const bool cabinAway = inCabin && !Nebula::CabinWalk::Piloting(*own);
                        if (!skyMap.open && !arcade)
                        {
                            Nebula::OrbitSelection::TargetQuery oq;
                            oq.selected = vp.selectedTarget;
                            oq.explicitTarget = chosenTarget;
                            oq.own = vp.ownVehicle;
                            oq.mapView = vp.mapView;
                            // Kütleçekim sapanı rotası: haritada ve yanından geçilecek cisim hedef seçiliyken dış görünümde.
                            const bool routeShown = mapView.open || (runtime.pilot.target != Nebula::InvalidEntity && forecaster.Current().valid
                                && runtime.pilot.target == forecaster.Current().body);
                            if (routeShown)
                            {
                                if (capture.Active()) updateForecast();
                                const Nebula::TrajectoryForecast& f = forecaster.Current();
                                oq.hideOwn = f.valid && !f.planned;   // rota çizgisi aracın koniğinin yerini alır
                            }
                            oq.display = vp.orbitDisplay;
                            oq.range = vp.displayRange;
                            oq.rangeFrom = vp.rangeFrom;
                            DrawOrbitOverlay(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, vp.frame, oq, runtime.physics.GetDiagnostics().time, dpiScale);
                            if (routeShown)
                                DrawTrajectoryForecast(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, vp.frame, forecaster.Current(), mapView.open ? mapView.body : runtime.pilot.target,
                                    runtime.physics.GetDiagnostics().time, dpiScale);
                        }
                        MarkerRange markerRange;
                        markerRange.range = vp.displayRange;
                        markerRange.from = vp.rangeFrom;
                        markerRange.keep[0] = runtime.pilot.target;
                        markerRange.keep[1] = camera.followId;
                        markerRange.vehicle = runtime.pilot.vehicle;
                        markerRange.altitudeBody = runtime.pilot.Orbit().valid ? runtime.pilot.Orbit().bodyEntity : Nebula::InvalidEntity;
                        if (arcade)
                        {
                            // Kenar okları savaş panellerinin arasındaki açık bantta; görünmeyen dost dronlar ve Dünya yalnız radarda.
                            markerRange.hide = own->id;
                            markerRange.combat = true;
                            markerRange.horizon = !inCabin;
                            markerRange.insetTop = 124.0f * dpiScale;
                            markerRange.insetBottom = 148.0f * dpiScale;
                        }
                        if (!cabinAway) DrawSceneMarkers(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, vp.frame, dpiScale, &hudBounds,
                            timelineShown ? MissionTimelineTop(ImVec2(0.0f, 0.0f), io.DisplaySize, dpiScale) : -1.0f, &markerRange);
                        separationCallouts.Update(scene, dt, runtime.physics.GetDiagnostics().time);
                        if (!skyMap.open)
                            separationCallouts.Draw(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, vp.frame, dpiScale, fonts.light);
                        DrawSkyMap(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, skyMap, dpiScale);
                        DrawTimeWarpHud(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, runtime.timeWarp, dpiScale, ManeuverSummary(runtime.maneuver));
                        switch (DrawTimeControls(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, simPaused, hud, dpiScale))
                        {
                        case TimeControl::Pause: simPaused = !simPaused; break;
                        case TimeControl::Slower: runtime.timeWarp.Decrease(); break;
                        case TimeControl::Faster: runtime.timeWarp.Increase(scene, runtime.physics); break;
                        default: break;
                        }
                        // Görev yayı (alt orta): aşamalar fizikten algılanır, T+ sahnenin efemeris saatinden.
                        float bottomFree = -1.0f;
                        // Kokpit (V): göstergeler ekran birimlerinde; görev yayı DU2'nin "GÖREV" sayfasında.
                        {
                            const Nebula::Entity* followed = scene.Find(runtime.gameplay.State().cameraTarget);
                            if (!followed || !followed->active) followed = scene.Find(Nebula::GameplaySystem::CameraTarget(scene));
                            cockpitDisplays.active = runtime.gameplay.State().cockpitView && !mapView.open && followed && followed->cockpit
                                && followed->id == runtime.pilot.vehicle && !followed->combat;   // savaş aracının konsolu CombatHud
                        }
                        if (missionTimeline.Valid() && !skyMap.open && !cockpitDisplays.active)
                        {
                            const double simTime = runtime.physics.GetDiagnostics().time;
                            updateTimeline(simTime);
                            bottomFree = DrawMissionTimeline(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, missionTimeline,
                                missionTimeline.Met(scene, simTime), timelineView, dt, dpiScale);
                        }
                        // Rota izleme: bildirim her görünümde, panel haritada (göstergelerin altında).
                        const Nebula::Entity* routeCraft = scene.Find(runtime.pilot.vehicle);
                        if (!arcade && !skyMap.open)
                        {
                            DrawRouteNotice(fg, io.DisplaySize, runtime.route.LastNotice(), routeNotice, dt, dpiScale);
                            if (mapView.open && !levelDone.active && routeCraft && routeCraft->vehicle && !routeCraft->combat && scene.environment.celestialFrame
                                && !runtime.ascent.Active() && !runtime.entry.Active())
                            {
                                RoutePanelInput rp;
                                rp.route = &runtime.route.Status();
                                rp.options = &runtime.rescueOptions;
                                rp.optionsTime = runtime.rescueTime;
                                rp.time = runtime.physics.GetDiagnostics().time;
                                rp.jd = Nebula::CelestialFrame::JulianDate(scene.environment, rp.time);
                                rp.availableDv = Nebula::VehicleDynamics::DeltaV(routeCraft->vehicle->spec, routeCraft->vehicle->state);
                                // Uçuş göstergesinin (sol sütun, ekranın dörtte biri) sağında; bildirimin altında.
                                const float left = 0.255f * io.DisplaySize.x, top = 140.0f * dpiScale;
                                const int request = DrawRoutePanel(fg, ImVec2(left, top), rp, dpiScale, !simPaused, hud);
                                if (request == 4) { runtime.rescueOptions.clear(); runtime.rescueTime = -1.0; }
                                else if (request != 0) routeRequest = request;
                            }
                        }
                        // Harita odağı ve kamera kipi.
                        const double hudTime = runtime.physics.GetDiagnostics().time;
                        const std::vector<Nebula::EntityId> focusOptions = MapFocusOptions(scene, runtime.pilot);
                        if (mapView.open && !skyMap.open && !levelDone.active)
                        {
                            const MapBarChoice choice = DrawMapFocusBar(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, focusOptions, mapView, dpiScale, bottomFree, hud);
                            if (choice.focusChosen) SelectMapFocus(mapView, choice.focus, scene, runtime.pilot, camera, hudTime);
                            if (choice.modeChosen) SelectMapCamera(mapView, choice.mode, scene, runtime.pilot, camera, hudTime);
                            if (choice.recenter) mapView.pan = {};
                        }
                        if (levelDone.active)
                        {
                            const float left = std::max(0.0f, AutoPauseSeconds - levelDone.elapsed);
                            const bool next = DrawLevelDoneBanner(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, levelDone.detail, levelDone.hasNext,
                                levelDone.autoPaused ? -1.0f : left, dpiScale, bottomFree, hud);
                            if (levelDone.hasNext && (next || (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_N, false))))
                                continueLevel(currentLevel + 1);
                        }
                        if (!skyMap.open)
                        {
                            if (!arcade) DrawPilotHud(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, vp.frame, runtime.pilot, runtime.physics.GetDiagnostics().time, dpiScale,
                                hudBounds.z >= hudBounds.x ? hudBounds.w + 8.0f * dpiScale : 0.0f, &cockpitDisplays);
                            if (!mapView.open && Nebula::CombatSystem::HasCombat(scene))
                            {
                                CombatHudInput ch;
                                ch.scene = &scene; ch.frame = &vp.frame; ch.combat = &runtime.combat; ch.encounter = &runtime.encounter; ch.feedback = &runtime.feedback;
                                ch.player = runtime.pilot.vehicle; ch.target = runtime.pilot.target;
                                ch.time = runtime.physics.GetDiagnostics().time; ch.dt = dt; ch.dpi = dpiScale;
                                ch.flightAssist = runtime.flightAssist; ch.interactive = !simPaused && cl.capture.empty();
                                SetCabinHud(ch, runtime.gameplay.State().cockpitView);
                                DrawCombatHud(fg, ImVec2(0.0f, 0.0f), io.DisplaySize, ch, combatHud);
                            }
                            const float* tr = cockpitDisplays.timelineRect;
                            if (cockpitDisplays.active && tr[2] > 0.0f && missionTimeline.Valid())
                            {
                                const double simTime = runtime.physics.GetDiagnostics().time;
                                updateTimeline(simTime);
                                DrawMissionTimeline(fg, ImVec2(tr[0], tr[1]), ImVec2(tr[2], tr[3]), missionTimeline,
                                    missionTimeline.Met(scene, simTime), timelineView, dt, dpiScale);
                            }
                        }
                        if (!inCabin && !cockpitDisplays.active)
                        {
                            ToolbarState bar;
                            bar.celestial = HasCelestialMarkers(scene);
                            bar.range = Nebula::OrbitSelection::RangeLabel(vp.displayRange) + (Nebula::OrbitSelection::ParseRangeSetting(settings.displayRange) < 0 ? " (otomatik)" : "");
                            bar.orbits = settings.orbitDisplay;
                            bar.map = mapView.open;
                            bar.skyMap = skyMap.open;
                            switch (DrawViewToolbar(fg, io.DisplaySize, bar, hud, dpiScale))
                            {
                            case ToolbarAction::RangeDown: stepRange(-1); break;
                            case ToolbarAction::RangeUp: stepRange(1); break;
                            case ToolbarAction::Orbits:
                                settings.orbitDisplay = settings.orbitDisplay == "off" ? "selected" : settings.orbitDisplay == "all" ? "off" : "all";
                                saveSettings();
                                break;
                            case ToolbarAction::Map:
                                updateForecast();
                                ToggleMapView(mapView, scene, runtime.pilot, camera, runtime.gameplay.State().cockpitView, hudTime);
                                break;
                            case ToolbarAction::SkyMap: skyMap.open = !skyMap.open; break;
                            case ToolbarAction::KeyHelp: keyHelp = true; break;
                            default: break;
                            }
                        }
                        // Fare göstergeye bu karede gelip bastıysa kamera sonraki karede de dönmez.
                        if (hud.hovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))) dragOnHud = true;
                        // Sahnede tıklama (sürükleme sayılmaz): haritada odak, dış görünümde hedef; araca tıklamak hedefi bırakır.
                        // Dış görünümde ekranı kaplayan cisim seçilmez (altındaki gezegene yanlışlıkla tıklanır).
                        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) worldClickAt = hud.interactive && !hud.hovered && !combatHud.hovering ? io.MousePos : ImVec2(-1.0f, -1.0f);
                        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
                        {
                            const bool click = worldClickAt.x >= 0.0f && hud.interactive && !hud.hovered
                                && std::hypot(io.MousePos.x - worldClickAt.x, io.MousePos.y - worldClickAt.y) < 4.0f * dpiScale;
                            worldClickAt = ImVec2(-1.0f, -1.0f);
                            if (click && !skyMap.open && !levelDone.active && !arcade && (mapView.open || !camera.firstPerson))
                                if (const Nebula::EntityId hit = PickMapBody(io.MousePos, ImVec2(0.0f, 0.0f), io.DisplaySize, scene, vp.frame, focusOptions, dpiScale,
                                        mapView.open ? -1.0f : 0.2f * io.DisplaySize.y); hit != Nebula::InvalidEntity)
                                {
                                    if (mapView.open) SelectMapFocus(mapView, hit, scene, runtime.pilot, camera, hudTime);
                                    else runtime.pilot.target = hit == runtime.pilot.vehicle ? Nebula::InvalidEntity : hit;
                                }
                        }
                    }
                    if (mode == Mode::Playing && hangarOpen && DrawHangar(pilotProfile, hangarOpen, io.DisplaySize, dpiScale, &audio))
                    {
                        if (Nebula::Entity* v = scene.Find(runtime.pilot.vehicle); v && v->combat) pilotProfile.ApplyTo(*v->combat);
                        savePilot();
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
                    DrawKeyHelpWindow(keyHelp, dpiScale);   // F1: tuş düzeni (menüde de)
                    renderer.MarkGpu("ekran", "göstergeler");
                    timed("göstergeler", [&] { ui.Render(); });
                    if (captureDirective.grabAfterDraw && captureHud) capture.EndFrame(captureHost);   // göstergelerle birlikte
                    renderer.EndFrame();
#if defined(_WIN32)
                    if (!cl.hidden) window.Show(cl.capture.empty());   // ilk sunulan kareden sonra (sonrakilerde etkisiz)
#endif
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
        savePilot();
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
