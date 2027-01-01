// Nebula Editor — düzenleyici ve simülasyon uygulaması.
//
// Katmanlar:
//   Engine/*          : sahne modeli, fizik, grafik (D3D11 + OpenGL), varlıklar, betikler, GPU simülasyonları
//   Runtime/*         : düzenleyici ve dışa aktarılan oyunun paylaştığı çalışma zamanı (pencere, ayarlar, ImGui
//                       katmanı, sahne çizimi SceneView, sahne güncellemesi SceneRuntime, oyun HUD'u, girdi)
//   Editor/*          : düzenleyici pencereleri (Hiyerarşi, Özellikler, Sahne ayarları), hazır sahneler, komutlar
// Bu dosya yalnızca bunları birleştirir: ana döngü, girdi, ana menü ve simülasyon/efekt/grafik pencereleri.

#include "../Engine/Graphics/Renderer/Renderer.h"
#include "../Engine/Graphics/PostProcess/PostProcessChain.h"
#include "../Engine/Assets/ModelImporter.h"
#include "../Engine/Physics/Ephemeris.h"
#include "../Engine/Vehicle/Appendages.h"
#include "../Engine/Gameplay/GameplaySystem.h"
#include "../Engine/Physics/PhysicsWorld.h"
#include "../Engine/Orbital/OrbitSelection.h"
#include "../Engine/Scene/Scene.h"
#include "../Engine/Scene/SceneSerializer.h"
#include "../Engine/Scripting/ScriptCompiler.h"
#include "../Engine/Scripting/ScriptSystem.h"
#include "../Engine/Simulation/NBodySimulation.h"
#include "../Engine/Simulation/BlackHoleRenderer.h"
#include "../Engine/Simulation/GravitationalWaves.h"

#include "../Runtime/App/AppSettings.h"
#include "App/FileDialogs.h"
#include "../Runtime/App/Win32Window.h"
#include "EditorCommands.h"
#include "EditorHistory.h"
#include "EditorPanels.h"
#include "../Runtime/Assets/ModelLibrary.h"
#include "../Runtime/Camera/OrbitCamera.h"
#include "ScenePicking.h"
#include "EntityFactory.h"
#include "ProjectAssets.h"
#include "ScriptEditorPanel.h"
#include "ProjectSettingsPanel.h"
#include "GameExporter.h"
#include "ProjectGenerator.h"
#include "ProjectManagerPanel.h"
#include "../Runtime/Core/Paths.h"
#include "../Runtime/Audio/SynthAudio.h"
#include "../Runtime/UI/ImGuiLayer.h"
#include "../Engine/Graphics/Mesh/PrimitiveMesh.h"
#include "../Runtime/Rendering/PbrSceneRenderer.h"
#include "BuiltInObjects.h"
#include "ObjectBrowserPanel.h"
#include "../Runtime/Rendering/ViewerRendering.h"
#include "../Engine/Math/ViewerMath.h"
#include "../Runtime/App/BackendFactory.h"
#include "../Runtime/Input/InputReader.h"
#include "../Runtime/Rendering/SceneView.h"
#include "../Runtime/Scene/GpuComputeBinding.h"
#include "../Runtime/Scene/SceneRuntime.h"
#include "../Runtime/UI/PilotHud.h"
#include "../Engine/Vehicle/CabinWalk.h"
#include "../Runtime/UI/CabinDisplays.h"
#include "../Runtime/UI/CombatHud.h"
#include "../Runtime/UI/OrbitOverlay.h"
#include "../Runtime/UI/KeyHelp.h"
#include "../Runtime/UI/LoadingScreen.h"
#include "../Runtime/Rendering/IncidentMeter.h"
#include "../Runtime/UI/GameHud.h"
#include "../Runtime/UI/CelestialHud.h"
#include "../Runtime/UI/SeparationCallouts.h"
#include "../Runtime/UI/SystemFonts.h"

#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_internal.h"   // DockBuilder (varsayılan pencere yerleşimi)
#include "ImGuizmo.h"

#if defined(_WIN32)
#include <objbase.h>
#pragma comment(lib, "ole32.lib")
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace NebulaApp;

namespace
{
	constexpr float Pi = 3.14159265358979323846f;
	constexpr float DegToRad = Pi / 180.0f;
	constexpr float MoveSpeedUnitsPerSecond = 1.8f;
	constexpr float RotationSpeedDegreesPerSecond = 90.0f;

	enum class DemoScene { Editor, Galaxy, PhysicalGalaxy, BlackHole, GravitationalWaves, LocalGroup };

	bool IsGalaxyScene(DemoScene scene)
	{
		return scene == DemoScene::Galaxy || scene == DemoScene::PhysicalGalaxy || scene == DemoScene::LocalGroup;
	}

	// Bir galaksi sahnesinin backend geçişinde korunan ayarları ve durumu.
	struct GalaxySceneState
	{
		Nebula::GalaxyCollisionSetup setup;
		Nebula::NBodyStepSettings step;
		Nebula::NBodyRenderSettings render;
		Nebula::NBodySnapshot snapshot;
		Nebula::LocalGroupSetup localGroup = Nebula::LocalGroupSetup::Canonical(); // yalnızca Yerel Küme sahnesi
	};

	// Yerel Küme (F7): van der Marel ve ark. 2012 kanonik modeli; 1 kpc, 1e10 M☉ birimleri.
	GalaxySceneState MakeLocalGroupState()
	{
		GalaxySceneState state;
		const Nebula::PhysicalUnitSystem& units = state.localGroup.units;
		state.step.timeStep = 0.1f;   // 0,47 milyon yıl
		state.step.stepsPerFrame = 2;
		state.step.captureModel = Nebula::CaptureModel::RelativisticLossCone;
		state.step.speedOfLight = static_cast<float>(units.SpeedOfLight());
		state.render.brightness = 0.35f;
		state.render.starSizePx = 2.0f;
		state.render.colorA[0] = 0.60f; state.render.colorA[1] = 0.78f; state.render.colorA[2] = 1.0f;   // Samanyolu
		state.render.colorB[0] = 1.0f; state.render.colorB[1] = 0.72f; state.render.colorB[2] = 0.42f;   // M31
		return state;
	}

	// Fiziksel birimli sahne: aynı dinamik model, fiziksel birimler, görelilik yakalama koşulu ve daha yüksek çözünürlük.
	GalaxySceneState MakePhysicalGalaxyState(const Nebula::PhysicalUnitSystem& units)
	{
		GalaxySceneState state;
		state.setup.particleCount = 32768;
		// Bulge ve disk parçacıkları eşit kütleli olsun: f = M_bulge / (M_bulge + M_disk). Eşit olmayan kütleler
		// iki-cisim etkileşimiyle yapay kütle ayrışması (ağır parçacıkların merkeze çökmesi) üretir.
		state.setup.bulgeParticleFraction = state.setup.bulgeMass / (state.setup.bulgeMass + state.setup.diskMass);
		state.setup.softening = 0.03f; // 150 pc
		state.step.captureModel = Nebula::CaptureModel::RelativisticLossCone;
		state.step.speedOfLight = static_cast<float>(units.SpeedOfLight());
		state.step.stepsPerFrame = 2;
		return state;
	}

	const char* DemoSceneName(DemoScene scene)
	{
		switch (scene)
		{
		case DemoScene::Galaxy: return "Galaksi çarpışması (GPU N-cisim)";
		case DemoScene::PhysicalGalaxy: return "Galaksi çarpışması — fiziksel birimler";
		case DemoScene::BlackHole: return "Kara delik (Kerr ışın izleme)";
		case DemoScene::GravitationalWaves: return "Kütleçekim dalgası (doğrusal GR)";
		case DemoScene::LocalGroup: return "Yerel Küme — Samanyolu, M31, M33";
		default: return "Düzenleyici";
		}
	}

	// Son açılan sahneler: en yeni önce, en fazla 10; çalışma klasöründe recent_scenes.txt (UTF-8, satır başına bir yol).
	constexpr const char* RecentScenesFile = "recent_scenes.txt";
	constexpr size_t MaxRecentScenes = 10;

	std::vector<std::string> LoadRecentScenes()
	{
		std::vector<std::string> list;
		std::ifstream in(RecentScenesFile, std::ios::binary);
		std::string line;
		while (std::getline(in, line) && list.size() < MaxRecentScenes)
		{
			if (!line.empty() && line.back() == '\r') line.pop_back();
			std::error_code ec;   // taşınan ya da silinen sahne listede kalmaz
			if (!line.empty() && std::filesystem::exists(std::filesystem::u8path(line), ec)) list.push_back(line);
		}
		return list;
	}

	void SaveRecentScenes(const std::vector<std::string>& list)
	{
		std::ofstream out(RecentScenesFile, std::ios::binary);
		for (const std::string& path : list) out << path << "\n";
	}

	void PushRecentScene(std::vector<std::string>& list, const std::string& path)
	{
		std::error_code ec;
		const std::string normalized = std::filesystem::absolute(std::filesystem::u8path(path), ec).u8string();
		list.erase(std::remove(list.begin(), list.end(), normalized), list.end());
		list.insert(list.begin(), normalized);
		if (list.size() > MaxRecentScenes) list.resize(MaxRecentScenes);
		SaveRecentScenes(list);
	}

	// Yüzer pencerelerin görünürlüğü (konum ve boyutları ImGui ini dosyasında saklanır).
	struct EditorWindows
	{
		bool hierarchy = true;
		bool objectBrowser = true;
		bool inspector = true;
		bool sceneSettings = true;
		bool simulation = true;
		bool effects = false;
		bool graphics = false;
		bool stats = true;
		bool shortcuts = false;
		bool code = false;      // Kod (betik düzenleyici); ortada Sahne'nin yanında sekme olarak açılır
		bool console = true;    // Konsol (betik günlüğü, derleme iletileri)
		bool project = false;   // Proje ayarları (game.json, dışa aktarma)
		bool projectManager = false;   // Proje yöneticisi (yeni, aç, son projeler)
	};

	// Sahne penceresi (viewport) ve dönüştürme tutamacı (gizmo) durumu.
	struct EditorViewportState
	{
		ImVec2 position{ 0, 0 };          // görüntünün ekran konumu (piksel)
		ImVec2 size{ 0, 0 };              // görüntü alanı boyutu (piksel); sahne bu çözünürlükte çizilir
		bool hovered = false;             // geçen karede fare sahne görüntüsünün üzerindeydi
		bool cameraDrag = false;          // kamera sürüklemesi sahnede başladı (fare dışarı çıksa da sürer)
		bool gizmoBusy = false;           // geçen karede gizmo üzerindeydi veya sürükleniyordu
		ImGuizmo::OPERATION operation = ImGuizmo::TRANSLATE;
		bool gizmoVisible = true;         // Q: gizmo kapalı (yalnız seçim)
		ImGuizmo::MODE space = ImGuizmo::LOCAL;
		bool snap = false;                // Ctrl basılıyken de adımlı
	};

	struct FrameStats
	{
		std::array<float, 120> frameTimesMs{};
		size_t cursor = 0;
		float fps = 0.0f;
		float accumulated = 0.0f;
		int frames = 0;

		void Push(float dtSeconds)
		{
			frameTimesMs[cursor] = dtSeconds * 1000.0f;
			cursor = (cursor + 1) % frameTimesMs.size();
			accumulated += dtSeconds;
			++frames;
			if (accumulated >= 0.5f)
			{
				fps = frames / accumulated;
				accumulated = 0.0f;
				frames = 0;
			}
		}
	};
}

#if defined(_WIN32)
// Çift GPU'lu dizüstülerde (NVIDIA Optimus / AMD PowerXpress) sürücüden yüksek performanslı GPU'yu ister.
extern "C"
{
	__declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
	__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

#if defined(_WIN32)
namespace
{
	// Pencere thread'i COM'u STA olarak açar. Kabuk iletişim kutuları (IFileOpenDialog, GetOpenFileName) bunu ister;
	// MTA'da pencere hiç görünmeden düzenleyici donar. SynthAudio COM'u MTA açtığı için ondan önce kurulmalıdır
	// (o da STA'yı olduğu gibi kabul eder). Kaynak: Microsoft Learn, CoInitializeEx ve IFileDialog.
	struct ComApartment
	{
		const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		ComApartment() = default;
		ComApartment(const ComApartment&) = delete;
		ComApartment& operator=(const ComApartment&) = delete;
		~ComApartment() { if (SUCCEEDED(result)) CoUninitialize(); }
	};
}
#endif

int main(int argc, char** argv)
{
#if defined(_WIN32)
	const ComApartment comApartment;   // ilk nesne: ses ve pencerelerden önce kurulur, en son kapanır
#endif
	try
	{
		// --project <klasör>: düzenlenecek oyun projesi (içerik kökü). Kalan bağımsız değişkenler: [backend] [sahne].
		std::string projectArgument;
		std::vector<std::string> arguments = Paths::CommandLineArguments(argc, argv);
		if (const auto at = std::find(arguments.begin(), arguments.end(), "--project"); at != arguments.end() && at + 1 != arguments.end())
		{
			projectArgument = *(at + 1);
			arguments.erase(at, at + 2);
		}

		// Ayarlar ve pencere yerleşimi: başlatılan klasörde settings.json varsa orada (kaynak ağacı), yoksa kullanıcı
		// klasöründe. Mutlak yol: içerik kökü (çalışma klasörü) projeyle değişse de aynı dosyalar kullanılır.
		std::error_code pathError;
		const std::filesystem::path startDirectory = std::filesystem::current_path(pathError);
		const std::filesystem::path configDirectory = std::filesystem::exists(startDirectory / "settings.json", pathError)
			? startDirectory : Paths::UserDataDirectory("NebulaEditor");
		const std::filesystem::path settingsPath = configDirectory / "settings.json";
		const std::string iniPath = (configDirectory / "editor_layout.ini").u8string();
		if (!projectArgument.empty() && !Paths::EnterContentRoot(std::filesystem::u8path(projectArgument)))
			throw std::runtime_error("Proje klasörü açılamadı: " + projectArgument);
		const bool startedInProject = std::filesystem::exists(GameProject::FileName, pathError);
		// Projesiz başlatma (çift tıklama ya da motor çözümünden F5): proje yöneticisi açılır, çalışma dosyaları kullanıcı klasöründe durur.
		if (!startedInProject)
		{
			const std::filesystem::path scratch = Paths::UserDataDirectory("NebulaEditor") / "Projesiz";
			std::filesystem::create_directories(scratch, pathError);
			Paths::EnterContentRoot(scratch);
		}
		AppSettings settings = LoadSettings(settingsPath);
		std::string requestedBackend = arguments.size() > 1 ? ToLower(arguments[1]) : settings.backend;
		if (!IsBackendSupportedOnPlatform(requestedBackend))
		{
			std::cout << "[Startup] Komut satiri backend desteklenmiyor: " << requestedBackend << ". "
				<< OsDefaultBackend << " kullanilacak.\n";
			requestedBackend = OsDefaultBackend;
		}

		// Backend geçişinde korunan uygulama durumu; pencere ve tüm GPU kaynakları her geçişte yeniden kurulur.
		EffectSettings fx;
		EditorWindows windows;
		bool uiVisible = true;
		bool keyHelp = false;                         // F1: tuş düzeni paneli (her yerde; Runtime/UI/KeyHelp)
		Nebula::Scene editorScene;                    // düzenleyici sahnesi (oyun nesneleri)
		editorScene.name = "Yeni sahne";
		EditorSelection selection;
		SeparationCallouts separationCallouts;   // Oynat'ta ayrılma yazıları (Runtime/UI/SeparationCallouts)
		if (!editorScene.Entities().empty()) selection.entity = editorScene.Entities().front().id;
		SceneRuntime sceneRuntime;                    // Oynat modu: fizik + oyun mantığı + betik saati (dışa aktarılan oyunla aynı)
		Nebula::PhysicsWorld& physics = sceneRuntime.physics;
		std::optional<Nebula::Scene> playSnapshot;    // Oynat'a basıldığı andaki sahne (Durdur geri yükler)
		bool physicsPlaying = false;
		Nebula::GameplaySystem& gameplay = sceneRuntime.gameplay; // oyun mantığı (Oyuncu, Toplanabilir); yalnız Oynat'ta çalışır
		EditorHistory history;                        // geri al / yinele + kaydedilmemiş değişiklik takibi
		history.Reset(editorScene, true);
		std::string scenePath;                        // açık sahne dosyası (boş: kaydedilmemiş)
		std::string sceneMessage;                     // son kaydet/aç sonucu (durum satırı)
		SynthAudio audio;                             // oyun sesleri: MIDI müzik ve notalar + sentezlenmiş efektler
		CombatHudState combatHud;
		CabinDisplays cabinDisplays;
		Nebula::ScriptSystem scripts;                 // C++ betikleri (MSVC ile derlenen DLL); yalnız Oynat'ta çalışır
		scripts.SetAudio(&audio);
		sceneRuntime.audio = &audio;
		ScriptEditorPanel scriptPanel("Scripts");     // Kod penceresi + arka plan derleyicisi (scripts'ten sonra yok edilir)
		EditorUserData userData;                      // son projeler, dışa aktarma hedefleri (%APPDATA%/NebulaEditor)
		ProjectSettingsPanel projectPanel(userData);  // game.json + tek tıkla dışa aktarma
		ProjectManagerPanel projectManager(userData);
		if (startedInProject)
		{
			projectPanel.Open(GameProject::FileName);
			std::string sdkError;
			if (!ProjectGenerator::EnsureSdkPath(std::filesystem::current_path(pathError), &sdkError)) std::cout << "[Startup] " << sdkError << "\n";
			userData.PushRecent(Paths::ContentRoot(), projectPanel.Project().name);
			userData.Save();
		}
		windows.projectManager = !startedInProject;
		SkyMapState skyMap;                           // Oynat: gök haritası (M)
		ModelLibrary models;                          // içe aktarılan 3B modeller (OBJ, glTF)
		std::vector<std::string> recentScenes = LoadRecentScenes();
		std::vector<std::string> projectScenes;       // Sahne menüsü: Scenes/**/*.nscene (menü açılınca yenilenir)
		KeyboardPoller keyboard;                      // betik girdisi (sanal tuş kodları; basılma kenarı için önceki kare)
		EditorViewportState viewportUi;
		OrbitCamera camera;
		Nebula::PostProcessSettings postSettings;
		postSettings.bloomEnabled = false;            // editör varsayılanı: dokulu görünüm, efektler kapalı (B ile açılır)
		const Nebula::PhysicalUnitSystem physicalUnits;
		GalaxySceneState galaxyStates[3] = { GalaxySceneState{}, MakePhysicalGalaxyState(physicalUnits), MakeLocalGroupState() }; // [1]: fiziksel, [2]: Yerel Küme
		Nebula::BlackHoleSettings blackHoleSettings;
		Nebula::GravitationalWaveSetup gravitationalWaveSetup;
		Nebula::GravitationalWaveStepSettings gravitationalWaveStep;
		Nebula::GravitationalWaveRenderSettings gravitationalWaveRender;
		float gravitationalWaveMassMsun = 60.0f;   // yalnızca fiziksel birim gösterimi için
		DemoScene demoScene = DemoScene::Editor;
		float rayTraceScale = 0.75f;     // kara delik ışın izleme çözünürlük ölçeği
		bool firstRun = true;
		bool switchBackend = false;
		uint32_t windowWidth = settings.width;
		uint32_t windowHeight = settings.height;
#if defined(_WIN32)
		int windowX = CW_USEDEFAULT;
		int windowY = CW_USEDEFAULT;
#endif

		do
		{
			switchBackend = false;
			CreatedBackend created = CreateBackend(requestedBackend);
			std::unique_ptr<Nebula::IRenderBackend> backend = std::move(created.backend);
			const Nebula::ShaderDescription shaderDescription = created.viewerShader;

#if defined(_WIN32)
			ImGui_ImplWin32_EnableDpiAwareness();
			const std::wstring initialTitle(settings.title.begin(), settings.title.end());
			g_windowEvents = WindowEvents{};
			AppWindow window(windowWidth, windowHeight, initialTitle, windowX, windowY);
			uint32_t viewportWidth = settings.width;
			uint32_t viewportHeight = settings.height;
			window.GetClientSize(viewportWidth, viewportHeight);
			const float dpiScale = ImGui_ImplWin32_GetDpiScaleForHwnd(window.GetHandle());
#else
			uint32_t viewportWidth = settings.width;
			uint32_t viewportHeight = settings.height;
			const float dpiScale = 1.0f;
#endif
			// Sahnenin çizildiği çözünürlük: arayüz açıkken "Sahne" penceresinin görüntü alanı, kapalıyken pencerenin tamamı.
			uint32_t sceneWidth = viewportWidth;
			uint32_t sceneHeight = viewportHeight;

			Nebula::Renderer renderer(std::move(backend));
			Nebula::BackendInitInfo initInfo{};
			initInfo.width = viewportWidth;
			initInfo.height = viewportHeight;
#if defined(_WIN32)
			initInfo.nativeWindow = window.GetHandle();
#endif
			initInfo.antialiasingEnabled = settings.antialiasing;
			initInfo.vsyncEnabled = settings.vsync;
			renderer.Initialize(initInfo);

			NebulaApp::ImGuiLayer ui;
#if defined(_WIN32)
				ui.Initialize(window.GetHandle(), renderer, dpiScale, iniPath.c_str());
				// Türkçe karakterler, vektör ikonlar (bulunamazsa WithIcon yalnız metin döner), semboller, Consolas.
				const SystemFonts fonts = LoadSystemFonts(17.0f);
				g_iconFontLoaded = fonts.iconFont;
				ImFont* monoFont = fonts.mono;   // Kod penceresi (Consolas)
#endif

			{
				// Tüm GPU kaynakları bu blokta yaşar: renderer.Shutdown()'dan önce serbest kalırlar.
				// Sahne çizimi (PBR + tel kafes görünüm modları + ızgara + izler): dışa aktarılan oyunla ortak.
				SceneView sceneView;
				sceneView.Initialize(renderer, shaderDescription);
				const std::shared_ptr<Nebula::Material> material = sceneView.Material();
				PbrSceneRenderer& pbrScene = sceneView.Pbr();

				PrimitiveCache primitives(renderer, NebulaApp::CreatePrimitivePipeline());
				NebulaApp::GpuComputeBinding gpuCompute(renderer, physics);
				// Nesne varlıkları: temel şekiller (editörün dosyaları) + projenin Assets/Objects klasörü (aynı kimlikte projeninki geçerlidir).
				Nebula::ObjectAssetLibrary objectAssets;
				{
					std::vector<std::string> shapes;
					for (size_t i = 0; i < primitives.BuiltInCount() && i < primitives.Count(); ++i) shapes.push_back(primitives.Name(i));
					AddBuiltInObjectAssets(objectAssets, shapes);
					std::vector<std::string> errors;
					objectAssets.LoadDirectory((ProjectAssets::EditorResources() / ObjectAssetDirectory).u8string(), &errors);
					objectAssets.LoadDirectory(ObjectAssetDirectory, &errors);
					for (const std::string& error : errors) std::fprintf(stderr, "Nesne varlığı: %s\n", error.c_str());
				}
				const Nebula::MeshVolumeQuery meshVolume = MakeMeshVolumeQuery(primitives);
				ObjectBrowserPanel objectBrowser;
				auto axisX = renderer.CreateMesh(BuildLineMesh({ { 0, 0, 0 }, { 1.5f, 0, 0 } }));
				auto axisY = renderer.CreateMesh(BuildLineMesh({ { 0, 0, 0 }, { 0, 1.5f, 0 } }));
				auto axisZ = renderer.CreateMesh(BuildLineMesh({ { 0, 0, 0 }, { 0, 0, 1.5f } }));

				// HDR sahne hedefi + bloom + ton eşleme. MSAA, sahne hedefinin örnek sayısıdır.
				Nebula::PostProcessChain post;
				post.Initialize(renderer);
				auto sceneSampleCount = [&]() { return settings.antialiasing ? renderer.GetMaxSampleCount() : 1u; };
				post.Resize(sceneWidth, sceneHeight, sceneSampleCount());
				// Sahne penceresinin görüntüsü: post-process zincirinin çıktısı (tek örnekli RGBA8, sRGB kodlu).
				std::shared_ptr<Nebula::RenderTarget> sceneOutput;
				// Yeniden boyutlanınca eski hedef, bu karenin ImGui çizimi (ImGui::Image eski tutamacı kaydetti) bitene kadar
				// canlı tutulur: ertelenmiş kaynak silme. Aksi hâlde ui.Render() serbest bırakılmış SRV/dokuyu bağlar.
				std::shared_ptr<Nebula::RenderTarget> retiredSceneOutput;
				auto ensureSceneOutput = [&]() {
					const auto* d = sceneOutput ? &sceneOutput->GetDescription() : nullptr;
					if (d && d->width == sceneWidth && d->height == sceneHeight) return;
					Nebula::RenderTargetDescription desc;
					desc.width = sceneWidth;
					desc.height = sceneHeight;
					desc.format = Nebula::TextureFormat::RGBA8;
					desc.debugName = "EditorViewport";
					retiredSceneOutput = std::move(sceneOutput);
					sceneOutput = renderer.CreateRenderTarget(desc);
				};

				FrameStats stats;

				// Galaksi çarpışması demosu: fizik (compute) + çizim (vertex pulling) tamamen GPU'da.
				const bool computeAvailable = renderer.SupportsCompute();
				const std::string deviceDescription = renderer.GetDeviceDescription();
				std::cout << "[Renderer] Cihaz: " << deviceDescription << "\n";
				Nebula::NBodySimulation galaxies[3];   // [0]: klasik model, [1]: fiziksel birimli model, [2]: Yerel Küme
				auto galaxyIndex = [&]() {
					return demoScene == DemoScene::PhysicalGalaxy ? 1 : (demoScene == DemoScene::LocalGroup ? 2 : 0);
				};
				auto resetGalaxy = [&](int g) {
					if (g == 2) galaxies[g].ResetLocalGroup(galaxyStates[g].localGroup);
					else galaxies[g].Reset(galaxyStates[g].setup);
				};
				// Kara delik demosu: Kerr ışın izleme, piksel başına GPU'da.
				Nebula::BlackHoleRenderer blackHole;
				bool blackHoleReady = false;
				// Kütleçekim dalgası demosu: doğrusal Einstein denklemleri 3D ızgarada GPU'da.
				Nebula::GravitationalWaveSimulation gravitationalWaves;
				auto frameGravitationalWaves = [&]() {
					camera.target = { 0, 0, 0 };
					camera.yawDeg = 30.0f;
					camera.pitchDeg = 28.0f;
					camera.orthographic = false;
					camera.Frame(gravitationalWaveRender.latticeHalfSize * 0.9f);
				};
				auto restartGalaxy = [&]() {
					const int g = galaxyIndex();
					if (!galaxies[g].IsReady() && !computeAvailable) return;
					resetGalaxy(g);
				};
				auto frameGalaxy = [&]() {
					camera.target = { 0, 0, 0 };
					camera.yawDeg = 20.0f;
					camera.pitchDeg = 50.0f;
					camera.Frame(galaxies[galaxyIndex()].GetSceneRadius() * 0.75f);
				};
				auto frameBlackHole = [&]() {
					camera.target = { 0, 0, 0 };
					camera.yawDeg = 0.0f;
					camera.pitchDeg = 8.0f;
					camera.distance = 30.0f;
					camera.orthographic = false;
				};
				// Düzenleyici sahnesi: nesne yarıçapı mesh'in sınır küresinden (ölçekle) bulunur.
				auto entityRadius = [&](const Nebula::Entity& e) -> float { return SceneView::EntityRadius(e, primitives, fx.creaseAngle); };
				auto focusEntity = [&](Nebula::EntityId id) {
					const Nebula::Entity* e = editorScene.Find(id);
					if (!e) return;
					camera.target = e->transform.position;
					camera.Frame(entityRadius(*e));
				};
				// Düzenleyici sahnesini içine alan orijin merkezli kürenin yarıçapı (kamera uzak düzlemi için).
				auto editorSceneRadius = [&]() { return SceneView::SceneRadius(editorScene, primitives, fx.creaseAngle); };
				// Tüm sahneyi orijin merkezli bir küreyle sığdırır.
				auto frameEditorScene = [&]() {
					float radius = 0.5f;
					for (const Nebula::Entity& e : editorScene.Entities())
						if (e.active) radius = std::max(radius, static_cast<float>(Length(e.transform.position)) + entityRadius(e));
					const float fov = camera.fovDeg;
					const bool ortho = camera.orthographic;
					camera = OrbitCamera{};
					camera.fovDeg = fov;
					camera.orthographic = ortho;
					camera.Frame(radius);
				};
				// Açılış görünümü. Araç taşıyan sahnede gezegenler de vardır; bütün sahneyi sığdırmak boş uzay gösterir. Araçtan
				// başlanır, sınır küresi ona değen gövdeler (katlar, güçlendiriciler) eklenir, bu küme çerçevelenir.
				auto frameOpenedScene = [&]() {
					models.Resolve(editorScene, primitives);   // boyutlar modellerden gelir
					frameEditorScene();
					const auto& entities = editorScene.Entities();
					const Nebula::Entity* vehicle = nullptr;
					for (const Nebula::Entity& e : entities)
						if (e.active && e.vehicle && !vehicle) vehicle = &e;
					if (!vehicle) return;
					auto center = vehicle->transform.position;
					double radius = entityRadius(*vehicle);
					std::vector<bool> used(entities.size(), false);
					for (bool grown = true; grown;)
					{
						grown = false;
						for (size_t i = 0; i < entities.size(); ++i)
						{
							const Nebula::Entity& e = entities[i];
							if (used[i] || &e == vehicle || !e.active || !e.meshRenderer || e.celestial || e.meshRenderer->mesh.rfind("planet:", 0) == 0) continue;
							const auto d = e.transform.position - center;
							const double distance = Length(d), r = entityRadius(e);
							if (distance > radius + r) continue;
							used[i] = grown = true;
							if (distance + r <= radius) continue;
							const double merged = distance + radius <= r ? r : 0.5 * (distance + radius + r);   // iki küreyi saran en küçük küre
							if (distance > 0.0) center = center + d * ((merged - radius) / distance);
							radius = merged;
						}
					}
					camera.target = center;
					camera.Frame(static_cast<float>(radius));
				};
				auto setScene = [&](DemoScene next) {
					if (IsGalaxyScene(next) && !computeAvailable) return;
					demoScene = next;
					if (IsGalaxyScene(next))
					{
						const int g = galaxyIndex();
						if (!galaxies[g].IsReady())
						{
							galaxies[g].Initialize(renderer);
							if (galaxyStates[g].snapshot.IsValid()) galaxies[g].Restore(galaxyStates[g].snapshot); // backend geçişinden önceki durum
							else resetGalaxy(g);
							galaxyStates[g].snapshot = {};
						}
						frameGalaxy();
					}
					else if (next == DemoScene::BlackHole)
					{
						if (!blackHoleReady)
						{
							blackHole.Initialize(renderer);
							blackHoleReady = true;
						}
						frameBlackHole();
					}
					else if (next == DemoScene::GravitationalWaves)
					{
						if (!computeAvailable) { demoScene = DemoScene::Editor; return; }
						if (!gravitationalWaves.IsReady())
						{
							gravitationalWaves.Initialize(renderer);
							gravitationalWaves.Reset(gravitationalWaveSetup);
						}
						frameGravitationalWaves();
					}
					else
					{
						frameOpenedScene();
					}
				};
				// Tek tuşla (Backspace) tüm görsel efektler varsayılana döner; fizik parametrelerine dokunulmaz.
				auto resetEffects = [&]() {
					fx = EffectSettings{};
					postSettings = Nebula::PostProcessSettings{};
					postSettings.bloomEnabled = false;
					for (GalaxySceneState& state : galaxyStates) state.render = Nebula::NBodyRenderSettings{};
					const float spin = blackHoleSettings.spin; // spin fiziksel bir parametre, efekt değil
					blackHoleSettings = Nebula::BlackHoleSettings{};
					blackHoleSettings.spin = spin;
				};
				// Oynat / Duraklat / Durdur (oyun motorlarındaki Play modu): Oynat'ta sahne saklanır, Durdur'da geri yüklenir.
				auto applyPlayAction = [&](PlayAction action) {
					switch (action)
					{
					case PlayAction::Play:
						if (!playSnapshot) { playSnapshot = editorScene; sceneRuntime.Reset(); separationCallouts.Reset(); }
						physicsPlaying = true;
						break;
					case PlayAction::Pause:
						physicsPlaying = false;
						audio.StopAllTones();
						Nebula::GameplaySystem::ClearForces(editorScene);
						break;
					case PlayAction::Stop:
						scripts.StopAll(&editorScene); // OnDestroy sahne geri yüklenmeden önce çalışır
						if (playSnapshot) { editorScene = *playSnapshot; playSnapshot.reset(); }
						physicsPlaying = false;
						physics.Reset();
						gameplay.Reset();
						break;
					case PlayAction::StepOnce:
						if (!playSnapshot) { playSnapshot = editorScene; physics.Reset(); gameplay.Reset(); }
						physicsPlaying = false;
						physics.Step(editorScene);
						Nebula::UpdateTrails(editorScene);
						break;
					case PlayAction::RestartMeasurement:
						physics.RestartMeasurement();
						break;
					default:
						break;
					}
				};
				// Sahne dosyası (.nscene): Yeni / Aç / Kaydet / Farklı kaydet. Oynatılırken kaydedilen, düzenleme halidir.
				auto newScene = [&]() {
					applyPlayAction(PlayAction::Stop);
					editorScene.Clear();
					editorScene.environment = Nebula::SceneEnvironment{};
					Nebula::Ephemeris::Use("");
					editorScene.name = "Yeni sahne";
					selection.entity = Nebula::InvalidEntity;
					scenePath.clear();
					sceneMessage = "Yeni sahne";
					history.Reset(editorScene, true);
					if (demoScene != DemoScene::Editor) setScene(DemoScene::Editor);
				};
				auto saveSceneTo = [&](const std::string& path) {
					if (path.empty()) return;
					const Nebula::Scene& toSave = playSnapshot ? *playSnapshot : editorScene;
					std::string error;
					if (Nebula::SceneSerializer::Save(toSave, path, &error))
					{
						scenePath = path;
						std::error_code ec;
						const std::filesystem::path inside = std::filesystem::weakly_canonical(std::filesystem::u8path(path), ec).lexically_relative(
							std::filesystem::weakly_canonical(Paths::ContentRoot(), ec));
						const bool inProject = !inside.empty() && *inside.begin() != std::filesystem::path("..");
						sceneMessage = inProject ? "Kaydedildi: " + inside.generic_u8string()
							: "Kaydedildi ama proje dışında, oyuna girmez (Scenes klasörüne kaydedin): " + path;
						PushRecentScene(recentScenes, path);
						if (!playSnapshot) history.Capture(editorScene); // henüz kaydedilmemiş son düzenleme
						history.MarkSaved();
					}
					else sceneMessage = "Kaydedilemedi: " + error;
				};
				auto saveSceneAs = [&]() {
#if defined(_WIN32)
					saveSceneTo(SaveSceneFileDialog(window.GetHandle(), editorScene.name + ".nscene"));
#endif
				};
				auto saveScene = [&]() {
					if (scenePath.empty()) saveSceneAs();
					else saveSceneTo(scenePath);
				};
				// Sahne açma sıraya alınır, kare aralarında adım adım yapılır (loadQueuedScene): model ve dokular 10 s'yi aşabilir; bu sürede
				// yükleme ekranı çizilir ve pencere mesajları işlenir (oyuncu programındaki yükleme ile aynı ısınma yolu).
				std::string queuedScene;
				auto openSceneAt = [&](const std::string& path) { if (!path.empty()) queuedScene = path; };
				// false: yükleme sırasında pencere kapatıldı.
				auto loadQueuedScene = [&]() -> bool {
					const std::string path = std::move(queuedScene);
					queuedScene.clear();
					LoadingState loading;
					loading.Begin(0, std::filesystem::u8path(path).stem().u8string(), "");
					bool open = true;
					auto lastPresent = std::chrono::steady_clock::now();
					const auto present = [&](float progress, const char* text) {
						const auto t = std::chrono::steady_clock::now();
						const float step = std::chrono::duration<float>(t - lastPresent).count();
						lastPresent = t;
						loading.Advance(progress, text);
						const GameProject& project = projectPanel.Project();
						ui.BeginFrame();
						DrawLoadingScreen(ImGui::GetForegroundDrawList(), ImGui::GetIO().DisplaySize, loading, project.menu, project.DisplayTitle(), fonts, dpiScale, step);
						const float clear[4] = { 0.02f, 0.025f, 0.03f, 1.0f };
						renderer.BeginRenderPass(nullptr, clear, true);
						ui.Render();
						renderer.EndFrame();
						open = window.PumpMessages() && open;
					};
					present(0.05f, "Sahne okunuyor");
					Nebula::Scene loaded;
					std::string error;
					if (!Nebula::SceneSerializer::Load(loaded, path, &error)) { sceneMessage = "Açılamadı: " + error; return open; }
					present(0.15f, "Modeller yükleniyor");
					applyPlayAction(PlayAction::Stop);
					editorScene = std::move(loaded);
					Nebula::Appendages::Update(editorScene, 0.0, 0.0);   // eklentiler ebeveynlerinin üzerine oturur
					selection.entity = Nebula::InvalidEntity;
					scenePath = path;
					sceneMessage = "Açıldı: " + path;
					PushRecentScene(recentScenes, path);
					history.Reset(editorScene, true);
					if (demoScene != DemoScene::Editor) setScene(DemoScene::Editor);
					frameOpenedScene();
					pbrScene.BeginWarmUp(editorScene, primitives);
					for (bool done = false; !done && open;)
					{
						done = pbrScene.WarmUp(0.08);
						const size_t n = pbrScene.WarmUpTotal(), k = pbrScene.WarmUpDone();
						char text[96];
						std::snprintf(text, sizeof(text), "Modeller ve dokular hazırlanıyor (%zu / %zu)", k, n);
						present(n ? 0.3f + 0.6f * float(k) / float(n) : 0.9f, text);
					}
					if (open) present(0.95f, "Arazi ve gölgeler hazırlanıyor");
					return open;
				};
				auto openScene = [&]() {
#if defined(_WIN32)
					openSceneAt(OpenSceneFileDialog(window.GetHandle()));
#endif
				};
				// 3B model içe aktarma (OBJ, glTF/GLB): mesh önbelleğe eklenir, yeni nesne kameranın baktığı noktaya konur.
				// Sınır küresi 5 cm'den küçük veya 50 m'den büyük modeller 1 m yarıçapa ölçeklenir (yalnız Transform ölçeği;
				// geometri değişmez, ölçek Özellikler'de görülür ve değiştirilebilir).
				auto importModelFile = [&](const std::string& path) {
					if (path.empty()) return;
					std::string meshName, error;
					// Sahnenin kullandığı her dosya projede durur: dışarıdaki model Assets/Models altına kopyalanır.
					std::vector<std::string> missing;
					const std::string inProject = ProjectAssets::AdoptModel(path, Paths::ContentRoot(), &missing, &error);
					if (inProject.empty()) { sceneMessage = "Model projeye alınamadı: " + error; return; }
					if (!models.Load(inProject, primitives, &meshName, &error)) { sceneMessage = "Model açılamadı: " + error; return; }
					if (demoScene != DemoScene::Editor) setScene(DemoScene::Editor);
					applyPlayAction(PlayAction::Stop);
					const Nebula::EntityId id = CreateMeshEntity(editorScene, meshName, false);
					Nebula::Entity* e = editorScene.Find(id);
					if (!e) return;
					e->name = ModelLibrary::DisplayName(meshName);
					const int index = primitives.Find(meshName);
					const float radius = index >= 0 ? primitives.Get(static_cast<size_t>(index), false, fx.creaseAngle).bounds.radius : 1.0f;
					const float scale = (radius > 50.0f || radius < 0.05f) ? 1.0f / std::max(radius, 1e-6f) : 1.0f;
					e->transform.scale = { scale, scale, scale };
					e->transform.position = camera.target;
					selection.entity = id;
					focusEntity(id);
					const ModelRecord* record = models.Find(meshName);
					char text[320];
					std::snprintf(text, sizeof(text), "Model içe aktarıldı: %s (%zu üçgen%s)", e->name.c_str(), record ? record->info.triangles : size_t(0),
						scale != 1.0f ? ", görünür boyuta ölçeklendi" : "");
					sceneMessage = text;
					if (!missing.empty()) sceneMessage += " — eksik yan dosya: " + missing.front() + (missing.size() > 1 ? " (+" + std::to_string(missing.size() - 1) + ")" : "");
				};
				auto importModel = [&]() {
#if defined(_WIN32)
					importModelFile(OpenModelFileDialog(window.GetHandle()));
#endif
				};
				// Betik sınıfının tanımını Scripts/*.cpp içinde bulup Kod penceresinde o satırda açar.
				auto openScriptClass = [&](const std::string& className) {
					windows.code = true;
					scriptPanel.requestFocus = true;
					for (const std::string& file : Nebula::ScriptCompiler::ListSources(scriptPanel.ScriptsDir()))
					{
						std::ifstream in(std::filesystem::u8path(file));
						std::string line;
						int number = 0;
						while (std::getline(in, line))
						{
							++number;
							const size_t at = line.find("class " + className);
							if (at == std::string::npos) continue;
							const size_t end = at + 6 + className.size();
							if (end < line.size() && (std::isalnum(static_cast<unsigned char>(line[end])) || line[end] == '_')) continue;
							scriptPanel.OpenFile(file, number);
							return;
						}
					}
				};
				// Gezgin'den bırakılan dosya: model → içe aktar, .nscene → aç, .cpp/.h → betik klasörüne kopyala ve aç.
				auto handleDroppedFile = [&](const std::string& path) {
					namespace fs = std::filesystem;
					const std::string ext = ToLower(fs::u8path(path).extension().u8string());
					if (Nebula::ModelImporter::IsSupported(path)) { importModelFile(path); return; }
					if (ext == ".nscene") { openSceneAt(path); return; }
					if (ext == ".cpp" || ext == ".h" || ext == ".hpp")
					{
						std::error_code ec;
						fs::path target = fs::u8path(path);
						const fs::path dir = fs::absolute(fs::u8path(scriptPanel.ScriptsDir()), ec);
						fs::create_directories(dir, ec);
						if (!fs::equivalent(target.parent_path(), dir, ec))
						{
							const fs::path copy = dir / target.filename();
							if (fs::exists(copy, ec)) sceneMessage = "Betik klasöründe aynı adda dosya var, o açıldı: " + copy.filename().u8string();
							else if (fs::copy_file(target, copy, ec)) sceneMessage = "Betik klasörüne kopyalandı: " + copy.filename().u8string();
							else { sceneMessage = "Kopyalanamadı: " + ec.message(); return; }
							target = copy;
						}
						scriptPanel.Refresh();
						scriptPanel.OpenFile(target.u8string(), 1);
						windows.code = true;
						return;
					}
					sceneMessage = "Desteklenmeyen dosya: " + fs::u8path(path).filename().u8string() + " (model: OBJ/glTF/GLB, sahne: .nscene, betik: .cpp/.h)";
				};
				auto duplicateSelection = [&]() {
					if (editorScene.Find(selection.entity)) selection.entity = editorScene.Duplicate(selection.entity);
				};
				auto destroySelection = [&]() {
					if (editorScene.Destroy(selection.entity)) selection.entity = Nebula::InvalidEntity;
				};
				// Geri al / yinele: oynatırken kapalı (Durdur sahneyi zaten Oynat anına döndürür).
				auto applyHistory = [&](bool forward) {
					if (playSnapshot || demoScene != DemoScene::Editor) return;
					history.Capture(editorScene); // henüz geçmişe girmemiş son düzenleme de geri alınabilsin
					if (forward ? history.Redo(editorScene) : history.Undo(editorScene))
					{
						physics.Reset();
						if (!editorScene.Find(selection.entity)) selection.entity = Nebula::InvalidEntity;
					}
				};
				// Oyun HUD'u: puan, süre, kontroller (Sahne penceresinin veya ekranın sol üstünde).
				auto drawGameHud = [&](ImDrawList* list, ImVec2 origin, ImVec2 size) {
					// Gök cismi işaretleri (▼) ve gök haritası (M), sahne görüntüsünün kamerasıyla.
					const FrameContext hudFrame = SceneView::MakeFrame(camera, size.x / std::max(size.y, 1.0f), 1.0f, 0.0f, nullptr, size.y);
					const ImVec4 hudBounds = DrawGameHud(list, origin, gameplay.State(), dpiScale,
						HasCelestialMarkers(editorScene) && !skyMap.open ? "Esc: düzenlemeye dön   F4: gök haritası" : "Esc: düzenlemeye dön", &scripts.Hud());
					// Savaş sahnesi: oyuncu programındaki gibi yörünge ve uçuş panelleri çizilmez, ekran savaş göstergelerine kalır.
					const Nebula::Entity* own = editorScene.Find(sceneRuntime.pilot.vehicle);
					const bool arcade = own && own->combat && own->combat->energyMax > 0.0;
					const bool inCabin = own && own->cabin && gameplay.State().cockpitView;
					const bool cabinAway = inCabin && !Nebula::CabinWalk::Piloting(*own);
					MarkerRange markerRange;
					markerRange.vehicle = sceneRuntime.pilot.vehicle;
					markerRange.altitudeBody = sceneRuntime.pilot.Orbit().valid ? sceneRuntime.pilot.Orbit().bodyEntity : Nebula::InvalidEntity;
					if (arcade)
					{
						markerRange.hide = own->id;
						markerRange.combat = true;
						markerRange.horizon = !inCabin;
						markerRange.insetTop = 124.0f * dpiScale;
						markerRange.insetBottom = 148.0f * dpiScale;
					}
					if (!arcade)
					{
						// Yörünge çizgileri ekran göstergesinde (UI/OrbitOverlay): uzak düzlem kesmez.
						Nebula::OrbitSelection::TargetQuery oq;
						oq.selected = Nebula::OrbitSelection::Selected(sceneRuntime.pilot.target, camera.followId);
						oq.explicitTarget = sceneRuntime.pilot.target;
						oq.own = sceneRuntime.pilot.vehicle;
						if (!skyMap.open)
							DrawOrbitOverlay(list, origin, size, editorScene, hudFrame, oq, sceneRuntime.physics.GetDiagnostics().time, dpiScale);
					}
					if (!cabinAway) DrawSceneMarkers(list, origin, size, editorScene, hudFrame, dpiScale, &hudBounds, -1.0f, &markerRange);
					separationCallouts.Update(editorScene, ImGui::GetIO().DeltaTime, sceneRuntime.physics.GetDiagnostics().time);
					if (!skyMap.open) separationCallouts.Draw(list, origin, size, editorScene, hudFrame, dpiScale, fonts.light);
					DrawSkyMap(list, origin, size, editorScene, skyMap, dpiScale);
					DrawTimeWarpHud(list, origin, size, sceneRuntime.timeWarp, dpiScale, ManeuverSummary(sceneRuntime.maneuver));
					if (!skyMap.open && !arcade)
						DrawPilotHud(list, origin, size, editorScene, hudFrame, sceneRuntime.pilot, sceneRuntime.physics.GetDiagnostics().time, dpiScale,
							hudBounds.z >= hudBounds.x ? hudBounds.w + 8.0f * dpiScale : 0.0f);
					if (!skyMap.open && Nebula::CombatSystem::HasCombat(editorScene))
					{
						CombatHudInput ch;
						ch.scene = &editorScene; ch.frame = &hudFrame; ch.combat = &sceneRuntime.combat; ch.encounter = &sceneRuntime.encounter; ch.feedback = &sceneRuntime.feedback;
						ch.player = sceneRuntime.pilot.vehicle; ch.target = sceneRuntime.pilot.target;
						ch.time = sceneRuntime.physics.GetDiagnostics().time; ch.dt = ImGui::GetIO().DeltaTime; ch.dpi = dpiScale;
						ch.flightAssist = sceneRuntime.flightAssist;
						SetCabinHud(ch, sceneRuntime.gameplay.State().cockpitView);
						DrawCombatHud(list, origin, size, ch, combatHud);
						sceneRuntime.uiCommand = combatHud.ui;
						combatHud.ui = Nebula::VehicleCommand{};
					}
				};
				if (firstRun)
				{
					frameOpenedScene();
					// Betikler açılışta arka planda derlenir (Visual Studio yoksa Konsol'a açıklama yazılır).
					scriptPanel.Refresh();
					if (!Nebula::ScriptCompiler::ListSources(scriptPanel.ScriptsDir()).empty()) scriptPanel.Build();
					// --project ile açılan projenin ilk oynanabilir bölümü.
					if (arguments.size() <= 2) for (const GameLevel& level : projectPanel.Project().levels)
						if (level.Playable()) { openSceneAt((Paths::ContentRoot() / std::filesystem::u8path(level.scene)).u8string()); break; }
					if (arguments.size() > 2 && ToLower(arguments[2]) == "galaxy") setScene(DemoScene::Galaxy);
					if (arguments.size() > 2 && ToLower(arguments[2]) == "physical") setScene(DemoScene::PhysicalGalaxy);
					if (arguments.size() > 2 && ToLower(arguments[2]) == "waves") setScene(DemoScene::GravitationalWaves);
					if (arguments.size() > 2 && ToLower(arguments[2]) == "localgroup") setScene(DemoScene::LocalGroup);
					if (arguments.size() > 2 && ToLower(arguments[2]) == "blackhole") setScene(DemoScene::BlackHole);
				}
				else
				{
					// Backend geçişi: sahneyi kamerayı değiştirmeden yeni API'de yeniden kur.
					const OrbitCamera keepCamera = camera;
					if (demoScene != DemoScene::Editor) setScene(demoScene);
					if (IsGalaxyScene(demoScene) && !computeAvailable) demoScene = DemoScene::Editor;
					camera = keepCamera;
				}
				firstRun = false;
				float blackHoleInfoTimer = 0.0f;
				bool resetLayout = false;
				bool showAbout = false;

				// ---- Komutlar: menüler, komut paleti (Ctrl+Shift+P) ve Kısayollar penceresi bu kayıttan beslenir ----
				CommandRegistry commands;
				std::function<std::string(const std::string&)> openProjectCommand;   // proje yöneticisi penceresi kullanır
				{
					const auto editing = [&]() { return demoScene == DemoScene::Editor; };
					const auto hasSelection = [&]() { return demoScene == DemoScene::Editor && editorScene.Find(selection.entity) != nullptr; };
					const auto add = [&](const char* id, const char* category, const char* label, const char* icon, const char* shortcut,
						std::function<void()> run, std::function<bool()> enabled = {}, std::function<bool()> checked = {}, const char* help = "") {
						commands.Add({ id, category, label, icon, shortcut, std::move(run), std::move(enabled), std::move(checked), help });
					};
					const std::string sdkHeader = [] {
						const std::string dir = Nebula::ScriptCompiler::FindSdkInclude();
						return dir.empty() ? std::string() : (std::filesystem::u8path(dir) / "NebulaScript.h").u8string();
					}();

					add("file.new", "Dosya", "Yeni sahne", Icon::New, "Ctrl+N", [&] { newScene(); });
					add("file.open", "Dosya", "Sahne aç...", Icon::Open, "Ctrl+O", [&] { openScene(); });
					add("file.save", "Dosya", "Sahneyi kaydet", Icon::Save, "Ctrl+S", [&] { saveScene(); });
					add("file.saveAs", "Dosya", "Farklı kaydet...", Icon::SaveAs, "Ctrl+Shift+S", [&] { saveSceneAs(); });
					add("file.import", "Dosya", "3D model içe aktar...", Icon::Import, "Ctrl+I", [&] { importModel(); }, {}, {},
						"Wavefront OBJ ve glTF 2.0 (.gltf, .glb). Dosyayı pencereye sürükleyip bırakmak da içe aktarır.");
					add("file.reloadModels", "Dosya", "Modelleri dosyadan yeniden yükle", Icon::Refresh, "", [&] { models.ReloadAll(primitives); },
						[&] { return !models.Records().empty(); }, {}, "Model dosyaları başka bir programda değiştirildiyse.");
#if defined(_WIN32)
					add("file.exit", "Dosya", "Çıkış", Icon::Exit, "Alt+F4", [&] { PostMessageW(window.GetHandle(), WM_CLOSE, 0, 0); });
#endif
					add("edit.undo", "Düzen", "Geri al", Icon::Undo, "Ctrl+Z", [&] { applyHistory(false); },
						[&] { return editing() && !playSnapshot && history.CanUndo(); });
					add("edit.redo", "Düzen", "Yinele", Icon::Redo, "Ctrl+Y", [&] { applyHistory(true); },
						[&] { return editing() && !playSnapshot && history.CanRedo(); });
					add("edit.duplicate", "Düzen", "Çoğalt", Icon::Copy, "Ctrl+D", [&] { duplicateSelection(); }, hasSelection);
					add("edit.delete", "Düzen", "Sil", Icon::Delete, "Delete", [&] { destroySelection(); }, hasSelection);
					add("edit.focus", "Düzen", "Seçili nesneye odaklan", Icon::Focus, "F", [&] {
						if (editorScene.Find(selection.entity)) focusEntity(selection.entity);
						else frameEditorScene();
					}, editing);
					add("edit.palette", "Düzen", "Komut paleti", Icon::Search, "Ctrl+Shift+P", [&] { uiVisible = true; commands.OpenPalette(); });

					add("scene.editor", "Sahne", "Düzenleyici sahnesi", Icon::World, "", [&] { setScene(DemoScene::Editor); }, {},
						[&] { return demoScene == DemoScene::Editor; });
					add("scene.galaxy", "Örnekler", "Galaksi çarpışması", Icon::World, "F2", [&] { setScene(DemoScene::Galaxy); },
						[&] { return computeAvailable; }, [&] { return demoScene == DemoScene::Galaxy; });
					add("scene.blackhole", "Örnekler", "Kara delik (Kerr)", Icon::World, "F3", [&] { setScene(DemoScene::BlackHole); }, {},
						[&] { return demoScene == DemoScene::BlackHole; });
					add("scene.physical", "Örnekler", "Galaksi — fiziksel birimler", Icon::World, "F5", [&] { setScene(DemoScene::PhysicalGalaxy); },
						[&] { return computeAvailable; }, [&] { return demoScene == DemoScene::PhysicalGalaxy; });
					add("scene.waves", "Örnekler", "Kütleçekim dalgası", Icon::World, "F6", [&] { setScene(DemoScene::GravitationalWaves); },
						[&] { return computeAvailable; }, [&] { return demoScene == DemoScene::GravitationalWaves; });
					add("scene.localgroup", "Örnekler", "Yerel Küme", Icon::World, "F7", [&] { setScene(DemoScene::LocalGroup); },
						[&] { return computeAvailable; }, [&] { return demoScene == DemoScene::LocalGroup; });
					add("object.empty", "Nesne", "Boş nesne oluştur", Icon::Add, "", [&] { selection.entity = editorScene.CreateEntity("Boş nesne").id; }, editing);
					add("object.ground", "Nesne", "Zemin oluştur", Icon::Add, "", [&] { selection.entity = CreateGroundEntity(editorScene, -1.0f); }, editing);
					add("object.player", "Nesne", "Oyuncu topu oluştur", Icon::Game, "", [&] { selection.entity = CreatePlayerEntity(editorScene, { 0.0f, 0.5f, 0.0f }); }, editing);
					add("object.pickup", "Nesne", "Toplanabilir oluştur", Icon::Game, "", [&] { selection.entity = CreatePickupEntity(editorScene, { 0.0f, 0.5f, 0.0f }); }, editing);
					add("object.script", "Nesne", "Seçili nesneye betik ekle", Icon::Code, "", [&] {
						if (Nebula::Entity* e = editorScene.Find(selection.entity))
						{
							if (!e->script) e->script = Nebula::ScriptComponent{ scripts.Classes().empty() ? std::string() : scripts.Classes().front(), true };
							windows.inspector = true;
						}
					}, hasSelection);

					add("play.toggle", "Oyun", "Oynat / Duraklat", Icon::Play, "Boşluk", [&] { applyPlayAction(physicsPlaying ? PlayAction::Pause : PlayAction::Play); }, editing,
						[&] { return physicsPlaying; }, "Oynat: sahne saklanır; fizik, oyun mantığı ve betikler çalışır.");
					add("play.step", "Oyun", "Tek fizik adımı", Icon::Step, "", [&] { applyPlayAction(PlayAction::StepOnce); },
						[&] { return editing() && !physicsPlaying; });
					add("play.stop", "Oyun", "Durdur (düzenlemeye dön)", Icon::Stop, "Esc", [&] { applyPlayAction(PlayAction::Stop); },
						[&] { return editing() && playSnapshot.has_value(); }, {}, "Sahne Oynat anındaki haline döner. Esc yalnız oyun kontrolleri etkinken.");
					add("mode.physics", "Oyun", "Fizik modu (kesin yöntemler)", Icon::World, "", [&] { editorScene.environment.mode = Nebula::SimulationMode::Physics; },
						editing, [&] { return editorScene.environment.mode == Nebula::SimulationMode::Physics; });
					add("mode.game", "Oyun", "Oyun modu (yaklaşık yöntemler)", Icon::Game, "", [&] { editorScene.environment.mode = Nebula::SimulationMode::Game; },
						editing, [&] { return editorScene.environment.mode == Nebula::SimulationMode::Game; });

					// ---- Proje: oyuncu programında deneme ve dışa aktarma ----
					const auto testScene = [&]() {
						// Açık sahne (kaydedilmemiş değişikliklerle) geçici dosyaya yazılır, oyuncu programı menüsüz açar.
						std::error_code ec;
						std::filesystem::create_directories(".build", ec);
						const std::string tempScene = ".build/test_scene.nscene";
						std::string error;
						if (!Nebula::SceneSerializer::Save(editorScene, tempScene, &error)) { sceneMessage = "Test sahnesi yazılamadı: " + error; return; }
						std::vector<std::string> args = { "--content", Paths::ContentRoot().u8string(), "--scene", tempScene };
						if (scripts.IsLoaded()) { args.push_back("--scripts"); args.push_back(scripts.ModulePath()); }
						if (scripts.DeveloperMode()) args.push_back("--developer");
						if (!GameExporter::LaunchPlayer(args, &error)) sceneMessage = error;
						else sceneMessage = "Oyuncu programında açıldı: " + editorScene.name;
					};
					const auto playProject = [&]() {
						if (projectPanel.Dirty()) projectPanel.Save();
						std::vector<std::string> args = { "--content", Paths::ContentRoot().u8string() };
						if (scripts.IsLoaded()) { args.push_back("--scripts"); args.push_back(scripts.ModulePath()); }
						if (scripts.DeveloperMode()) args.push_back("--developer");
						std::string error;
						if (!GameExporter::LaunchPlayer(args, &error)) sceneMessage = error;
					};
					// Proje değişimi: düzenleyici yeni klasörle yeniden başlar. Kaydedilmemiş iş varsa bu pencere açık kalır.
					const auto openProject = [&](const std::string& root) -> std::string {
						std::error_code ec;
						if (!std::filesystem::exists(std::filesystem::u8path(root) / GameProject::FileName, ec)) return "Klasörde game.json yok: " + root;
						GameProject probe;
						std::string error;
						if (!probe.Load((std::filesystem::u8path(root) / GameProject::FileName).u8string(), &error)) return error;
						if (!GameExporter::LaunchEditor({ "--project", root }, &error)) return error;
						if (history.IsDirty() || scriptPanel.HasUnsaved() || projectPanel.Dirty())
							return "Proje yeni pencerede açıldı. Bu pencerede kaydedilmemiş değişiklik var, açık bırakıldı.";
#if defined(_WIN32)
						PostMessageW(window.GetHandle(), WM_CLOSE, 0, 0);
#endif
						return {};
					};
					openProjectCommand = openProject;
					add("project.manager", "Proje", "Proje yöneticisi...", Icon::Folder, "", [&] { uiVisible = true; windows.projectManager = !windows.projectManager; }, {},
						[&] { return windows.projectManager; }, "Yeni proje oluşturur, proje açar, son projeleri listeler.");
					add("project.visualStudio", "Proje", "Visual Studio'da aç", Icon::Code, "", [&] {
						if (projectPanel.Dirty()) projectPanel.Save();
						const ProjectResult r = ProjectGenerator::AddVisualStudioFiles(Paths::ContentRoot());
						if (!r.success) { sceneMessage = r.error; return; }
						sceneMessage = "Açılıyor: " + r.solution.u8string();
						OpenInShell(r.solution.u8string());
					}, [&] { return projectPanel.HasProject(); }, {}, "Projede .sln yoksa Visual Studio dosyalarını ekler, sonra çözümü açar.");
					add("project.exportVs", "Proje", "VS projesi olarak ver...", Icon::Build, "", [&] {
						if (projectPanel.Dirty()) projectPanel.Save();
						const std::string dir = PickFolderDialog(window.GetHandle(), "VS projesinin yazılacağı klasör", "");
						if (dir.empty()) return;
						const ProjectResult r = ProjectGenerator::ExportVisualStudio(Paths::ContentRoot(), std::filesystem::u8path(dir));
						sceneMessage = r.success ? "Verildi: " + r.root.u8string() : r.error;
						if (r.success) OpenInShell(r.root.u8string());
					}, [&] { return projectPanel.HasProject(); }, {}, "Proje + gömülü SDK: alan kişiye yalnız Visual Studio gerekir.");
					add("game.developer", "Oyun", "Geliştirici modu", Icon::Code, "", [&] { scripts.SetDeveloperMode(!scripts.DeveloperMode()); }, {},
						[&] { return scripts.DeveloperMode(); }, "Betiklere bildirilir: ör. Ay Görevi'nde sonsuz yakıt ve oyun alanı sınırı yok.");
					add("game.test", "Oyun", "Oyunu test et", Icon::Game, "Ctrl+F5", testScene, [&] { return editing() && !playSnapshot.has_value(); }, {},
						"Açık sahneyi ayrı pencerede, dışa aktarılmış oyundaki gibi (oyuncu programı) çalıştırır.");
					add("game.playProject", "Oyun", "Projeyi oyna (başlangıç menüsüyle)", Icon::Play, "", playProject,
						[&] { return !projectPanel.Project().levels.empty(); }, {}, "game.json'daki bölümlerle, başlangıç menüsünden başlar.");
					add("game.export", "Oyun", "Oyunu dışa aktar...", Icon::Build, "Ctrl+Shift+E", [&] {
						if (projectPanel.Project().levels.empty()) { windows.project = true; sceneMessage = "Dışa aktarmak için Proje ayarları > Bölümler'den sahne ekleyin."; return; }
						windows.project = true;
						projectPanel.StartExport(window.GetHandle());
					}, [&] { return !projectPanel.Exporting(); }, {}, "Bağımsız çalışan oyun klasörü üretir (exe + içerik + çalışma zamanı).");
					add("window.project", "Pencere", "Proje ayarları", Icon::Settings, "", [&] { windows.project = !windows.project; }, {},
						[&] { return windows.project; });

					add("code.build", "Kod", "Betikleri derle", Icon::Build, "Ctrl+B", [&] { scriptPanel.Build(); }, [&] { return !scriptPanel.Busy(); }, {},
						"Scripts/*.cpp, MSVC ile DLL'e derlenir. Oynarken derlenirse betikler yeni kodla yeniden başlar.");
					add("code.window", "Kod", "Kod penceresi", Icon::Code, "Ctrl+K", [&] { uiVisible = true; windows.code = true; scriptPanel.requestFocus = true; }, {},
						[&] { return windows.code; });
					add("code.console", "Kod", "Konsol", Icon::Console, "", [&] { windows.console = !windows.console; }, {}, [&] { return windows.console; });
					add("code.new", "Kod", "Yeni betik...", Icon::Add, "", [&] { uiVisible = true; windows.code = true; scriptPanel.RequestNewScriptDialog(); });
					add("code.saveAll", "Kod", "Tüm betikleri kaydet", Icon::Save, "", [&] { scriptPanel.SaveAll(); }, [&] { return scriptPanel.HasUnsaved(); });
					add("code.folder", "Kod", "Betik klasörünü aç", Icon::Folder, "", [&] { scriptPanel.OpenFolder(); });
					add("code.sdk", "Kod", "Betik API başvurusu (NebulaScript.h)", Icon::Help, "", [&, sdkHeader] {
						windows.code = true;
						scriptPanel.OpenFile(sdkHeader, 1);
					}, [sdkHeader] { return !sdkHeader.empty(); });

					add("view.grid", "Görünüm", "Izgara", Icon::Layout, "G", [&] { editorScene.environment.showGrid = !editorScene.environment.showGrid; }, {},
						[&] { return editorScene.environment.showGrid; });
					add("view.triangles", "Görünüm", "Tüm üçgen kenarları", Icon::Eye, "T", [&] { fx.featureEdges = !fx.featureEdges; }, {},
						[&] { return !fx.featureEdges; });
					add("view.mode", "Görünüm", "Görünüm modunu değiştir", Icon::Eye, "V", [&] {
						fx.renderMode = static_cast<RenderMode>((static_cast<int>(fx.renderMode) + 1) % static_cast<int>(RenderMode::Count));
					});
					add("view.ortho", "Görünüm", "Ortografik kamera", Icon::Camera, "P", [&] { camera.orthographic = !camera.orthographic; }, {},
						[&] { return camera.orthographic; });
					add("view.bloom", "Görünüm", "Bloom", Icon::Color, "B", [&] { postSettings.bloomEnabled = !postSettings.bloomEnabled; }, {},
						[&] { return postSettings.bloomEnabled; });
					add("view.frame", "Görünüm", "Tüm sahneyi sığdır", Icon::Focus, "", [&] { frameEditorScene(); }, editing);
					add("view.resetEffects", "Görünüm", "Efektleri sıfırla", Icon::Refresh, "Backspace", [&] { resetEffects(); });
					add("view.ui", "Görünüm", "Arayüzü gizle / göster", Icon::Eye, "Tab", [&] { uiVisible = !uiVisible; });

					add("window.hierarchy", "Pencere", "Hiyerarşi", Icon::List, "", [&] { windows.hierarchy = !windows.hierarchy; }, {}, [&] { return windows.hierarchy; });
					add("window.objects", "Pencere", "Nesne tarayıcı", Icon::Model, "", [&] { windows.objectBrowser = !windows.objectBrowser; }, {},
						[&] { return windows.objectBrowser; });
					add("window.inspector", "Pencere", "Özellikler", Icon::Settings, "", [&] { windows.inspector = !windows.inspector; }, {}, [&] { return windows.inspector; });
					add("window.sceneSettings", "Pencere", "Sahne ayarları", Icon::World, "", [&] { windows.sceneSettings = !windows.sceneSettings; }, {},
						[&] { return windows.sceneSettings; });
					add("window.simulation", "Pencere", "Simülasyon", Icon::Play, "", [&] { windows.simulation = !windows.simulation; }, {}, [&] { return windows.simulation; });
					add("window.effects", "Pencere", "Efekt ayarları", Icon::Color, "F8", [&] { windows.effects = !windows.effects; }, {}, [&] { return windows.effects; });
					add("window.graphics", "Pencere", "Grafik ayarları", Icon::Settings, "F4", [&] { windows.graphics = !windows.graphics; }, {}, [&] { return windows.graphics; });
					add("window.stats", "Pencere", "İstatistik", Icon::Stats, "", [&] { windows.stats = !windows.stats; }, {}, [&] { return windows.stats; });
					add("window.resetLayout", "Pencere", "Yerleşimi sıfırla", Icon::Layout, "", [&] { resetLayout = true; });

					add("help.shortcuts", "Yardım", "Kısayollar", Icon::Keyboard, "", [&] { windows.shortcuts = !windows.shortcuts; }, {}, [&] { return windows.shortcuts; });
					add("help.about", "Yardım", "Hakkında", Icon::Info, "", [&] { showAbout = true; });
				}

				const std::string backendName = GetBackendDisplayName(requestedBackend);
				std::cout << "[Renderer] Backend: " << backendName << "\n";

				auto lastFrame = std::chrono::steady_clock::now();
				const auto startTime = lastFrame;
				float titleTimer = 0.0f;

				while (true)
				{
					// Etkin galaksi sahnesinin simülasyonu ve ayarları (iki galaksi sahnesi ayrı durum tutar).
					Nebula::NBodySimulation& galaxy = galaxies[galaxyIndex()];
					Nebula::GalaxyCollisionSetup& galaxySetup = galaxyStates[galaxyIndex()].setup;
					Nebula::NBodyStepSettings& galaxyStep = galaxyStates[galaxyIndex()].step;
					Nebula::NBodyRenderSettings& galaxyRender = galaxyStates[galaxyIndex()].render;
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
							viewportWidth = g_windowEvents.pendingWidth;
							viewportHeight = g_windowEvents.pendingHeight;
							renderer.Resize(viewportWidth, viewportHeight);
							post.Resize(sceneWidth, sceneHeight, sceneSampleCount());
						}
					}
#endif
					if (!queuedScene.empty())
					{
						if (!loadQueuedScene()) break;
						lastFrame = std::chrono::steady_clock::now();
						continue;   // yükleme sırasında boyut değiştiyse önce o işlenir
					}
					const auto now = std::chrono::steady_clock::now();
					const float dt = std::min(std::chrono::duration<float>(now - lastFrame).count(), 0.1f);
					lastFrame = now;
					const float time = std::chrono::duration<float>(now - startTime).count();
					stats.Push(dt);

					ui.BeginFrame();
					ImGuizmo::BeginFrame();
					ImGuiIO& io = ImGui::GetIO();

					// Her yerde geçerli kısayollar (kod yazarken de): komut paleti, derle, model içe aktar, Kod penceresi.
					// Oyun oynatılırken kapalı: Ctrl ters itici, Shift ileri itki (Engine/Control/KeyLayout).
					const bool playingGame = demoScene == DemoScene::Editor && physicsPlaying && Nebula::GameplaySystem::HasGameplay(editorScene);
					if (!playingGame)
					{
					if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_P, ImGuiInputFlags_RouteGlobal)) commands.Run("edit.palette");
					if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_B, ImGuiInputFlags_RouteGlobal)) commands.Run("code.build");
					if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_I, ImGuiInputFlags_RouteGlobal)) commands.Run("file.import");
					if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_K, ImGuiInputFlags_RouteGlobal)) commands.Run("code.window");
					if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_F5, ImGuiInputFlags_RouteGlobal)) commands.Run("game.test");
					if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_E, ImGuiInputFlags_RouteGlobal)) commands.Run("game.export");
					}
					if (ImGui::IsKeyPressed(ImGuiKey_F1, false)) keyHelp = !keyHelp;
					if (projectPanel.Update()) sceneMessage = projectPanel.Message();
					// Derleme bitti: başarılıysa DLL yüklendi (sıcak yükleme); hata varsa Kod penceresi açılır.
					if (scriptPanel.Update(scripts, editorScene) && !scriptPanel.LastResult().success)
					{
						windows.code = true;
						windows.console = true;
					}
					if (demoScene == DemoScene::Editor) models.Resolve(editorScene, primitives); // sahne dosyasındaki modeller
					if (demoScene == DemoScene::Editor && !playSnapshot) Nebula::Appendages::Update(editorScene, 0.0, 0.0); // düzenlemede taşınan araca bağlı parçalar
#if defined(_WIN32)
					if (!g_windowEvents.droppedFiles.empty())
					{
						const std::vector<std::string> dropped = std::move(g_windowEvents.droppedFiles);
						g_windowEvents.droppedFiles.clear();
						for (const std::string& path : dropped) handleDroppedFile(path);
					}
#endif

					// ---------------- Girdi ----------------
					Nebula::SceneEnvironment& environment = editorScene.environment;
					// Oyun kontrolleri: oynatılan sahnede Oyuncu/Toplanabilir varsa WASD, oklar, Boşluk ve Esc oyuna gider;
					// bu tuşların düzenleyici karşılıkları (gizmo, kaydırma, oynat/duraklat) o sürede devre dışıdır.
					const bool gameControls = demoScene == DemoScene::Editor && physicsPlaying && Nebula::GameplaySystem::HasGameplay(editorScene);
					// Oyun oynatılırken düzenleyici kısayolları kapalı: oyunun sabit tuş düzeni (Engine/Control/KeyLayout) F tuşlarını,
					// Ctrl'i (ters itici), Tab, Delete, P, G, T, V'yi kullanır.
					auto editorKey = [&](ImGuiKey key, bool repeat) { return !gameControls && ImGui::IsKeyPressed(key, repeat); };
					Nebula::GameInput gameInput;
					// Betik girdisi: Windows sanal tuş kodlarıyla (NebulaScript.h Key::), pencere öndeyken ve metin kutusu odakta değilken.
					Nebula::ScriptInputState scriptInput;
#if defined(_WIN32)
					keyboard.Poll(scriptInput, !ui.WantsKeyboard() && GetForegroundWindow() == window.GetHandle());
#endif
					if (gameControls && HasCelestialMarkers(editorScene)) UpdateSkyMap(skyMap, scriptInput);
					if (!ui.WantsKeyboard())
					{
						const float move = MoveSpeedUnitsPerSecond * dt;
						const float rot = RotationSpeedDegreesPerSecond * dt;
						if (demoScene == DemoScene::Editor)
						{
							// Hazel/Unity düzeni: Q seçim (gizmo yok), W taşı, E döndür, R ölçekle, L yerel/dünya ekseni.
							// Ok tuşları seçili nesneyi yatay düzlemde kaydırır (ince ayar).
							(void)rot;
							if (gameControls && !io.KeyCtrl)
							{
								gameInput = ReadPlayerInput(camera, &scriptInput); // kameraya göre hareket + zıplama (klavye, gamepad)
								if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) applyPlayAction(PlayAction::Stop);
							}
							if (!io.KeyCtrl && !ImGuizmo::IsUsing() && !gameControls)
							{
								if (editorKey(ImGuiKey_Q, false)) viewportUi.gizmoVisible = false;
								if (editorKey(ImGuiKey_W, false)) { viewportUi.gizmoVisible = true; viewportUi.operation = ImGuizmo::TRANSLATE; }
								if (editorKey(ImGuiKey_E, false)) { viewportUi.gizmoVisible = true; viewportUi.operation = ImGuizmo::ROTATE; }
								if (editorKey(ImGuiKey_R, false)) { viewportUi.gizmoVisible = true; viewportUi.operation = ImGuizmo::SCALE; }
								if (editorKey(ImGuiKey_L, false))
									viewportUi.space = viewportUi.space == ImGuizmo::LOCAL ? ImGuizmo::WORLD : ImGuizmo::LOCAL;
							}
							if (io.KeyCtrl && editorKey(ImGuiKey_N, false)) newScene();
							if (io.KeyCtrl && editorKey(ImGuiKey_O, false)) openScene();
							if (io.KeyCtrl && editorKey(ImGuiKey_S, false) && !scriptPanel.WindowFocused()) { if (io.KeyShift) saveSceneAs(); else saveScene(); }
							if (io.KeyCtrl && editorKey(ImGuiKey_Z, false)) applyHistory(io.KeyShift);
							if (io.KeyCtrl && editorKey(ImGuiKey_Y, false)) applyHistory(true);
							Nebula::Entity* sel = (io.KeyCtrl || gameControls) ? nullptr : editorScene.Find(selection.entity);
							if (sel)
							{
								Nebula::TransformComponent& t = sel->transform;
								if (ImGui::IsKeyDown(ImGuiKey_UpArrow)) t.position.z -= move;
								if (ImGui::IsKeyDown(ImGuiKey_DownArrow)) t.position.z += move;
								if (ImGui::IsKeyDown(ImGuiKey_LeftArrow)) t.position.x -= move;
								if (ImGui::IsKeyDown(ImGuiKey_RightArrow)) t.position.x += move;

								const bool next = editorKey(ImGuiKey_M, false) || editorKey(ImGuiKey_PageDown, false);
								const bool previous = editorKey(ImGuiKey_N, false) || editorKey(ImGuiKey_PageUp, false);
								if ((next || previous) && sel->meshRenderer && primitives.Count() > 0)
								{
									const int count = static_cast<int>(primitives.Count());
									const int current = std::max(primitives.Find(sel->meshRenderer->mesh), 0);
									sel->meshRenderer->mesh = primitives.Name(static_cast<size_t>((current + (next ? 1 : count - 1)) % count));
									focusEntity(sel->id);
								}
							}
							if (editorKey(ImGuiKey_V, false))
							{
								fx.renderMode = static_cast<RenderMode>((static_cast<int>(fx.renderMode) + 1) % static_cast<int>(RenderMode::Count));
							}
							// F: seçili nesneye odaklan (Unity "Frame Selected"); seçim yoksa tüm sahne.
							if (editorKey(ImGuiKey_F, false))
							{
								if (editorScene.Find(selection.entity)) focusEntity(selection.entity);
								else frameEditorScene();
							}
							if (!gameControls && editorKey(ImGuiKey_Space, false)) applyPlayAction(physicsPlaying ? PlayAction::Pause : PlayAction::Play);
							if (editorKey(ImGuiKey_G, false)) environment.showGrid = !environment.showGrid;
							if (editorKey(ImGuiKey_T, false)) fx.featureEdges = !fx.featureEdges;
							if (editorKey(ImGuiKey_Delete, false)) destroySelection();
							if (ImGui::IsKeyDown(ImGuiKey_LeftCtrl) && editorKey(ImGuiKey_D, false)) duplicateSelection();
						}
						else if (demoScene == DemoScene::BlackHole)
						{
							if (editorKey(ImGuiKey_R, false)) frameBlackHole();
						}
						else if (demoScene == DemoScene::GravitationalWaves)
						{
							if (editorKey(ImGuiKey_Space, false)) gravitationalWaveStep.paused = !gravitationalWaveStep.paused;
							if (editorKey(ImGuiKey_Enter, false) || editorKey(ImGuiKey_KeypadEnter, false))
								gravitationalWaves.Reset(gravitationalWaveSetup);
							if (editorKey(ImGuiKey_R, false)) frameGravitationalWaves();
						}
						else
						{
							if (editorKey(ImGuiKey_Space, false)) galaxyStep.paused = !galaxyStep.paused;
							if (editorKey(ImGuiKey_Enter, false) || editorKey(ImGuiKey_KeypadEnter, false)) restartGalaxy();
							if (editorKey(ImGuiKey_R, false)) frameGalaxy();
							if (editorKey(ImGuiKey_G, false)) environment.showGrid = !environment.showGrid;
						}
						if (editorKey(ImGuiKey_F2, false))
							setScene(demoScene == DemoScene::Galaxy ? DemoScene::Editor : DemoScene::Galaxy);
						if (editorKey(ImGuiKey_F7, false))
							setScene(demoScene == DemoScene::LocalGroup ? DemoScene::Editor : DemoScene::LocalGroup);
						if (editorKey(ImGuiKey_F6, false))
							setScene(demoScene == DemoScene::GravitationalWaves ? DemoScene::Editor : DemoScene::GravitationalWaves);
						if (editorKey(ImGuiKey_F5, false) && !ImGui::GetIO().KeyCtrl) // Ctrl+F5: Oyunu test et
							setScene(demoScene == DemoScene::PhysicalGalaxy ? DemoScene::Editor : DemoScene::PhysicalGalaxy);
						if (editorKey(ImGuiKey_F3, false))
							setScene(demoScene == DemoScene::BlackHole ? DemoScene::Editor : DemoScene::BlackHole);
						if (editorKey(ImGuiKey_F4, false)) windows.graphics = !windows.graphics;
						if (editorKey(ImGuiKey_F8, false)) windows.effects = !windows.effects;
						if (editorKey(ImGuiKey_Backspace, false)) resetEffects();
						if (editorKey(ImGuiKey_P, false)) camera.orthographic = !camera.orthographic;
						if (editorKey(ImGuiKey_Tab, false)) uiVisible = !uiVisible;
						if (ImGui::IsKeyDown(ImGuiKey_LeftCtrl) && editorKey(ImGuiKey_Keypad1, false))
						{
							settings.antialiasing = !settings.antialiasing;
							renderer.SetAntiAliasingEnabled(settings.antialiasing);
							post.Resize(sceneWidth, sceneHeight, sceneSampleCount());
							SaveSettings(settingsPath, settings);
						}
						if (editorKey(ImGuiKey_B, false)) postSettings.bloomEnabled = !postSettings.bloomEnabled;
					}

					// Arayüz açıkken sahne "Sahne" penceresinde gösterilir: kamera yalnızca fare sahne görüntüsünün
					// üzerindeyken (veya sürükleme orada başladıysa) yönetilir; gizmo kullanılırken kamera dönmez.
					bool sceneMouse = !ui.WantsMouse();
					if (uiVisible)
					{
						const bool anyDown = ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
							ImGui::IsMouseDown(ImGuiMouseButton_Middle);
						const bool anyClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right) ||
							ImGui::IsMouseClicked(ImGuiMouseButton_Middle);
						if (!anyDown) viewportUi.cameraDrag = false;
						if (anyClicked && viewportUi.hovered && !viewportUi.gizmoBusy) viewportUi.cameraDrag = true;
						sceneMouse = viewportUi.cameraDrag || (viewportUi.hovered && !anyDown && !viewportUi.gizmoBusy);
					}
					if (sceneMouse)
					{
						const ImVec2 delta = io.MouseDelta;
						if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
						{
							// Oynatılırken fareyle döndürmek serbest kameraya geçirir (betiğin takip kamerası bırakır).
							if (physicsPlaying && (delta.x != 0.0f || delta.y != 0.0f)) gameplay.SetCameraFree(true);
							camera.yawDeg -= delta.x * 0.35f;
							camera.pitchDeg = std::clamp(camera.pitchDeg + (camera.cabin ? -0.35f : 0.35f) * delta.y, -89.0f, 89.0f);
						}
						if (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle))
						{
							const Mat4 view = camera.View();
							const Vec3 right{ view.At(0, 0), view.At(0, 1), view.At(0, 2) };
							const Vec3 up{ view.At(1, 0), view.At(1, 1), view.At(1, 2) };
							const float k = camera.distance * 0.0016f / std::max(dpiScale, 0.5f);
							camera.target = camera.target - right * (delta.x * k) + up * (delta.y * k);
						}
						if (io.MouseWheel != 0.0f && !(skyMap.open && playSnapshot))   // gök haritası açıkken tekerlek haritaya
						{
							camera.distance = std::clamp(camera.distance * std::pow(0.88f, io.MouseWheel), OrbitCamera::MinDistance, OrbitCamera::MaxDistance);
						}
						if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && IsGalaxyScene(demoScene))
						{
							frameGalaxy();
						}
						else if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && demoScene == DemoScene::BlackHole)
						{
							frameBlackHole();
						}
						else if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && demoScene == DemoScene::GravitationalWaves)
						{
							frameGravitationalWaves();
						}
						else if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
						{
							if (editorScene.Find(selection.entity)) focusEntity(selection.entity);
							else frameEditorScene();
						}
					}

					// ---------------- Sahne güncellemesi ----------------
					if (demoScene == DemoScene::Editor)
					{
						// Fiziksel malzemeden türetilen özellikler (m = ρV, μ, e): ölçek veya malzeme değişince güncellenir.
						SceneRuntime::UpdateDerivedProperties(editorScene, meshVolume);
						if (physicsPlaying)
						{
							// Animasyon da yalnız oynatırken ilerler: düzenleme hali (ve geri al geçmişi) değişmez.
							sceneRuntime.CabinLook(editorScene, camera, scriptInput, dt);
							sceneRuntime.Update(editorScene, FrameInput{ gameInput, scriptInput }, dt, &scripts);
							SceneRuntime::FollowCamera(editorScene, camera, dt, &gameplay);
						}
						Nebula::UpdateTrails(editorScene);
					}
					if (demoScene == DemoScene::BlackHole)
					{
						// Kamera ZAMO gözlemcisidir; olay ufkunun ve foton yörüngelerinin dışında tutulur.
						camera.target = { 0, 0, 0 };
						camera.orthographic = false;
						camera.distance = std::clamp(camera.distance, 3.5f, 200.0f);
					}

					// GPU'dan panel verisi eşzamansız okunur: eşzamanlı okuma CPU'yu GPU'nun bitirmesini beklemeye zorlar,
					// boru hattı boşalır ve kare süresi sıçrar (düşük CPU/GPU kullanımında takılma).
					blackHoleInfoTimer += dt;
					if (demoScene == DemoScene::GravitationalWaves && gravitationalWaves.IsReady())
					{
						gravitationalWaves.PollProbe();
						if (blackHoleInfoTimer >= 0.25f) { gravitationalWaves.RequestProbe(); blackHoleInfoTimer = 0.0f; }
					}
					if (IsGalaxyScene(demoScene) && galaxy.IsReady())
					{
						galaxy.PollBlackHoleInfo();
						if (demoScene == DemoScene::LocalGroup) galaxy.PollGalaxyCenters();
						if (blackHoleInfoTimer >= 0.25f)
						{
							galaxy.RequestBlackHoleInfo();
							if (demoScene == DemoScene::LocalGroup) galaxy.RequestGalaxyCenters();
							blackHoleInfoTimer = 0.0f;
						}
					}

					// ---------------- Pencereler ----------------
					EditorContext editor{ editorScene, selection, primitives, fx, focusEntity };
					editor.scriptClasses = &scripts.Classes();
					editor.models = &models;
					editor.importModel = importModel;
					editor.openScriptClass = openScriptClass;
					editor.newScript = [&]() { commands.Run("code.new"); };
					editor.buildScripts = [&]() { commands.Run("code.build"); };
					editor.pickTextureFile = [&]() { return OpenImageFileDialog(window.GetHandle()); };
					editor.textureError = [&]() { return pbrScene.LastTextureError(); };
					editor.objects = &objectAssets;
					editor.physicalMaterials = &Nebula::PhysicalMaterialDatabase::BuiltIn();
					editor.meshVolume = meshVolume;
					editor.spawnOffset = { static_cast<float>(camera.target.x), 0.0f, static_cast<float>(camera.target.z) };
					const char* simulationName = demoScene == DemoScene::Editor ? nullptr : DemoSceneName(demoScene);

					// Simülasyon penceresi: etkin sahnenin fizik parametreleri ve durumu.
					auto drawSimulationWindow = [&]() {
						if (!ImGui::Begin("Simülasyon", &windows.simulation))
						{
							ImGui::End();
							return;
						}
						if (demoScene == DemoScene::Editor)
						{
							applyPlayAction(DrawPhysicsControls(editorScene, physics, physicsPlaying, playSnapshot.has_value()));
						}
						else if (demoScene == DemoScene::BlackHole)
						{
							if (ImGui::CollapsingHeader("Kara delik (Kerr ışın izleme)", ImGuiTreeNodeFlags_DefaultOpen))
							{
								const float r = camera.distance;
								ImGui::SliderFloat("Spin a = J/M", &blackHoleSettings.spin, -0.998f, 0.998f, "%.3f");
								HelpMarker("0: dönmeyen (Schwarzschild) kara delik. Pozitif: disk kara delikle aynı yönde döner; "
									"negatif: ters yönde (retrograd). |a| ≤ 0.998 (Thorne 1974 sınırı).");
								const float rH = Nebula::BlackHoleRenderer::HorizonRadius(blackHoleSettings.spin);
								const float rIsco = Nebula::BlackHoleRenderer::IscoRadius(blackHoleSettings.spin);
								ImGui::Text("Gözlemci r = %.2f M   ufuk r+ = %.3f M   ISCO = %.3f M", r, rH, rIsco);
								HelpMarker("Her piksel için ışık yolu Kerr metriğinde (Boyer-Lindquist) GPU'da RK4 ile integre edilir; "
									"korunan E, L ve Carter sabiti Q kullanılır (James ve ark. 2015, Ek A). Birimler: G = c = M = 1.\n"
									"Kamera sıfır açısal momentumlu gözlemcidir (ZAMO, Bardeen ve ark. 1972).\n"
									"Disk: Page & Thorne 1974 göreli ince disk akısı, iç kenar ISCO.\n"
									"Renk: Doppler + kütleçekimsel kayma g; gözlenen tayf g·T sıcaklığında Planck eğrisi, "
									"CIE 1931 eşleme fonksiyonlarıyla (Wyman ve ark. 2013) sRGB'ye çevrilir.");
								ImGui::Checkbox("Frekans kayması", &blackHoleSettings.frequencyShift);
								HelpMarker("Kapalı: disk durgun çerçevedeki rengiyle çizilir (Doppler ışıması ve kütleçekimsel kızıla kayma yok).");
								ImGui::Checkbox("Disk iç kenarı = ISCO", &blackHoleSettings.diskInnerAtIsco);
								if (!blackHoleSettings.diskInnerAtIsco)
									ImGui::SliderFloat("Disk iç yarıçapı", &blackHoleSettings.diskInner, 1.0f, 15.0f, "%.1f M");
								ImGui::SliderFloat("Disk dış yarıçapı", &blackHoleSettings.diskOuter, 8.0f, 60.0f, "%.1f M");
								ImGui::SliderFloat("Tepe sıcaklığı", &blackHoleSettings.peakTemperatureK, 1500.0f, 30000.0f, "%.0f K", ImGuiSliderFlags_Logarithmic);
								ImGui::SeparatorText("İntegrasyon");
								ImGui::SliderFloat("Adım ölçeği", &blackHoleSettings.stepScale, 0.005f, 0.1f, "%.3f · r", ImGuiSliderFlags_Logarithmic);
								ImGui::SliderInt("En fazla adım", &blackHoleSettings.maxSteps, 100, 5000);
							}
						}
						else if (demoScene == DemoScene::GravitationalWaves)
						{
							if (ImGui::CollapsingHeader("Kütleçekim dalgası (doğrusal GR, GPU)", ImGuiTreeNodeFlags_DefaultOpen))
							{
								const Nebula::GravitationalWaveSetup& active = gravitationalWaves.GetSetup();
								const double t = gravitationalWaves.GetTime();
								const double tIsco = gravitationalWaves.IscoTime();
								const double a = gravitationalWaves.Separation(t);
								const double fGw = gravitationalWaves.OrbitalFrequency(t) / 3.14159265358979; // f_GW = 2 f_yörünge = ω / π
								const uint32_t n = gravitationalWaves.GetGridSize();
								ImGui::Text("Izgara: %u³   dx = %.2f M   dt = %.2f M", n, gravitationalWaves.GetCellSize(), gravitationalWaves.GetTimeStep());
								ImGui::Text("t = %.0f M   a = %.2f M   f_GW = %.4f / M", t, a, fGw);
								if (t < tIsco)
									ImGui::Text("Sarmal: ISCO'ya %.0f M kaldı", tIsco - t);
								else
									ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "ISCO'ya ulaşıldı (t = %.0f M): kaynak modellenmiyor", tIsco);
								HelpMarker("Doğrusallaştırılmış Einstein denklemleri (Lorenz ayarı) □h̄ = -16πT, 3D ızgarada GPU'da çözülür\n"
									"(Carroll 2004 §7; Maggiore 2008 §1-3). Kaynak: iki n = 1 politrop küresi + Newton alan gerilmesi\n"
									"(Landau & Lifshitz §96). Yörünge: Kepler + Peters 1964 kuadrupol ışınım tepkisi.\n"
									"YAKLAŞIK YÖNTEM: zayıf alan (doğrusal teori), 2.5PN ışınım tepkisi; ISCO = 6M (test kütle limiti).\n"
									"Birleşme ve sönümlenme hesaplanamaz: ISCO'dan sonra nedensel olarak etkilenen bölge soluk çizilir.\n"
									"Başlangıçta uzay düz kabul edilir; ilk dalga cephesi sahte başlangıç ışınımı (junk) taşır.\n"
									"Dış sınır: Sommerfeld giden dalga koşulu.");
								ImGui::Checkbox("Duraklat (Boşluk)", &gravitationalWaveStep.paused);
								ImGui::SameLine();
								if (ImGui::Button("Yeniden başlat (Enter)")) gravitationalWaves.Reset(gravitationalWaveSetup);
								ImGui::SliderInt("Kare başına adım", &gravitationalWaveStep.stepsPerFrame, 1, 8);

								ImGui::SeparatorText("Ölçüm (yörünge ekseni üzerinde)");
								const Nebula::GravitationalWaveProbe& probe = gravitationalWaves.GetProbe();
								if (probe.waveArrived)
								{
									ImGui::Text("r = %.0f M   |h| simülasyon: %.2e", probe.radius, probe.simulatedAmplitude);
									if (probe.quadrupoleAmplitude > 0.0f)
										ImGui::Text("kuadrupol formülü 4μM/(a r): %.2e  (oran %.2f)", probe.quadrupoleAmplitude,
											probe.simulatedAmplitude / probe.quadrupoleAmplitude);
									HelpMarker("Izgaradaki çözüm, yüzü dönük ikilinin uzak bölge kuadrupol genliğiyle karşılaştırılır\n"
										"(Maggiore 2008, §3.3). Ölçüm noktası dalga boyuna göre uzak değilse (r ~ λ) yakın alan\n"
										"katkıları ve ızgara çözünürlüğü farkı oluşturur.");
								}
								else
									ImGui::TextDisabled("Dalga r = %.0f M'ye henüz ulaşmadı", probe.radius);

								ImGui::SeparatorText("Başlangıç koşulları");
								static const int sizes[] = { 64, 96, 128, 160, 192 };
								static const char* sizeNames[] = { "64³", "96³", "128³", "160³", "192³" };
								int sizeIndex = 2;
								for (int i = 0; i < IM_ARRAYSIZE(sizes); ++i) if (sizes[i] == static_cast<int>(gravitationalWaveSetup.gridSize)) sizeIndex = i;
								if (ImGui::Combo("Izgara", &sizeIndex, sizeNames, IM_ARRAYSIZE(sizeNames)))
									gravitationalWaveSetup.gridSize = static_cast<uint32_t>(sizes[sizeIndex]);
								ImGui::SliderFloat("Alan yarı boyu", &gravitationalWaveSetup.domainHalfSize, 80.0f, 400.0f, "%.0f M");
								ImGui::SliderFloat("Kütle oranı q", &gravitationalWaveSetup.massRatio, 0.1f, 1.0f, "%.2f");
								ImGui::SliderFloat("Başlangıç ayrılığı", &gravitationalWaveSetup.initialSeparation, 7.0f, 30.0f, "%.1f M");
								ImGui::SliderFloat("Kaynak yarıçapı", &gravitationalWaveSetup.sourceRadiusCells, 1.5f, 4.0f, "%.1f dx");
								HelpMarker("Kara delikler ızgarada çözülebilmeleri için kendi çekimiyle dengede n = 1 politrop küreleridir\n"
									"(R = bu × dx; Chandrasekhar 1939). Kürenin dışında potansiyel tam -m/r olduğundan iki küre\n"
									"örtüşmedikçe (2R < a) kaynak Kepler yörüngesiyle tutarlıdır. R küçüldükçe ızgara örneklemesi bozulur.");
								if (ImGui::Button("Uygula ve yeniden başlat", ImVec2(-1.0f, 0.0f)))
								{
									gravitationalWaves.Reset(gravitationalWaveSetup);
									frameGravitationalWaves();
								}
								if (active.gridSize != gravitationalWaveSetup.gridSize || active.initialSeparation != gravitationalWaveSetup.initialSeparation ||
									active.massRatio != gravitationalWaveSetup.massRatio || active.domainHalfSize != gravitationalWaveSetup.domainHalfSize ||
									active.sourceRadiusCells != gravitationalWaveSetup.sourceRadiusCells)
									ImGui::TextDisabled("Değişiklikler yeniden başlatınca uygulanır.");

								ImGui::SeparatorText("Fiziksel ölçek");
								ImGui::SliderFloat("Toplam kütle", &gravitationalWaveMassMsun, 2.0f, 1.0e9f, "%.3g M☉", ImGuiSliderFlags_Logarithmic);
								const double timeUnit = 4.925491e-6 * gravitationalWaveMassMsun;   // G M☉ / c³ = 4,925491 µs
								const double lengthUnit = 1.476625 * gravitationalWaveMassMsun;    // G M☉ / c² = 1,476625 km
								ImGui::Text("1 M = %.3g s = %.3g km", timeUnit, lengthUnit);
								ImGui::Text("f_GW = %.3g Hz   ISCO'ya kalan: %.3g s", fGw / timeUnit, std::max(0.0, tIsco - t) * timeUnit);
							}
						}
						else if (demoScene == DemoScene::LocalGroup)
						{
							Nebula::LocalGroupSetup& lg = galaxyStates[2].localGroup;
							const Nebula::PhysicalUnitSystem& u = lg.units;
							const double v0 = u.VelocityKms(), t0 = u.TimeMyr();
							if (ImGui::CollapsingHeader("Yerel Küme — Samanyolu, M31, M33", ImGuiTreeNodeFlags_DefaultOpen))
							{
								const uint32_t n = galaxy.GetParticleCount();
								const double tGyr = galaxy.GetSimulationTime() * t0 * 1e-3;
								ImGui::Text("Parçacık: %u   t = %.3f milyar yıl   adım: %llu", n, tGyr,
									static_cast<unsigned long long>(galaxy.GetStepCount()));
								const double pairsPerSecond = galaxyStep.paused ? 0.0
									: double(n) * double(n) * double(galaxyStep.stepsPerFrame) * double(stats.fps);
								ImGui::Text("Etkileşim: %.2f milyar çift / sn", pairsPerSecond * 1e-9);
								ImGui::TextDisabled("Birimler: 1 kpc, 1e10 M☉ -> hız %.1f km/s, zaman %.3f milyon yıl", v0, t0);
								HelpMarker("Başlangıç koşulları: van der Marel ve ark. 2012, ApJ 753, 9 (\"M31 Velocity Vector III\"),\n"
									"kanonik model (Tablo 1, Tablo 2, §2.1, §3). Bugünkü konumlar ve hızlar (Galaktosentrik çerçeve),\n"
									"Hernquist karanlık madde haloları, üstel diskler, bulge'lar ve gözlenen kara delik kütleleri.\n"
									"M33'ün disk ekseni makalede gökyüzü geometrisiyle verilir (i, PA, yakın/yaklaşan taraf); Galaktosentrik\n"
									"vektöre çevrildi (aynı dönüşüm M31 için makaledeki vektörü ~1° içinde verir).\n"
									"Kütleçekim: doğrudan toplama (O(N²), yaklaşıklık yok), Plummer yumuşatması, leapfrog.");
								ImGui::Checkbox("Duraklat (Boşluk)", &galaxyStep.paused);
								ImGui::SameLine();
								if (ImGui::Button("Yeniden başlat (Enter)")) restartGalaxy();
								ImGui::SliderFloat("Zaman adımı", &galaxyStep.timeStep, 0.01f, 0.5f, "%.3f", ImGuiSliderFlags_Logarithmic);
								ImGui::SameLine();
								ImGui::TextDisabled("= %.2f milyon yıl", galaxyStep.timeStep * t0);
								ImGui::SliderInt("Kare başına adım", &galaxyStep.stepsPerFrame, 1, 16);

								ImGui::SeparatorText("Galaksi merkezleri");
								{
									auto pairText = [&](const char* label, int a, int b) {
										const Nebula::GalaxyCenter& ca = galaxy.GetGalaxyCenter(a);
										const Nebula::GalaxyCenter& cb = galaxy.GetGalaxyCenter(b);
										if (!ca.valid || !cb.valid) { ImGui::TextDisabled("%s: ölçülüyor...", label); return; }
										const float dx = cb.position[0] - ca.position[0], dy = cb.position[1] - ca.position[1], dz = cb.position[2] - ca.position[2];
										const float wx = cb.velocity[0] - ca.velocity[0], wy = cb.velocity[1] - ca.velocity[1], wz = cb.velocity[2] - ca.velocity[2];
										ImGui::Text("%s: %.1f kpc   %.0f km/s", label, std::sqrt(dx * dx + dy * dy + dz * dz) * u.lengthKpc,
											std::sqrt(wx * wx + wy * wy + wz * wz) * v0);
									};
									pairText("MW – M31", 0, 1);
									pairText("MW – M33", 0, 2);
									pairText("M31 – M33", 1, 2);
									ImGui::TextDisabled("(t = %.3f milyar yıl anındaki ölçüm)", galaxy.GetCenterTime() * t0 * 1e-3);
									HelpMarker("Merkezler ışıklı parçacıklar üzerinde daralan küre yöntemiyle bulunur (Power ve ark. 2003, §2.5);\n"
										"hız, son küredeki parçacıkların kütle ağırlıklı ortalamasıdır (Paper III §2.1'e benzer).\n"
										"Kara delik parçacığı merkez izleyici olarak kullanılmaz: bu çözünürlükte karanlık madde parçacıkları\n"
										"kara delikten ağırdır ve onu merkezden savurur (sayısal etki, Merritt 2013 §7.1).\n"
										"Karşılaştırma (makalenin kanonik modeli, 3,4 milyon parçacık): ilk yakın geçiş t = 3,97 milyar yıl,\n"
										"35,0 kpc; birleşme t = 6,29 milyar yıl. Daha az parçacıkla dinamik sürtünme benzer, iç yapı daha gürültülü olur.\n"
										"Bugünkü bağıl hız (gözlem): 110,6 ± 7,8 km/s (Paper II).");
								}

								ImGui::SeparatorText("Başlangıç koşulları");
								static const uint32_t counts[] = { 16384, 32768, 49152, 65536, 131072 };
								static const char* countNames[] = { "16384", "32768", "49152", "65536", "131072 (yavaş)" };
								int countIndex = 1;
								for (int i = 0; i < IM_ARRAYSIZE(counts); ++i) if (counts[i] == lg.particleCount) countIndex = i;
								if (ImGui::Combo("Parçacık sayısı", &countIndex, countNames, IM_ARRAYSIZE(countNames)))
								{
									lg.particleCount = counts[countIndex];
									restartGalaxy();
								}
								for (int g = 0; g < 3; ++g)
								{
									Nebula::LocalGroupGalaxy& gal = lg.galaxies[g];
									ImGui::PushID(g);
									if (ImGui::TreeNode(gal.name))
									{
										float vir = static_cast<float>(gal.virialMassMsun / 1e12);
										if (ImGui::SliderFloat("Virial kütle", &vir, 0.05f, 3.0f, "%.2f ×10¹² M☉")) gal.virialMassMsun = vir * 1e12;
										float disk = static_cast<float>(gal.diskMassMsun / 1e10);
										if (ImGui::SliderFloat("Disk", &disk, 0.1f, 20.0f, "%.2f ×10¹⁰ M☉")) gal.diskMassMsun = disk * 1e10;
										float bulge = static_cast<float>(gal.bulgeMassMsun / 1e10);
										if (gal.particleWeight[2] > 0 && ImGui::SliderFloat("Bulge", &bulge, 0.0f, 5.0f, "%.2f ×10¹⁰ M☉")) gal.bulgeMassMsun = bulge * 1e10;
										float a = static_cast<float>(gal.haloScaleKpc);
										if (ImGui::SliderFloat("Halo ölçeği a", &a, 5.0f, 150.0f, "%.1f kpc")) gal.haloScaleKpc = a;
										ImGui::TextDisabled("c_vir = %.2f   R_d = %.1f kpc   M_KD = %.2e M☉", gal.concentration, gal.diskScaleKpc, gal.blackHoleMassMsun);
										ImGui::TreePop();
									}
									ImGui::PopID();
								}
								float eps = static_cast<float>(lg.softeningKpc * 1000.0);
								if (ImGui::SliderFloat("Yumuşatma ε", &eps, 50.0f, 2000.0f, "%.0f pc", ImGuiSliderFlags_Logarithmic)) lg.softeningKpc = eps / 1000.0;
								float cut = static_cast<float>(lg.haloCutoff);
								if (ImGui::SliderFloat("Halo kesme yarıçapı", &cut, 3.0f, 20.0f, "%.1f a")) lg.haloCutoff = cut;
								HelpMarker("Hernquist profili sonsuza uzanır; bu yarıçapta kesilir ve içerideki kütle korunur.\n"
									"10 a'da halo kütlesinin %83'ü içeridedir.");
								float q = static_cast<float>(lg.toomreQ);
								if (ImGui::SliderFloat("Toomre Q", &q, 1.0f, 3.0f)) lg.toomreQ = q;
								int seed = static_cast<int>(lg.seed);
								if (ImGui::InputInt("Tohum", &seed)) lg.seed = static_cast<uint32_t>(std::max(seed, 0));
								if (ImGui::Button("Makale değerlerine dön", ImVec2(-1.0f, 0.0f)))
								{
									const uint32_t keep = lg.particleCount;
									lg = Nebula::LocalGroupSetup::Canonical();
									lg.particleCount = keep;
									restartGalaxy();
								}
								if (ImGui::Button("Uygula ve yeniden başlat", ImVec2(-1.0f, 0.0f))) restartGalaxy();
								const float pm = galaxy.GetBulgeParticleMass(0);
								if (pm > 0.0f)
								{
									ImGui::Text("Işıklı parçacık: %.2e M☉   (MW diski)", pm * u.massMsun);
									HelpMarker("Parçacıklar yıldız değil, dağılım fonksiyonundan örneklerdir. Karanlık madde parçacıkları\n"
										"makaledeki oranla (Tablo 1) daha ağırdır; az parçacıkla ağır halo parçacıkları diski iki-cisim\n"
										"etkileşimiyle ısıtır (Lacey & Ostriker 1985). Parçacık sayısı arttıkça bu etki azalır.\n"
										"Samanyolu kara deliği (4,1e6 M☉) bir parçacıktan hafif olabilir; konumu gürültüyle salınır (Merritt 2013, §7.1).");
								}
							}
						}
						else if (demoScene == DemoScene::PhysicalGalaxy)
						{
							// Fiziksel birimli galaksi çarpışması: kod G = 1 birimlerinde çalışır; panel fiziksel birimleri gösterir.
							const Nebula::PhysicalUnitSystem& u = physicalUnits;
							const double v0 = u.VelocityKms(), t0 = u.TimeMyr();
							if (ImGui::CollapsingHeader("Galaksi çarpışması — fiziksel birimler", ImGuiTreeNodeFlags_DefaultOpen))
							{
								const uint32_t n = galaxy.GetParticleCount();
								ImGui::Text("Parçacık: %u   t = %.1f milyon yıl   adım: %llu", n, galaxy.GetSimulationTime() * t0,
									static_cast<unsigned long long>(galaxy.GetStepCount()));
								const double pairsPerSecond = galaxyStep.paused ? 0.0
									: double(n) * double(n) * double(galaxyStep.stepsPerFrame) * double(stats.fps);
								ImGui::Text("Etkileşim: %.2f milyar çift / sn", pairsPerSecond * 1e-9);
								ImGui::TextDisabled("Birimler: 1 uzunluk = %.0f kpc, 1 kütle = %.0e M☉", u.lengthKpc, u.massMsun);
								ImGui::TextDisabled("  -> hız %.1f km/s, zaman %.2f milyon yıl, c = %.0f (kod)", v0, t0, u.SpeedOfLight());
								HelpMarker("Simülasyon G = 1 birimlerinde çalışır; uzunluk ve kütle birimi seçilince hız ve zaman birimi\n"
									"G'den türetilir: v0 = sqrt(G M0 / L0), t0 = L0 / v0 (G = 4,30091e-6 kpc (km/s)² / M☉).\n"
									"Işık hızı c bu birimlerde yalnızca kara delik yakalama koşulunda (J < 4GM/c) kullanılır;\n"
									"yıldız dinamiği Newton kütleçekimidir (v << c).");
								ImGui::Checkbox("Duraklat (Boşluk)", &galaxyStep.paused);
								ImGui::SameLine();
								if (ImGui::Button("Yeniden başlat (Enter)")) restartGalaxy();
								ImGui::SliderFloat("Zaman adımı", &galaxyStep.timeStep, 0.0005f, 0.02f, "%.4f", ImGuiSliderFlags_Logarithmic);
								ImGui::SameLine();
								ImGui::TextDisabled("= %.0f bin yıl", galaxyStep.timeStep * t0 * 1000.0);
								ImGui::SliderInt("Kare başına adım", &galaxyStep.stepsPerFrame, 1, 16);

								ImGui::SeparatorText("Başlangıç koşulları");
								static const uint32_t counts[] = { 8192, 16384, 32768, 65536 };
								static const char* countNames[] = { "8192", "16384", "32768", "65536" };
								int countIndex = 2;
								for (int i = 0; i < IM_ARRAYSIZE(counts); ++i) if (counts[i] == galaxySetup.particleCount) countIndex = i;
								if (ImGui::Combo("Parçacık sayısı", &countIndex, countNames, IM_ARRAYSIZE(countNames)))
								{
									galaxySetup.particleCount = counts[countIndex];
									restartGalaxy();
								}
								float holeMsun = static_cast<float>(galaxySetup.blackHoleMass * u.massMsun);
								if (ImGui::SliderFloat("Kara delik", &holeMsun, 1e7f, 1e10f, "%.2e M☉", ImGuiSliderFlags_Logarithmic))
									galaxySetup.blackHoleMass = static_cast<float>(holeMsun / u.massMsun);
								float bulge10 = static_cast<float>(galaxySetup.bulgeMass * u.massMsun / 1e10);
								if (ImGui::SliderFloat("Bulge", &bulge10, 1.0f, 15.0f, "%.1f ×10¹⁰ M☉"))
									galaxySetup.bulgeMass = static_cast<float>(bulge10 * 1e10 / u.massMsun);
								float disk10 = static_cast<float>(galaxySetup.diskMass * u.massMsun / 1e10);
								if (ImGui::SliderFloat("Disk", &disk10, 0.5f, 6.0f, "%.1f ×10¹⁰ M☉"))
									galaxySetup.diskMass = static_cast<float>(disk10 * 1e10 / u.massMsun);
								ImGui::SliderFloat("Kütle oranı (2/1)", &galaxySetup.massRatio, 0.1f, 1.0f);
								float periKpc = static_cast<float>(galaxySetup.pericenter * u.lengthKpc);
								if (ImGui::SliderFloat("En yakın geçiş", &periKpc, 2.5f, 30.0f, "%.1f kpc"))
									galaxySetup.pericenter = static_cast<float>(periKpc / u.lengthKpc);
								ImGui::SliderFloat("1. disk eğimi", &galaxySetup.inclination1Deg, -180.0f, 180.0f, "%.0f°");
								ImGui::SliderFloat("2. disk eğimi", &galaxySetup.inclination2Deg, -180.0f, 180.0f, "%.0f°");
								ImGui::SliderFloat("Toomre Q", &galaxySetup.toomreQ, 1.0f, 3.0f);
								float epsPc = static_cast<float>(galaxySetup.softening * u.lengthKpc * 1000.0);
								if (ImGui::SliderFloat("Yumuşatma ε", &epsPc, 25.0f, 500.0f, "%.0f pc"))
									galaxySetup.softening = static_cast<float>(epsPc / (u.lengthKpc * 1000.0));
								int seed = static_cast<int>(galaxySetup.seed);
								if (ImGui::InputInt("Tohum", &seed)) galaxySetup.seed = static_cast<uint32_t>(std::max(seed, 0));
								if (ImGui::Button("Uygula ve yeniden başlat", ImVec2(-1.0f, 0.0f))) restartGalaxy();
								ImGui::Text("M_KD / M_bulge = %.2f %%", 100.0 * galaxySetup.blackHoleMass / std::max(galaxySetup.bulgeMass, 1e-6f));
								HelpMarker("Gözlenen ilişki: M_KD / M_bulge ≈ %0,49, saçılma 0,28 dex (Kormendy & Ho 2013, ARA&A 51, 511, denklem 10).");
								const float particleMass = galaxy.GetBulgeParticleMass(0);
								if (particleMass > 0.0f)
								{
									ImGui::Text("Parçacık kütlesi: %.2e M☉   M_KD / m = %.0f", particleMass * u.massMsun,
										galaxy.GetBlackHole(0).initialMass / particleMass);
									HelpMarker("Her parçacık bir yıldız değil, galaksinin dağılım fonksiyonundan alınmış bir örnektir\n"
										"(bu kütlede bir yıldız nüfusu). Kara deliğin dinamik sürtünmeyle merkeze çökmesi ve\n"
										"parçacık gürültüsüyle rastgele yürümemesi için M_KD >> m olmalıdır (Merritt 2013, §7.1).\n"
										"Bulge ve disk parçacıkları eşit kütlelidir: kütle ayrışması yapay olarak oluşmaz.");
								}

								ImGui::SeparatorText("Kara delikler");
								ImGui::Checkbox("Görelilik yakalama (J < 4GM/c)", &galaxyStep.blackHoleSinks);
								HelpMarker("Bir yıldız Schwarzschild kara deliğinin olay ufkuna ancak kara deliğe göre özgül açısal\n"
									"momentumu J < 4GM/c ise düşer (v << c; Shapiro & Teukolsky 1983, §12.4; MTW 1973, §25.5).\n"
									"Bu, kayıp konisidir (Frank & Rees 1976; Lightman & Shapiro 1977). Bu kütlelerde Güneş benzeri\n"
									"yıldızlar parçalanmadan bütün olarak yutulur (Hills 1975).\n"
									"Yörüngenin en yakın noktası ε'un dışındaysa yörünge çözülmüştür ve yakalama yoktur; içindeyse\n"
									"koşul, küresel potansiyelde korunan J ile sınanır. Kara delik çiftleri birleştirilmez:\n"
									"ayrılık ε'un altına indikten sonraki evre (sertleşme, kütleçekim dalgası) bu çözünürlükte yoktur.");
								const double GM_c2Au = Nebula::PhysicalUnitSystem::GravitationalConstant / (Nebula::PhysicalUnitSystem::SpeedOfLightKms *
									Nebula::PhysicalUnitSystem::SpeedOfLightKms) * Nebula::PhysicalUnitSystem::AuPerKpc; // M☉ başına GM/c², AU
								for (int k = 0; k < 2; ++k)
								{
									const Nebula::BlackHoleState& hole = galaxy.GetBlackHole(k);
									const double massMsun = hole.mass * u.massMsun;
									const double gained = std::max(0.0, double(hole.mass) - double(hole.initialMass)) * u.massMsun;
									ImGui::Text("%d. kara delik: M = %.3e M☉   r_s = %.1f AU", k + 1, massMsun, 2.0 * GM_c2Au * massMsun);
									const float pm = galaxy.GetBulgeParticleMass(k);
									ImGui::Text("   yakalanan: %.3e M☉ (%.0f parçacık)", gained, pm > 0.0f ? gained / (pm * u.massMsun) : 0.0);
								}
								{
									const Nebula::BlackHoleState& h0 = galaxy.GetBlackHole(0);
									const Nebula::BlackHoleState& h1 = galaxy.GetBlackHole(1);
									const float dx = h1.position[0] - h0.position[0], dy = h1.position[1] - h0.position[1], dz = h1.position[2] - h0.position[2];
									const float wx = h1.velocity[0] - h0.velocity[0], wy = h1.velocity[1] - h0.velocity[1], wz = h1.velocity[2] - h0.velocity[2];
									const double separation = std::sqrt(dx * dx + dy * dy + dz * dz);
									const double relativeSpeed = std::sqrt(wx * wx + wy * wy + wz * wz);
									if (separation * u.lengthKpc >= 1.0)
										ImGui::Text("Ayrılık: %.2f kpc   bağıl hız: %.0f km/s", separation * u.lengthKpc, relativeSpeed * v0);
									else
										ImGui::Text("Ayrılık: %.0f pc   bağıl hız: %.0f km/s", separation * u.lengthKpc * 1000.0, relativeSpeed * v0);
									if (separation < galaxy.GetSoftening())
										ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "Ayrılık < ε: çift çözünürlük sınırında");
								}
							}
						}
						else
						{
							if (ImGui::CollapsingHeader("Galaksi çarpışması (GPU N-cisim)", ImGuiTreeNodeFlags_DefaultOpen))
							{
								const uint32_t n = galaxy.GetParticleCount();
								ImGui::Text("Parçacık: %u   t = %.2f   adım: %llu", n, galaxy.GetSimulationTime(),
									static_cast<unsigned long long>(galaxy.GetStepCount()));
								const double pairsPerSecond = galaxyStep.paused ? 0.0
									: double(n) * double(n) * double(galaxyStep.stepsPerFrame) * double(stats.fps);
								ImGui::Text("Etkileşim: %.2f milyar çift / sn", pairsPerSecond * 1e-9);
								HelpMarker("Her adımda tüm cisim çiftleri arasındaki kütleçekimi GPU'da doğrudan toplanır (O(N²)).\n"
									"Kuvvet: Plummer yumuşatmalı Newton çekimi, karolu paylaşımlı bellek (GPU Gems 3, bölüm 31).\n"
									"İntegrasyon: simplektik leapfrog, kick-drift-kick (Binney & Tremaine 2008, §3.4).\n"
									"Diskler: Freeman 1970 dönme eğrisi, Toomre Q ile hız dağılımı (Hernquist 1993).\n"
									"Yörünge: parabolik karşılaşma (Toomre & Toomre 1972). Birim sistemi: G = 1.");
								ImGui::Checkbox("Duraklat (Boşluk)", &galaxyStep.paused);
								ImGui::SameLine();
								if (ImGui::Button("Yeniden başlat (Enter)")) restartGalaxy();
								ImGui::SliderFloat("Zaman adımı", &galaxyStep.timeStep, 0.0005f, 0.02f, "%.4f", ImGuiSliderFlags_Logarithmic);
								ImGui::SliderInt("Kare başına adım", &galaxyStep.stepsPerFrame, 1, 16);

								ImGui::SeparatorText("Başlangıç koşulları");
								static const uint32_t counts[] = { 4096, 8192, 16384, 32768, 65536 };
								static const char* countNames[] = { "4096", "8192", "16384", "32768", "65536" };
								int countIndex = 1;
								for (int i = 0; i < IM_ARRAYSIZE(counts); ++i) if (counts[i] == galaxySetup.particleCount) countIndex = i;
								if (ImGui::Combo("Parçacık sayısı", &countIndex, countNames, IM_ARRAYSIZE(countNames)))
								{
									galaxySetup.particleCount = counts[countIndex];
									restartGalaxy();
								}
								ImGui::SliderFloat("Kütle oranı (2/1)", &galaxySetup.massRatio, 0.1f, 1.0f);
								ImGui::SliderFloat("Kara delik kütlesi", &galaxySetup.blackHoleMass, 0.001f, 0.1f, "%.4f", ImGuiSliderFlags_Logarithmic);
								ImGui::SliderFloat("Bulge kütlesi", &galaxySetup.bulgeMass, 0.1f, 1.5f);
								ImGui::SliderFloat("Disk kütlesi", &galaxySetup.diskMass, 0.05f, 0.6f);
								ImGui::SliderFloat("En yakın geçiş", &galaxySetup.pericenter, 0.5f, 6.0f);
								ImGui::SliderFloat("1. disk eğimi", &galaxySetup.inclination1Deg, -180.0f, 180.0f, "%.0f°");
								ImGui::SliderFloat("2. disk eğimi", &galaxySetup.inclination2Deg, -180.0f, 180.0f, "%.0f°");
								HelpMarker("0°: disk yörünge düzleminde ve yörüngeyle aynı yönde döner (doğrudan karşılaşma, uzun gelgit kuyrukları).\n"
									"180°: ters yönlü (retrograd) karşılaşma.");
								ImGui::SliderFloat("Toomre Q", &galaxySetup.toomreQ, 1.0f, 3.0f);
								ImGui::SliderFloat("Yumuşatma ε", &galaxySetup.softening, 0.01f, 0.2f, "%.3f");
								int seed = static_cast<int>(galaxySetup.seed);
								if (ImGui::InputInt("Tohum", &seed)) galaxySetup.seed = static_cast<uint32_t>(std::max(seed, 0));
								if (ImGui::Button("Uygula ve yeniden başlat", ImVec2(-1.0f, 0.0f))) restartGalaxy();

								ImGui::SeparatorText("Kara delikler");
								ImGui::Checkbox("Yutma ve birleşme", &galaxyStep.blackHoleSinks);
								HelpMarker("Kara delikler yutak parçacığıdır: yutma yarıçapı içinde, kendisine bağlı ve en yakın kara deliği o olan "
									"yıldızları yutar; kütle, momentum ve kütle merkezi korunur (Bate, Bonnell & Price 1995).\n"
									"İki kara delik birleşme yarıçapı içinde ve birbirine bağlıysa momentumu koruyarak birleşir "
									"(Springel, Di Matteo & Hernquist 2005). Kütleçekimsel dalga geri tepmesi modellenmez.");
								ImGui::SliderFloat("Yutma yarıçapı", &galaxyStep.accretionRadius, 0.005f, 0.2f, "%.3f", ImGuiSliderFlags_Logarithmic);
								ImGui::SliderFloat("Birleşme yarıçapı", &galaxyStep.mergeRadius, 0.01f, 0.5f, "%.3f", ImGuiSliderFlags_Logarithmic);
								for (int k = 0; k < 2; ++k)
								{
									const Nebula::BlackHoleState& hole = galaxy.GetBlackHole(k);
									if (hole.alive)
										ImGui::Text("%d. kara delik: M = %.4f  (başlangıç %.4f, yutulan %.4f)", k + 1, hole.mass, hole.initialMass,
											std::max(0.0f, hole.mass - hole.initialMass));
									else
										ImGui::TextDisabled("%d. kara delik: diğeriyle birleşti", k + 1);
								}
								if (galaxy.GetBlackHole(0).alive && galaxy.GetBlackHole(1).alive)
								{
									const Nebula::BlackHoleState& h0 = galaxy.GetBlackHole(0);
									const Nebula::BlackHoleState& h1 = galaxy.GetBlackHole(1);
									const float dx = h1.position[0] - h0.position[0], dy = h1.position[1] - h0.position[1], dz = h1.position[2] - h0.position[2];
									ImGui::Text("Aralarındaki uzaklık: %.3f", std::sqrt(dx * dx + dy * dy + dz * dz));
								}
								if (galaxy.GetMergeTime() >= 0.0)
									ImGui::Text("Birleşme gözlendi: t ≈ %.2f", galaxy.GetMergeTime());

							}
						}
						ImGui::End();
					};

					// Efekt ayarları: son işlem (bloom, ton eşleme) ve etkin sahnenin görünüm/malzeme ayarları.
					auto drawEffectsWindow = [&]() {
						if (!ImGui::Begin("Efekt ayarları", &windows.effects))
						{
							ImGui::End();
							return;
						}
						if (ImGui::Button("Efektleri sıfırla (Backspace)", ImVec2(-1.0f, 0.0f))) resetEffects();
						if (ImGui::CollapsingHeader("Son işlem: bloom ve ton eşleme", ImGuiTreeNodeFlags_DefaultOpen))
						{
							ImGui::Checkbox("Bloom (B)", &postSettings.bloomEnabled);
							HelpMarker("HDR bloom: parlak bölgeler eşiklenir, 1/2, 1/4, 1/8... çözünürlüğe 13 dokunuşlu filtreyle "
								"küçültülür, çadır filtresiyle büyütülerek toplanır ve sahneye eklenir.\n"
								"Kaynak: Jimenez, \"Next Generation Post Processing in Call of Duty: Advanced Warfare\", SIGGRAPH 2014.");
							if (postSettings.bloomEnabled)
							{
								ImGui::SliderFloat("Eşik", &postSettings.bloomThreshold, 0.0f, 4.0f);
								ImGui::SliderFloat("Yumuşak diz", &postSettings.bloomSoftKnee, 0.0f, 1.0f);
								ImGui::SliderFloat("Bloom yoğunluğu", &postSettings.bloomIntensity, 0.0f, 4.0f);
								ImGui::SliderFloat("Yayılım yarıçapı", &postSettings.bloomRadius, 0.5f, 3.0f);
								const int available = std::max(1, static_cast<int>(post.GetBloomLevelCount()));
								postSettings.bloomMaxLevels = std::clamp(postSettings.bloomMaxLevels, 1, available);
								ImGui::SliderInt("Kademe", &postSettings.bloomMaxLevels, 1, available);
							}
							const char* toneMappers[] = { "Yok (kırp)", "Reinhard", "ACES (Narkowicz)" };
							int toneMapper = static_cast<int>(postSettings.toneMapper);
							if (ImGui::Combo("Ton eşleme", &toneMapper, toneMappers, IM_ARRAYSIZE(toneMappers)))
								postSettings.toneMapper = static_cast<Nebula::ToneMapper>(toneMapper);
							ImGui::SliderFloat("Pozlama", &postSettings.exposure, 0.1f, 4.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
						}
						if (demoScene == DemoScene::Editor)
						{
							if (ImGui::CollapsingHeader("Görünüm modu", ImGuiTreeNodeFlags_DefaultOpen))
							{
								for (int i = 0; i < static_cast<int>(RenderMode::Count); ++i)
								{
									if (ImGui::RadioButton(RenderModeName(static_cast<RenderMode>(i)), fx.renderMode == static_cast<RenderMode>(i)))
									{
										fx.renderMode = static_cast<RenderMode>(i);
									}
									if (i % 2 == 0) ImGui::SameLine(190.0f * dpiScale);
								}

								ImGui::Separator();
								bool showTriangles = !fx.featureEdges;
								if (ImGui::Checkbox("Üçgenleri göster (T)", &showTriangles))
								{
									fx.featureEdges = !showTriangles;
								}
								HelpMarker("Açık: yüzeyi oluşturan tüm üçgen kenarları çizilir (köşegenler dahil).\n"
									"Kapalı: yalnızca gerçek yüz kenarları çizilir; küp kare, küre ve torus enlem/boylam ızgarası olarak görünür.");
							}
							if (ImGui::CollapsingHeader("Tel kafes malzemesi", ImGuiTreeNodeFlags_DefaultOpen))
							{
								if (ImGui::BeginCombo("Renk modu", ColorModeName(fx.colorMode)))
								{
									for (int i = 0; i < static_cast<int>(ColorMode::Count); ++i)
									{
										if (ImGui::Selectable(ColorModeName(static_cast<ColorMode>(i)), fx.colorMode == static_cast<ColorMode>(i)))
											fx.colorMode = static_cast<ColorMode>(i);
									}
									ImGui::EndCombo();
								}
								ImGui::ColorEdit4("Çizgi rengi", fx.lineColor, ImGuiColorEditFlags_NoInputs);
								ImGui::SameLine();
								ImGui::ColorEdit4("Gradyan", fx.gradientColor, ImGuiColorEditFlags_NoInputs);
								ImGui::SameLine();
								ImGui::ColorEdit4("Dolgu", fx.fillColor, ImGuiColorEditFlags_NoInputs);
								ImGui::SliderFloat("Parlaklık (HDR)", &fx.intensity, 0.1f, 8.0f, "%.2f", ImGuiSliderFlags_Logarithmic);

								if (fx.featureEdges)
								{
									ImGui::SeparatorText("Kenarlar");
									ImGui::SliderFloat("Açı eşiği", &fx.creaseAngle, 0.5f, 60.0f, "%.1f°");
									HelpMarker("Üçgenler gizliyken: iki üçgen arasındaki açı bu değerden küçükse aynı yüz sayılır ve aradaki köşegen çizilmez.");
								}

								ImGui::SeparatorText("Efektler");
								ImGui::Checkbox("Derinlik sisi", &fx.depthFog);
								HelpMarker("Kameradan uzaklaşan çizgiler arka plan rengine doğru solar; derinlik algısını güçlendirir.");
								if (fx.depthFog) ImGui::SliderFloat("Uzak görünürlük", &fx.fogFarVisibility, 0.0f, 1.0f);

								ImGui::Checkbox("Tarama darbesi", &fx.pulse);
								HelpMarker("Nesne boyunca aşağıdan yukarı ilerleyen parlak bir bant.");
								if (fx.pulse)
								{
									ImGui::SliderFloat("Hız", &fx.pulseSpeed, -2.0f, 2.0f);
									ImGui::SliderFloat("Bant genişliği", &fx.pulseWidth, 0.01f, 0.4f);
									ImGui::SliderFloat("Şiddet", &fx.pulseStrength, 0.1f, 4.0f);
								}

								ImGui::SliderFloat("Hologram çizgileri", &fx.scanlines, 0.0f, 1.0f);
								ImGui::Checkbox("Köşe noktaları", &fx.vertexDots);
								ImGui::SameLine();
								ImGui::SetNextItemWidth(-1.0f);
								ImGui::SliderFloat("##pointsize", &fx.pointSize, 1.0f, 12.0f, "nokta %.0f px");
								if (requestedBackend == "d3d11")
								{
									ImGui::TextDisabled("Not: D3D11'de nokta boyutu her zaman 1 pikseldir.");
								}
							}
						}
						else if (demoScene == DemoScene::BlackHole)
						{
							if (ImGui::CollapsingHeader("Görünüm (kara delik)", ImGuiTreeNodeFlags_DefaultOpen))
							{
								ImGui::Checkbox("Yığılma diski", &blackHoleSettings.showDisk);
								ImGui::SliderFloat("Disk parlaklığı", &blackHoleSettings.diskBrightness, 0.05f, 8.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
								ImGui::SliderFloat("Yıldız parlaklığı", &blackHoleSettings.starBrightness, 0.0f, 4.0f);
								ImGui::Checkbox("Damalı gökyüzü (merceklenme)", &blackHoleSettings.checkerSky);
							}
						}
						else if (demoScene == DemoScene::GravitationalWaves)
						{
							if (ImGui::CollapsingHeader("Görünüm (kafes)", ImGuiTreeNodeFlags_DefaultOpen))
							{
								{
									int mode = static_cast<int>(gravitationalWaveRender.mode);
									const char* modes[] = { "Kenar çizgileri (vertex shader)", "Piksel shader (deforme yapraklar)" };
									if (ImGui::Combo("Çizim yöntemi", &mode, modes, 2))
										gravitationalWaveRender.mode = static_cast<Nebula::GravitationalWaveLatticeMode>(mode);
									HelpMarker("Kenar çizgileri: düğümler arasında çizgi geometrisi.\n"
										"Piksel shader: her kafes katmanı ince bölünmüş, deforme bir yaprak olarak çizilir; çizgiler ve\n"
										"gerilme rengi piksel başına referans koordinattan üretilir (fwidth ile sabit kalınlık, kenar yumuşatma).");
									if (gravitationalWaveRender.mode == Nebula::GravitationalWaveLatticeMode::PixelShader)
									{
										ImGui::SliderFloat("Çizgi kalınlığı", &gravitationalWaveRender.lineWidthPx, 0.5f, 4.0f, "%.1f px");
										ImGui::SliderInt("Yaprak bölünmesi", &gravitationalWaveRender.sheetTessellation, 1, 12);
									}
									ImGui::SliderInt("Gömme yinelemesi", &gravitationalWaveRender.relaxIterations, 0, 200);
									HelpMarker("YAKLAŞIK YÖNTEM (görselleştirme): düğüm yer değiştirmeleri, her kenarın (6 eksen + 12 yüz\n"
										"köşegeni) uzunluk değişimi metrikten gelen öz uzunluk değişimine en küçük kareler anlamında en iyi\n"
										"uyacak biçimde çözülür (doğrusal elastik gömme, GPU'da Jacobi yinelemesi, sıcak başlangıç).\n"
										"Kenarlar düğümleri paylaştığından kafes kopmaz. Dalganın taşıdığı eğrilik nedeniyle uzay düz 3B'ye\n"
										"tam gömülemez; kalan uyumsuzluk kenarlara dağıtılır.");
								}
								ImGui::SliderInt("Kafes düğümü", &gravitationalWaveRender.latticeNodes, 5, 41);
								HelpMarker("Tek sayıya yuvarlanır: yörünge düzlemi (y = 0) bir düğüm katmanıdır.");
								ImGui::SliderFloat("Kafes yarı boyu", &gravitationalWaveRender.latticeHalfSize, 20.0f, 400.0f, "%.0f M");
								ImGui::Checkbox("Yalnızca yörünge düzlemi", &gravitationalWaveRender.orbitalPlaneOnly);
								ImGui::SameLine();
								ImGui::Checkbox("Derinlik soldurma", &gravitationalWaveRender.depthCue);
								ImGui::SliderFloat("Görsel büyütme", &gravitationalWaveRender.amplification, 1.0f, 500.0f, "× %.0f", ImGuiSliderFlags_Logarithmic);
								HelpMarker("Kafes kenarları TT ayarındaki öz uzunluğa göre çizilir: δL/L = ½ h^TT_ij n^i n^j\n"
									"(Maggiore 2008 §1.3; Schutz 2009 §9.1). Gerçek gerilme çok küçük olduğu için çizimde bu katsayıyla\n"
									"büyütülür; yalnızca görüntüyü etkiler, fiziğe dokunmaz.\n"
									"Kırmızı: uzama, mavi: kısalma. TT izdüşümü (n̂ = radyal) dalga bölgesinde (r >> λ) anlamlıdır.");
								ImGui::SliderFloat("Renk kazancı", &gravitationalWaveRender.strainColorGain, 1.0f, 200.0f, "%.0f", ImGuiSliderFlags_Logarithmic);
								ImGui::SliderFloat("Parlaklık (HDR)  ", &gravitationalWaveRender.brightness, 0.05f, 4.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
							}
						}
						else if (demoScene == DemoScene::LocalGroup)
						{
							if (ImGui::CollapsingHeader("Görünüm (Yerel Küme)", ImGuiTreeNodeFlags_DefaultOpen))
							{
								ImGui::ColorEdit3("Samanyolu", galaxyRender.colorA, ImGuiColorEditFlags_NoInputs);
								ImGui::SameLine();
								ImGui::ColorEdit3("M31", galaxyRender.colorB, ImGuiColorEditFlags_NoInputs);
								ImGui::SameLine();
								ImGui::ColorEdit3("M33", galaxyRender.colorC, ImGuiColorEditFlags_NoInputs);
								ImGui::SliderFloat("Yıldız boyutu", &galaxyRender.starSizePx, 1.0f, 8.0f, "%.1f px");
								ImGui::SliderFloat("Parlaklık (HDR) ", &galaxyRender.brightness, 0.05f, 8.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
								ImGui::Checkbox("Karanlık maddeyi göster", &galaxyRender.showDarkMatter);
								HelpMarker("Karanlık madde ışık yaymaz ve normalde görünmez; bu seçenek yalnızca dağılımını görmek içindir.");
								if (galaxyRender.showDarkMatter)
									ImGui::SliderFloat("Karanlık madde parlaklığı", &galaxyRender.darkMatterBrightness, 0.01f, 1.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
								ImGui::Checkbox("Kara delik işaretçisi", &galaxyRender.showBlackHoleMarkers);
							}
						}
						else
						{
							if (ImGui::CollapsingHeader("Görünüm (galaksi)", ImGuiTreeNodeFlags_DefaultOpen))
							{
								const char* colorModes[] = { "Galaksiye göre", "Hıza göre" };
								int colorMode = static_cast<int>(galaxyRender.colorMode);
								if (ImGui::Combo("Renk", &colorMode, colorModes, IM_ARRAYSIZE(colorModes)))
									galaxyRender.colorMode = static_cast<Nebula::StarColorMode>(colorMode);
								ImGui::ColorEdit3(galaxyRender.colorMode == Nebula::StarColorMode::ByGalaxy ? "1. galaksi" : "Yavaş", galaxyRender.colorA, ImGuiColorEditFlags_NoInputs);
								ImGui::SameLine();
								ImGui::ColorEdit3(galaxyRender.colorMode == Nebula::StarColorMode::ByGalaxy ? "2. galaksi" : "Hızlı", galaxyRender.colorB, ImGuiColorEditFlags_NoInputs);
								if (galaxyRender.colorMode == Nebula::StarColorMode::BySpeed)
									ImGui::SliderFloat("Hız ölçeği", &galaxyRender.speedScale, 0.1f, 4.0f);
								ImGui::SliderFloat("Yıldız boyutu", &galaxyRender.starSizePx, 1.0f, 8.0f, "%.1f px");
								ImGui::SliderFloat("Parlaklık (HDR) ", &galaxyRender.brightness, 0.05f, 8.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
								ImGui::Checkbox("Kara delik işaretçisi", &galaxyRender.showBlackHoleMarkers);
								HelpMarker("Kara delik ışık yaymaz; halka yalnızca konumunu gösteren bir işaretçidir.");
							}
						}
						ImGui::End();
					};

					// Grafik ayarları: API, kenar yumuşatma, VSync, ışın izleme çözünürlüğü.
					auto drawGraphicsWindow = [&]() {
						if (!ImGui::Begin("Grafik ayarları", &windows.graphics))
						{
							ImGui::End();
							return;
						}
						ImGui::SeparatorText("Grafik API");
						ImGui::TextDisabled("%s", deviceDescription.c_str());
						const bool usingD3D = requestedBackend == "d3d11";
						if (ImGui::RadioButton("Direct3D 11", usingD3D) && !usingD3D) switchBackend = true;
						ImGui::SameLine();
						if (ImGui::RadioButton("OpenGL", !usingD3D) && usingD3D) switchBackend = true;
						HelpMarker("Geçişte pencere ve tüm GPU kaynakları yeni API ile yeniden oluşturulur. Sahne, kamera, efekt ayarları "
							"ve galaksi simülasyonunun durumu (GPU'dan okunup yeni API'ye yüklenerek) korunur. Seçim settings.json'a kaydedilir.");

						ImGui::SeparatorText("Görüntü");
						if (ImGui::Checkbox("Kenar yumuşatma (MSAA)", &settings.antialiasing))
						{
							renderer.SetAntiAliasingEnabled(settings.antialiasing);
							post.Resize(sceneWidth, sceneHeight, sceneSampleCount());
							SaveSettings(settingsPath, settings);
						}
						ImGui::SameLine();
						ImGui::TextDisabled("%ux", post.GetSampleCount());
						if (ImGui::Checkbox("VSync", &settings.vsync))
						{
							renderer.SetVSyncEnabled(settings.vsync);
							SaveSettings(settingsPath, settings);
						}
						ImGui::Text("Sahne: %u x %u   pencere: %u x %u", sceneWidth, sceneHeight, viewportWidth, viewportHeight);

						ImGui::SeparatorText("Işın izleme (kara delik)");
						ImGui::SliderFloat("Çözünürlük ölçeği", &rayTraceScale, 0.25f, 1.0f, "%.2f");
						HelpMarker("Işınlar bu oranda küçültülmüş bir hedefe izlenir ve ekrana doğrusal (bilinear) filtreyle büyütülür. "
							"Fizik değişmez; düşük değer daha hızlıdır ama görüntüyü yumuşatır.");
						if (demoScene == DemoScene::BlackHole)
							ImGui::TextDisabled("İzleme çözünürlüğü: %u x %u", blackHole.GetTraceWidth(), blackHole.GetTraceHeight());
						ImGui::End();
					};

					auto drawStatsWindow = [&]() {
						if (!ImGui::Begin("İstatistik", &windows.stats, ImGuiWindowFlags_AlwaysAutoResize))
						{
							ImGui::End();
							return;
						}
						ImGui::Text("%s  |  %.0f FPS  |  %.2f ms", backendName.c_str(), stats.fps, stats.fps > 0 ? 1000.0f / stats.fps : 0.0f);
						ImGui::PlotLines("##frametimes", stats.frameTimesMs.data(), static_cast<int>(stats.frameTimesMs.size()),
							static_cast<int>(stats.cursor), "kare süresi (ms)", 0.0f, 40.0f, ImVec2(300.0f * dpiScale, 42.0f * dpiScale));
						{
							const Nebula::RenderFrameStats& rs = renderer.GetLastFrameStats();
							ImGui::Text("Çizim çağrısı: %u   (mesh %u, tam ekran %u, prosedürel %u)", rs.DrawCalls(), rs.meshDraws, rs.fullscreenPasses, rs.proceduralDraws);
							ImGui::Text("Compute dispatch: %u   prosedürel köşe: %llu", rs.computeDispatches, static_cast<unsigned long long>(rs.proceduralVertices));
							ImGui::Text("Sahne çözünürlüğü: %u x %u", sceneWidth, sceneHeight);
						}
						ImGui::TextDisabled("%s", deviceDescription.c_str());
						if (!computeAvailable) ImGui::TextDisabled("Compute desteklenmiyor (OpenGL 4.3 gerekli).");
						ImGui::End();
					};

					auto drawShortcutsWindow = [&]() {
						ImGui::SetNextWindowSize(ImVec2(560.0f * dpiScale, 520.0f * dpiScale), ImGuiCond_FirstUseEver);
						if (!ImGui::Begin("Kısayollar", &windows.shortcuts))
						{
							ImGui::End();
							return;
						}
							ImGui::TextUnformatted(
								"Sahne penceresi (fare)\n"
								"  Sol tık: seç (sürüklemeden),  sol sürükle: yörüngede döndür\n"
								"  Sağ/orta sürükle: kaydır,  tekerlek: yakınlaş,  sağ tık: bağlam menüsü\n"
								"  Çift tık: seçili nesneye odaklan\n"
								"Düzenleyici: Q/W/E/R seç/taşı/döndür/ölçekle, L yerel/dünya ekseni,\n"
								"  oklar seçili nesneyi kaydır, M/N mesh değiştir\n"
								"Simülasyonlar: Boşluk duraklat, Enter yeniden başlat, R kamera\n"
								"Dosya bırakma: OBJ/glTF içe aktarılır, .nscene açılır, .cpp betik olarak eklenir");
							commands.DrawShortcutTable();
						ImGui::End();
					};

					if (uiVisible)
					{
						if (ImGui::BeginMainMenuBar())
						{
							if (ImGui::BeginMenu("Dosya"))
							{
								commands.MenuItem("project.manager");
								commands.MenuItem("project.visualStudio");
								commands.MenuItem("project.exportVs");
								ImGui::Separator();
								commands.MenuItem("file.new");
								commands.MenuItem("file.open");
								std::string recentToOpen;
								if (ImGui::BeginMenu(WithIcon(Icon::Recent, "Son açılanlar").c_str(), !recentScenes.empty()))
								{
									for (size_t i = 0; i < recentScenes.size(); ++i)
									{
										const std::string name = std::filesystem::u8path(recentScenes[i]).filename().u8string();
										char shortcut[8];
										std::snprintf(shortcut, sizeof(shortcut), "%zu", i + 1);
										if (ImGui::MenuItem((name + "##recent" + std::to_string(i)).c_str(), shortcut)) recentToOpen = recentScenes[i];
										ImGui::SetItemTooltip("%s", recentScenes[i].c_str());
									}
									ImGui::Separator();
									if (ImGui::MenuItem("Listeyi temizle"))
									{
										recentScenes.clear();
										SaveRecentScenes(recentScenes);
									}
									ImGui::EndMenu();
								}
								ImGui::Separator();
								commands.MenuItem("file.save");
								commands.MenuItem("file.saveAs");
								if (!scenePath.empty()) ImGui::TextDisabled("  %s", scenePath.c_str());
								ImGui::Separator();
								commands.MenuItem("file.import");
								commands.MenuItem("file.reloadModels");
								ImGui::Separator();
								commands.MenuItem("file.exit");
								ImGui::EndMenu();
								if (!recentToOpen.empty()) openSceneAt(recentToOpen); // liste dolaşılırken değiştirilmez
							}
							if (ImGui::BeginMenu("Düzen"))
							{
								commands.MenuItem("edit.undo");
								commands.MenuItem("edit.redo");
								if (demoScene == DemoScene::Editor)
									ImGui::TextDisabled("  Geçmiş: %zu geri, %zu ileri", history.UndoCount(), history.RedoCount());
								if (playSnapshot) ImGui::TextDisabled("  Oynatırken kapalı: Durdur sahneyi Oynat anına döndürür.");
								ImGui::Separator();
								commands.MenuItem("edit.duplicate");
								commands.MenuItem("edit.delete");
								commands.MenuItem("edit.focus");
								ImGui::Separator();
								commands.MenuItem("edit.palette");
								ImGui::EndMenu();
							}
							if (ImGui::BeginMenu("Sahne"))
							{
								commands.MenuItem("scene.editor");
								// Projedeki sahne dosyaları (Scenes/**/*.nscene): hiçbiri kodda üretilmez.
								ImGui::SeparatorText("Projedeki sahneler");
								std::string sceneToOpen;
								if (ImGui::IsWindowAppearing()) projectScenes = ProjectAssets::SceneFiles(Paths::ContentRoot());
								if (projectScenes.empty()) ImGui::TextDisabled("Scenes klasöründe sahne yok.");
								for (const std::string& file : projectScenes)
								{
									std::error_code ec;
									const bool isOpen = !scenePath.empty() && std::filesystem::equivalent(std::filesystem::u8path(file), std::filesystem::u8path(scenePath), ec) && !ec;
									if (ImGui::MenuItem(file.substr(7).c_str(), nullptr, isOpen)) sceneToOpen = file;
								}
								ImGui::EndMenu();
								if (!sceneToOpen.empty()) openSceneAt((Paths::ContentRoot() / std::filesystem::u8path(sceneToOpen)).u8string());
							}
							// Örnekler: GPU simülasyonları (açılışta hiçbiri yüklenmez)
							if (ImGui::BeginMenu("Örnekler"))
							{
								commands.MenuItem("scene.galaxy");
								commands.MenuItem("scene.blackhole");
								commands.MenuItem("scene.physical");
								commands.MenuItem("scene.waves");
								commands.MenuItem("scene.localgroup");
								ImGui::EndMenu();
							}
							if (ImGui::BeginMenu("Nesne", demoScene == DemoScene::Editor))
							{
								DrawCreateEntityMenuItems(editor);
								ImGui::Separator();
								commands.MenuItem("object.script");
								commands.MenuItem("edit.focus");
								commands.MenuItem("edit.duplicate");
								commands.MenuItem("edit.delete");
								ImGui::EndMenu();
							}
							if (ImGui::BeginMenu("Oyun", demoScene == DemoScene::Editor))
							{
								commands.MenuItem("play.toggle");
								commands.MenuItem("play.step");
								commands.MenuItem("play.stop");
								commands.MenuItem("game.developer");
								ImGui::Separator();
								commands.MenuItem("game.test");
								commands.MenuItem("game.playProject");
								commands.MenuItem("game.export");
								commands.MenuItem("window.project");
								ImGui::SeparatorText("Simülasyon modu");
								commands.MenuItem("mode.physics");
								ImGui::TextDisabled("    Hız-Verlet, kesin çarpışma anı, enerji/momentum hesabı");
								commands.MenuItem("mode.game");
								ImGui::TextDisabled("    Yarı örtük Euler, ardışık dürtüler, sürtünme (Catto 2006)");
								ImGui::EndMenu();
							}
							if (ImGui::BeginMenu("Kod"))
							{
								commands.MenuItem("code.build");
								commands.MenuItem("code.window");
								commands.MenuItem("code.console");
								ImGui::Separator();
								commands.MenuItem("code.new");
								commands.MenuItem("code.saveAll");
								commands.MenuItem("code.folder");
								ImGui::MenuItem("Kaydedince derle", nullptr, &scriptPanel.autoBuildOnSave);
								ImGui::Separator();
								commands.MenuItem("code.sdk");
								ImGui::TextDisabled("  %s", scriptPanel.StatusText().c_str());
								ImGui::TextDisabled("  %zu betik sınıfı yüklü, %zu çalışan örnek", scripts.Classes().size(), scripts.InstanceCount());
								ImGui::EndMenu();
							}
							if (ImGui::BeginMenu("Görünüm"))
							{
								commands.MenuItem("view.grid");
								commands.MenuItem("view.triangles");
								commands.MenuItem("view.mode");
								commands.MenuItem("view.ortho");
								commands.MenuItem("view.bloom");
								ImGui::Separator();
								commands.MenuItem("view.frame");
								commands.MenuItem("view.resetEffects");
								commands.MenuItem("view.ui");
								ImGui::EndMenu();
							}
							if (ImGui::BeginMenu("Pencere"))
							{
								commands.MenuItem("window.hierarchy");
								commands.MenuItem("window.inspector");
								commands.MenuItem("window.objects");
								commands.MenuItem("window.sceneSettings");
								commands.MenuItem("window.simulation");
								commands.MenuItem("window.effects");
								commands.MenuItem("window.graphics");
								commands.MenuItem("window.stats");
								commands.MenuItem("window.project");
								commands.MenuItem("code.window");
								commands.MenuItem("code.console");
								ImGui::Separator();
								commands.MenuItem("window.resetLayout");
								ImGui::EndMenu();
							}
							if (ImGui::BeginMenu("Yardım"))
							{
								commands.MenuItem("edit.palette");
								commands.MenuItem("help.shortcuts");
								commands.MenuItem("code.sdk");
								ImGui::Separator();
								commands.MenuItem("help.about");
								ImGui::EndMenu();
							}
							// Simülasyon modu: sahnenin fiziği kesin yöntemle mi (fizik modu) yoksa oyun motorlarının
							// yaklaşık yöntemleriyle mi (oyun modu) çözülecek. Sahnenin bir ayarıdır.
							{
								Nebula::SimulationMode& mode = editorScene.environment.mode;
								const bool physicsMode = mode == Nebula::SimulationMode::Physics;
								ImGui::PushStyleColor(ImGuiCol_Text, physicsMode ? ImVec4(0.55f, 0.85f, 1.0f, 1.0f) : ImVec4(1.0f, 0.75f, 0.35f, 1.0f));
								const bool open = ImGui::BeginMenu(physicsMode ? "Mod: Fizik" : "Mod: Oyun", demoScene == DemoScene::Editor);
								ImGui::PopStyleColor();
								if (open)
								{
									if (ImGui::MenuItem(Nebula::SimulationModeName(Nebula::SimulationMode::Physics), nullptr, physicsMode))
										mode = Nebula::SimulationMode::Physics;
									ImGui::TextDisabled("  Hız-Verlet, kesin çarpışma anı, Newton çarpma yasası,");
									ImGui::TextDisabled("  enerji ve momentum hesabı. Yaklaşık yöntem yok.");
									if (ImGui::MenuItem(Nebula::SimulationModeName(Nebula::SimulationMode::Game), nullptr, !physicsMode))
										mode = Nebula::SimulationMode::Game;
									ImGui::TextDisabled("  Yarı örtük Euler, ayrık çarpışma, ardışık dürtüler,");
									ImGui::TextDisabled("  konum düzeltme, sürtünme (Catto 2006). Hızlı ve kararlı.");
									ImGui::EndMenu();
								}
							}
								char status[220];
								std::snprintf(status, sizeof(status), "%s%s  |  %s  |  %s  |  %.0f FPS", scriptPanel.Busy() ? "Betikler derleniyor...  |  " : "",
									DemoSceneName(demoScene),
								demoScene == DemoScene::Editor ? (playSnapshot ? (physicsPlaying ? "Oynatılıyor" : "Duraklatıldı") : "Düzenleme") : "GPU",
								backendName.c_str(), stats.fps);
							const float statusWidth = ImGui::CalcTextSize(status).x;
							ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - statusWidth - 16.0f * dpiScale));
							ImGui::TextDisabled("%s", status);
							ImGui::EndMainMenuBar();
						}

						// ---- Kenetleme alanı (docking) ----
						// Varsayılan yerleşim (oyun motoru düzeni): ortada Sahne, solda Hiyerarşi + Özellikler, sağda Simülasyon /
						// Efekt ayarları ve Sahne ayarları / Grafik ayarları sekmeleri, altta İstatistik. ini dosyasında yerleşim
						// yoksa veya "Yerleşimi sıfırla" seçildiyse DockBuilder ile kurulur.
						const ImGuiID dockspaceId = ImGui::GetID("NebulaDockSpace");
						if (resetLayout || ImGui::DockBuilderGetNode(dockspaceId) == nullptr)
						{
							resetLayout = false;
							const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
							ImGui::DockBuilderRemoveNode(dockspaceId);
							ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
							ImGui::DockBuilderSetNodeSize(dockspaceId, mainViewport->WorkSize);
							ImGuiID center = dockspaceId;
							ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.19f, nullptr, &center);
							ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.30f, nullptr, &center);
							ImGuiID leftBottom = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.58f, nullptr, &left);
							ImGuiID rightBottom = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.45f, nullptr, &right);
							ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.27f, nullptr, &center);
							ImGui::DockBuilderDockWindow("Sahne", center);
							ImGui::DockBuilderDockWindow("Hiyerarşi", left);
							ImGui::DockBuilderDockWindow("Özellikler", leftBottom);
							ImGui::DockBuilderDockWindow("Simülasyon", right);
							ImGui::DockBuilderDockWindow("Efekt ayarları", right);
							ImGui::DockBuilderDockWindow("Sahne ayarları", rightBottom);
							ImGui::DockBuilderDockWindow("Grafik ayarları", rightBottom);
							ImGui::DockBuilderDockWindow("Nesne tarayıcı", bottom);
							ImGui::DockBuilderDockWindow("İstatistik", bottom);
							ImGui::DockBuilderDockWindow("Kısayollar", bottom);
							ImGui::DockBuilderDockWindow("###Konsol", bottom);
							ImGui::DockBuilderDockWindow("###Kod", center);
							ImGui::DockBuilderFinish(dockspaceId);
						}
						ImGui::DockSpaceOverViewport(dockspaceId, ImGui::GetMainViewport());

						if (windows.hierarchy) DrawHierarchyWindow(&windows.hierarchy, editor, simulationName);
						if (windows.inspector) DrawInspectorWindow(&windows.inspector, editor, simulationName);
						if (windows.objectBrowser && demoScene == DemoScene::Editor) objectBrowser.Draw(&windows.objectBrowser, editor, ObjectAssetDirectory);
						if (windows.simulation) drawSimulationWindow();
						if (windows.sceneSettings)
							DrawSceneSettingsWindow(&windows.sceneSettings, editorScene, camera, demoScene == DemoScene::Editor,
								[&]() { focusEntity(selection.entity); });
						if (windows.effects) drawEffectsWindow();
						if (windows.graphics) drawGraphicsWindow();
						if (windows.stats) drawStatsWindow();
						if (windows.shortcuts) drawShortcutsWindow();
						if (windows.code) scriptPanel.Draw(&windows.code, monoFont, dpiScale);
						if (windows.console) scriptPanel.DrawConsole(&windows.console, scripts, dpiScale);
						if (windows.project)
						{
							ProjectPanelContext projectContext;
							projectContext.window = window.GetHandle();
							projectContext.currentScenePath = scenePath;
							projectContext.playProject = [&]() { commands.Run("game.playProject"); };
							projectContext.testScene = [&]() { commands.Run("game.test"); };
							projectContext.openInVisualStudio = [&]() { commands.Run("project.visualStudio"); };
							projectContext.exportVisualStudio = [&]() { commands.Run("project.exportVs"); };
							projectPanel.Draw(&windows.project, projectContext);
						}
						if (windows.projectManager) projectManager.Draw(&windows.projectManager, window.GetHandle(), openProjectCommand);
						commands.DrawPalette(dpiScale);
						if (showAbout)
						{
							ImGui::OpenPopup("Hakkında");
							showAbout = false;
						}
						if (ImGui::BeginPopupModal("Hakkında", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
						{
							ImGui::TextUnformatted("NebulaGraphicLib düzenleyicisi");
							ImGui::TextDisabled("Grafik: %s  |  %s", backendName.c_str(), deviceDescription.c_str());
							ImGui::Separator();
							ImGui::TextUnformatted("Fizik modu: kesin yöntemler (Hız-Verlet, kesin çarpışma anı).\n"
								"Oyun modu: oyun motorlarının yaklaşık yöntemleri (Catto 2006).\n"
								"Betikler: C++17, MSVC ile DLL; sıcak yükleme.\n"
								"Modeller: Wavefront OBJ, glTF 2.0 (cgltf, MIT lisansı).\n"
								"Arayüz: Dear ImGui (docking), ImGuizmo.");
							ImGui::Spacing();
							if (ImGui::Button("Kapat", ImVec2(120.0f * dpiScale, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
							ImGui::EndPopup();
						}

						// ---- Sahne penceresi (viewport) ----
						// Sahne, pencerenin görüntü alanı boyutunda ekran dışı bir hedefe çizilir ve burada gösterilir (Hazel/Unity düzeni).
						ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
						const bool sceneWindowOpen = ImGui::Begin("Sahne", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse);
						ImGui::PopStyleVar();
						viewportUi.hovered = false;
						viewportUi.gizmoBusy = false;
						if (sceneWindowOpen)
						{
							// Araç çubuğu: Oynat / Duraklat / Adım / Durdur, simülasyon modu, gizmo işlemi ve ekseni.
							// İmleç sekme çubuğunun altından başlar; mutlak konum (6, 4) çubuğun arkasında kalırdı.
							ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + 6.0f * dpiScale, ImGui::GetCursorPosY() + 4.0f * dpiScale));
							ImGui::BeginGroup();
							if (demoScene == DemoScene::Editor)
							{
								const bool inPlay = playSnapshot.has_value();
								ImGui::PushStyleColor(ImGuiCol_Button, physicsPlaying ? ImVec4(0.55f, 0.35f, 0.0f, 0.9f) : ImVec4(0.0f, 0.45f, 0.20f, 0.9f));
								if (ImGui::Button(physicsPlaying ? "Duraklat" : "Oynat")) applyPlayAction(physicsPlaying ? PlayAction::Pause : PlayAction::Play);
								ImGui::PopStyleColor();
								ImGui::SetItemTooltip("Boşluk. Oynat: sahne saklanır ve fizik çalışır; Durdur saklanan hali geri yükler.");
								ImGui::SameLine();
								ImGui::BeginDisabled(physicsPlaying);
								if (ImGui::Button("Adım")) applyPlayAction(PlayAction::StepOnce);
								ImGui::EndDisabled();
								ImGui::SameLine();
								ImGui::BeginDisabled(!inPlay);
								if (ImGui::Button("Durdur")) applyPlayAction(PlayAction::Stop);
								ImGui::EndDisabled();
								ImGui::SameLine();
								const bool physicsMode = environment.mode == Nebula::SimulationMode::Physics;
								ImGui::TextColored(physicsMode ? ImVec4(0.55f, 0.85f, 1.0f, 1.0f) : ImVec4(1.0f, 0.75f, 0.35f, 1.0f), "%s",
									physicsMode ? "| Fizik modu" : "| Oyun modu (yaklaşık)");
								ImGui::SameLine();
								ImGui::TextDisabled("|");
								struct GizmoButton { const char* label; bool visible; ImGuizmo::OPERATION op; const char* tip; };
								const GizmoButton gizmoButtons[] = {
									{ "Seç", false, ImGuizmo::TRANSLATE, "Q: yalnızca seçim (tutamaç yok)" },
									{ "Taşı", true, ImGuizmo::TRANSLATE, "W: taşıma tutamacı" },
									{ "Döndür", true, ImGuizmo::ROTATE, "E: döndürme tutamacı" },
									{ "Ölçekle", true, ImGuizmo::SCALE, "R: ölçekleme tutamacı" } };
								for (const GizmoButton& b : gizmoButtons)
								{
									ImGui::SameLine();
									const bool active = b.visible ? (viewportUi.gizmoVisible && viewportUi.operation == b.op) : !viewportUi.gizmoVisible;
									if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
									if (ImGui::Button(b.label)) { viewportUi.gizmoVisible = b.visible; viewportUi.operation = b.op; }
									if (active) ImGui::PopStyleColor();
									ImGui::SetItemTooltip("%s", b.tip);
								}
								ImGui::SameLine();
								if (ImGui::Button(viewportUi.space == ImGuizmo::LOCAL ? "Yerel" : "Dünya"))
									viewportUi.space = viewportUi.space == ImGuizmo::LOCAL ? ImGuizmo::WORLD : ImGuizmo::LOCAL;
								ImGui::SetItemTooltip("L: tutamaç eksenleri nesnenin yerel ekseni mi, dünya ekseni mi");
								ImGui::SameLine();
								ImGui::Checkbox("Adımlı", &viewportUi.snap);
								ImGui::SetItemTooltip("Ctrl basılıyken de: 0,5 m / 15° / 0,1 adımlarla");
							}
							else
							{
								ImGui::TextDisabled("%s  (GPU simülasyonu)", DemoSceneName(demoScene));
							}
							ImGui::EndGroup();
							ImGui::SetCursorPosX(0.0f);
							ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f * dpiScale);

							const ImVec2 avail = ImGui::GetContentRegionAvail();
							viewportUi.position = ImGui::GetCursorScreenPos();
							viewportUi.size = ImVec2(std::max(avail.x, 1.0f), std::max(avail.y, 1.0f));
							const uint64_t texture = sceneOutput ? renderer.GetRenderTargetUITexture(sceneOutput) : 0;
							if (texture != 0)
							{
								// OpenGL'de dokunun ilk satırı görüntünün altıdır: v koordinatı çevrilir.
								const bool bottomUp = renderer.IsRenderTargetBottomUp();
								ImGui::Image(ImTextureRef(static_cast<ImTextureID>(texture)), viewportUi.size, ImVec2(0.0f, bottomUp ? 1.0f : 0.0f),
									ImVec2(1.0f, bottomUp ? 0.0f : 1.0f));
							}
							else
							{
								ImGui::Dummy(viewportUi.size);
							}
							viewportUi.hovered = ImGui::IsItemHovered();
							if (demoScene == DemoScene::Editor && ImGui::BeginDragDropTarget())
							{
								if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("NEBULA_OBJECT_ASSET"))
								{
									const std::string id(static_cast<const char*>(payload->Data));
									const Nebula::ObjectAsset* asset = objectAssets.Find(id);
									const float aspect = viewportUi.size.x / viewportUi.size.y;
									const float ndcX = (io.MousePos.x - viewportUi.position.x) / viewportUi.size.x * 2.0f - 1.0f;
									const float ndcY = 1.0f - (io.MousePos.y - viewportUi.position.y) / viewportUi.size.y * 2.0f;
									Vec3 ground;
									if (asset && ScreenToHorizontalPlane(camera.Projection(aspect, editorSceneRadius()) * camera.View(), ndcX, ndcY, 0.0f, ground))
									{
										EditorContext dropContext{ editorScene, selection, primitives, fx, focusEntity };
										dropContext.physicalMaterials = &Nebula::PhysicalMaterialDatabase::BuiltIn();
										dropContext.meshVolume = meshVolume;
										dropContext.spawnOffset = { ground.x, 0.0f, ground.z };
										InstantiateObject(dropContext, *asset);
									}
								}
								ImGui::EndDragDropTarget();
							}

							if (demoScene == DemoScene::Editor)
							{
								const float viewAspect = viewportUi.size.x / viewportUi.size.y;
								// Kameraya göreli (çizimle aynı): büyük koordinatlarda tutamaç ve seçim titremez.
								const DVec3 viewOrigin = camera.EyeWorld();
								const Mat4 view = camera.RelativeView();
								const Mat4 projection = camera.Projection(viewAspect, editorSceneRadius());

								// Dönüştürme tutamacı (ImGuizmo, ImGui çizim listesiyle çizer: iki grafik API'sinde aynıdır).
								// Matrisler sütun-öncelikli ve OpenGL clip kuralında: ImGuizmo'nun beklediği düzen.
								Nebula::Entity* sel = editorScene.Find(selection.entity);
								if (sel && viewportUi.gizmoVisible && uiVisible)
								{
									ImGuizmo::SetOrthographic(camera.orthographic);
									ImGuizmo::SetDrawlist();
									ImGuizmo::SetRect(viewportUi.position.x, viewportUi.position.y, viewportUi.size.x, viewportUi.size.y);
									Mat4 model = TransformMatrix(sel->transform, viewOrigin);
									const float translateSnap[3] = { 0.5f, 0.5f, 0.5f }, rotateSnap[3] = { 15.0f, 15.0f, 15.0f }, scaleSnap[3] = { 0.1f, 0.1f, 0.1f };
									const ImGuizmo::OPERATION op = viewportUi.operation;
									const float* snapValues = (io.KeyCtrl || viewportUi.snap)
										? (op == ImGuizmo::ROTATE ? rotateSnap : (op == ImGuizmo::SCALE ? scaleSnap : translateSnap)) : nullptr;
									const ImGuizmo::MODE space = op == ImGuizmo::SCALE ? ImGuizmo::LOCAL : viewportUi.space;
									if (ImGuizmo::Manipulate(view.m, projection.m, op, space, model.m, nullptr, snapValues))
									{
										// Model = T · Rz · Ry · Rx · S; ayrıştırma aynı sırayı kullanır. Yalnızca etkin işlemin bileşeni
										// yazılır: Euler açılarının eşdeğer başka bir üçlüye dönüşmesi önlenir.
										float t[3], r[3], s[3];
										ImGuizmo::DecomposeMatrixToComponents(model.m, t, r, s);
										if (op == ImGuizmo::TRANSLATE) sel->transform.position = viewOrigin + DVec3(Vec3{ t[0], t[1], t[2] });
										else if (op == ImGuizmo::ROTATE) sel->transform.rotationDeg = { r[0], r[1], r[2] };
										else sel->transform.scale = { s[0], s[1], s[2] };
									}
									viewportUi.gizmoBusy = ImGuizmo::IsOver() || ImGuizmo::IsUsing();
								}

								if (playSnapshot && Nebula::GameplaySystem::HasGameplay(editorScene))
									drawGameHud(ImGui::GetWindowDrawList(), viewportUi.position, viewportUi.size);

								// Fareyle seçme: sürüklemeden bırakılan sol tık (sürükleme kamerayı döndürür).
								const float clickSlop = 4.0f * dpiScale;
								if (viewportUi.hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !viewportUi.gizmoBusy &&
									io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] <= clickSlop * clickSlop)
								{
									const float ndcX = (io.MousePos.x - viewportUi.position.x) / viewportUi.size.x * 2.0f - 1.0f;
									const float ndcY = 1.0f - (io.MousePos.y - viewportUi.position.y) / viewportUi.size.y * 2.0f;
										selection.entity = PickEntity(editorScene, primitives, projection * view, viewOrigin, ndcX, ndcY, fx.creaseAngle);
									}
									// Bağlam menüsü: sürüklemeden bırakılan sağ tık (sağ sürükleme kamerayı kaydırır). Altındaki nesne seçilir.
									if (viewportUi.hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right) &&
										io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] <= clickSlop * clickSlop)
									{
										const float ndcX = (io.MousePos.x - viewportUi.position.x) / viewportUi.size.x * 2.0f - 1.0f;
										const float ndcY = 1.0f - (io.MousePos.y - viewportUi.position.y) / viewportUi.size.y * 2.0f;
										const Nebula::EntityId hit = PickEntity(editorScene, primitives, projection * view, viewOrigin, ndcX, ndcY, fx.creaseAngle);
										if (hit != Nebula::InvalidEntity) selection.entity = hit;
										ImGui::OpenPopup("##viewportContext");
									}
									if (ImGui::BeginPopup("##viewportContext"))
									{
										if (const Nebula::Entity* picked = editorScene.Find(selection.entity))
										{
											ImGui::TextDisabled("%s", picked->name.c_str());
											commands.MenuItem("edit.focus");
											commands.MenuItem("edit.duplicate");
											commands.MenuItem("edit.delete");
											commands.MenuItem("object.script");
											ImGui::Separator();
										}
										if (ImGui::BeginMenu(WithIcon(Icon::Add, "Oluştur").c_str()))
										{
											DrawCreateEntityMenuItems(editor);
											ImGui::EndMenu();
										}
										commands.MenuItem("file.import");
										ImGui::Separator();
										commands.MenuItem("play.toggle");
										commands.MenuItem("view.frame");
										commands.MenuItem("view.grid");
										ImGui::EndPopup();
									}
}
						}
						ImGui::End();
					}
					else
					{
						ImGui::SetNextWindowPos(ImVec2(10.0f * dpiScale, 10.0f * dpiScale));
						ImGui::SetNextWindowBgAlpha(0.35f);
						ImGui::Begin("##hint", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
							ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
						if (demoScene == DemoScene::BlackHole)
							ImGui::Text("Kara delik  |  r = %.1f M  |  %.0f FPS  |  F1: panel", camera.distance, stats.fps);
						else if (demoScene == DemoScene::GravitationalWaves)
							ImGui::Text("Kütleçekim dalgası  |  t = %.0f M  |  a = %.2f M  |  %.0f FPS  |  F1: panel", gravitationalWaves.GetTime(),
								gravitationalWaves.Separation(gravitationalWaves.GetTime()), stats.fps);
						else if (demoScene == DemoScene::Galaxy)
							ImGui::Text("Galaksi çarpışması  |  %u parçacık  |  t = %.2f  |  %.0f FPS  |  F1: panel",
								galaxy.GetParticleCount(), galaxy.GetSimulationTime(), stats.fps);
						else if (demoScene == DemoScene::LocalGroup)
							ImGui::Text("Yerel Küme  |  %u parçacık  |  t = %.3f milyar yıl  |  %.0f FPS  |  F1: panel",
								galaxy.GetParticleCount(), galaxy.GetSimulationTime() * galaxyStates[2].localGroup.units.TimeMyr() * 1e-3, stats.fps);
						else if (demoScene == DemoScene::PhysicalGalaxy)
							ImGui::Text("Galaksi (fiziksel)  |  %u parçacık  |  t = %.1f milyon yıl  |  %.0f FPS  |  F1: panel",
								galaxy.GetParticleCount(), galaxy.GetSimulationTime() * physicalUnits.TimeMyr(), stats.fps);
						else
							ImGui::Text("%s  |  %zu nesne  |  %.0f FPS  |  fizik: %s  |  F1: arayüz", editorScene.name.c_str(), editorScene.Entities().size(),
								stats.fps, physicsPlaying ? "oynatılıyor" : "durdu");
						ImGui::End();
						if (demoScene == DemoScene::Editor && playSnapshot && Nebula::GameplaySystem::HasGameplay(editorScene))
							drawGameHud(ImGui::GetForegroundDrawList(), ImVec2(0.0f, 40.0f * dpiScale), ImVec2(io.DisplaySize.x, io.DisplaySize.y - 40.0f * dpiScale));
					}

					// Geri al geçmişi: düzenleme durulunca (sürükleme, yazma, gizmo, ok tuşu bitince) sahne değiştiyse
					// tek adım olarak kaydedilir. Oynatırken kaydedilmez.
					if (demoScene == DemoScene::Editor && !playSnapshot)
					{
						const bool busy = ImGui::IsAnyItemActive() || ImGuizmo::IsUsing() || ImGui::IsMouseDown(ImGuiMouseButton_Left) ||
							ImGui::IsKeyDown(ImGuiKey_UpArrow) || ImGui::IsKeyDown(ImGuiKey_DownArrow) ||
							ImGui::IsKeyDown(ImGuiKey_LeftArrow) || ImGui::IsKeyDown(ImGuiKey_RightArrow);
						if (!busy) history.Capture(editorScene);
					}

					// ---------------- Sahne çizimi ----------------
					// Arayüz açıkken sahne, Sahne penceresinin görüntü alanı çözünürlüğünde ekran dışı hedefe çizilir;
					// kapalıyken (F1) doğrudan pencerenin tamamına.
					{
						const bool panelKnown = uiVisible && viewportUi.size.x >= 8.0f && viewportUi.size.y >= 8.0f; // ilk karede boyut henüz yok
						const uint32_t wantWidth = panelKnown ? static_cast<uint32_t>(viewportUi.size.x) : viewportWidth;
						const uint32_t wantHeight = panelKnown ? static_cast<uint32_t>(viewportUi.size.y) : viewportHeight;
						if (wantWidth != sceneWidth || wantHeight != sceneHeight)
						{
							sceneWidth = wantWidth;
							sceneHeight = wantHeight;
							post.Resize(sceneWidth, sceneHeight, sceneSampleCount());
						}
						if (uiVisible) ensureSceneOutput();
					}
					const float aspect = static_cast<float>(sceneWidth) / static_cast<float>(std::max(1u, sceneHeight));
					const float sceneRadius = demoScene == DemoScene::Editor ? editorSceneRadius() : 1.0f;

					const FrameContext frame = SceneView::MakeFrame(camera, aspect, sceneRadius, time, environment.background,
						static_cast<float>(std::max(1u, sceneHeight)));

					const float clearLinear[4] = { SrgbToLinear(environment.background[0]), SrgbToLinear(environment.background[1]),
						SrgbToLinear(environment.background[2]), 1.0f };
					if (demoScene == DemoScene::BlackHole)
					{
						const Vec3 eyePosition = camera.Eye();
						const Vec3 forward = camera.Forward();
						const Vec3 right = Normalize(Cross(forward, Vec3{ 0, 1, 0 }));
						const Vec3 up = Cross(right, forward);
						Nebula::BlackHoleCamera bh;
						const Vec3* vectors[] = { &eyePosition, &right, &up, &forward };
						float* targets[] = { bh.position, bh.right, bh.up, bh.forward };
						for (int k = 0; k < 4; ++k)
						{
							targets[k][0] = vectors[k]->x; targets[k][1] = vectors[k]->y; targets[k][2] = vectors[k]->z;
						}
						bh.tanHalfFov = std::tan(camera.fovDeg * DegToRad * 0.5f);
						bh.aspect = aspect;
						blackHole.Trace(bh, blackHoleSettings, sceneWidth, sceneHeight, rayTraceScale);
					}

					// PBR gölge geçişi kendi derinlik hedefine çizer; sahne (HDR) hedefi bağlanmadan önce yapılır.
					const bool meshScene = demoScene != DemoScene::BlackHole && demoScene != DemoScene::GravitationalWaves && !IsGalaxyScene(demoScene);
					SceneViewParams viewParams;
					viewParams.scene = &editorScene;
					viewParams.primitives = &primitives;
					viewParams.clouds = Nebula::Pbr::ParseCloudMode(projectPanel.Project().defaults.clouds);
					viewParams.fx = &fx;
					viewParams.camera = &camera;
					viewParams.frame = frame;
					viewParams.dpiScale = dpiScale;
					viewParams.simulationTime = sceneRuntime.physics.GetDiagnostics().time;
					viewParams.pilot = &sceneRuntime.pilot;
					// Seçili hedef (Orbital/OrbitSelection.h): Oynat'ta pilot hedefi ya da kameranın izlediği nesne, düzenlemede
					// seçili nesne.
					viewParams.selectedTarget = playSnapshot ? Nebula::OrbitSelection::Selected(sceneRuntime.pilot.target, camera.followId)
						: selection.entity;
					viewParams.orbitLinesOnHud = playSnapshot.has_value() && Nebula::GameplaySystem::HasGameplay(editorScene);   // Oynat'ta göstergede (drawGameHud), düzenlemede sahnede
					postSettings.autoExposure = meshScene && editorScene.environment.autoExposure;
					if (meshScene) postSettings.incidentIlluminance = float(IncidentIlluminance(editorScene, camera.EyeWorld()));   // uzayda gelen ışık ölçümü
					postSettings.exposureKey = editorScene.environment.exposureKey; postSettings.exposureCenterWeighted = editorScene.environment.exposureCenterWeighted; postSettings.exposureCenterSigma = editorScene.environment.exposureCenterSigma; postSettings.exposureLowPercent = editorScene.environment.exposureLowPercent; postSettings.exposureHighPercent = editorScene.environment.exposureHighPercent;
					postSettings.deltaTime = dt;
					sceneView.Pbr().SetExposure(post.Exposure(postSettings));
					if (meshScene && demoScene == DemoScene::Editor && physicsPlaying && sceneView.Pbr().Textures())
					{
						CabinDisplayInput cd;
						cd.scene = &editorScene; cd.combat = &sceneRuntime.combat; cd.encounter = &sceneRuntime.encounter;
						cd.player = sceneRuntime.pilot.vehicle; cd.target = sceneRuntime.pilot.target;
						cd.time = sceneRuntime.physics.GetDiagnostics().time;
						cd.flightAssist = sceneRuntime.flightAssist;
						cabinDisplays.Update(renderer, *sceneView.Pbr().Textures(), cd);
					}
					if (meshScene) sceneView.Prepare(renderer, viewParams);

					post.BeginScene(clearLinear);

					if (demoScene == DemoScene::BlackHole)
					{
						blackHole.Composite();
					}
					else if (demoScene == DemoScene::GravitationalWaves)
					{
						gravitationalWaves.Step(gravitationalWaveStep);
						const Mat4 waveViewProjection = camera.Projection(aspect, gravitationalWaveRender.latticeHalfSize * 8.0f) * camera.View();
						gravitationalWaves.Draw(waveViewProjection.m, sceneWidth, sceneHeight, camera.distance, gravitationalWaveRender);
					}
					else if (IsGalaxyScene(demoScene))
					{
						galaxy.Step(galaxyStep);
						const Mat4 galaxyViewProjection = camera.Projection(aspect, galaxy.GetSceneRadius() * 3.0f) * camera.View();
						galaxy.Draw(galaxyViewProjection.m, sceneWidth, sceneHeight, galaxyRender);
					}
					else
					{
						// PBR → ızgara → PBR dışı görünüm modları → yörünge izleri (Runtime/Rendering/SceneView).
						sceneView.Draw(renderer, viewParams);

						// Seçili nesnenin eksenleri
						const Nebula::Entity* selected = editorScene.Find(selection.entity);
						if (environment.showSelectionAxes && selected && selected->active && uiVisible && !viewportUi.gizmoVisible)
						{
							const float radius = entityRadius(*selected);
							static const float red[4] = { 1.0f, 0.25f, 0.3f, 1.0f };
							static const float green[4] = { 0.3f, 1.0f, 0.35f, 1.0f };
							static const float blue[4] = { 0.3f, 0.5f, 1.0f, 1.0f };
							const std::pair<std::shared_ptr<Nebula::Mesh>, const float*> axes[] = { { axisX, red }, { axisY, green }, { axisZ, blue } };
							for (const auto& [mesh, color] : axes)
							{
								DrawParams p;
								p.model = Mat4::Translation(ToFloat(selected->transform.position - frame.origin)) * Mat4::Scale({ radius, radius, radius });
								p.colorA = color;
								p.alpha = 0.8f;
								renderer.Submit(mesh, material, BuildConstants(frame, p), { Nebula::DepthMode::Disabled, Nebula::BlendMode::Alpha, false });
							}
						}
					}

							renderer.Flush();
							Nebula::PostProcessSettings finish = postSettings;   // sahnenin pozlama dengelemesi panel değerinin üstüne biner
							if (meshScene) finish.exposure *= std::exp2(editorScene.environment.exposureCompensationEV);
							post.Finish(finish, uiVisible ? sceneOutput : nullptr);
							if (IsGalaxyScene(demoScene) && galaxy.IsReady())
							{
								const Mat4 markerViewProjection = camera.Projection(aspect, galaxy.GetSceneRadius() * 3.0f) * camera.View();
								galaxy.DrawMarkers(markerViewProjection.m, sceneWidth, sceneHeight, galaxyRender);
								renderer.Flush();
							}
							if (uiVisible)
							{
								// Arayüz pencereyi kaplar; sahne kendi hedefinde. Pencere tamponu UI'dan önce temizlenir.
								const float uiClear[4] = { 0.02f, 0.025f, 0.03f, 1.0f };
								renderer.BeginRenderPass(nullptr, uiClear, true);
							}
							DrawKeyHelpWindow(keyHelp, dpiScale);   // F1: tuş düzeni
							ui.Render();
							renderer.EndFrame();
							retiredSceneOutput.reset(); // kare gönderildi; eski görüntü hedefi artık kullanılmıyor

#if defined(_WIN32)
							titleTimer += dt;
							if (titleTimer >= 0.5f)
							{
								titleTimer = 0.0f;
								std::ostringstream title;
								if (projectPanel.HasProject()) title << projectPanel.Project().name << "  |  ";
								title << settings.title << (history.IsDirty() ? " *" : "") << "  |  " << backendName << "  |  " << static_cast<int>(stats.fps + 0.5f) << " FPS";
								window.SetTitle(title.str());
							}
#endif
							if (switchBackend) break;
						}

						if (switchBackend)
						{
							for (int g = 0; g < 3; ++g) // simülasyonlar yeni API'de kaldığı yerden sürer
								if (galaxies[g].IsReady()) galaxyStates[g].snapshot = galaxies[g].Capture();
#if defined(_WIN32)
							window.GetPosition(windowX, windowY);
							windowWidth = viewportWidth;
							windowHeight = viewportHeight;
#endif
						}

						primitives.Clear();
						for (Nebula::NBodySimulation& sim : galaxies) sim.Shutdown();
						blackHole.Shutdown();
						gravitationalWaves.Shutdown();
						gpuCompute.Release();
						sceneView.Shutdown();
						post.Shutdown();
					}

			ui.Shutdown();
			renderer.Shutdown();

			if (switchBackend)
			{
				requestedBackend = requestedBackend == "d3d11" ? "opengl" : "d3d11";
				settings.backend = requestedBackend;
				SaveSettings(settingsPath, settings);
				std::cout << "[Renderer] Backend degisiyor: " << requestedBackend << "\n";
			}
		} while (switchBackend);
		scripts.StopAll(&editorScene); // OnDestroy, betik DLL'i boşaltılmadan önce

		std::cout << "Viewer kapandi (" << requestedBackend << ").\n";
		return 0;
	}
	catch (const std::exception& e)
	{
		std::cerr << "[Hata] " << e.what() << "\n";
#if defined(_WIN32)
		MessageBoxA(nullptr, e.what(), "Nebula Graphic Lib - Hata", MB_ICONERROR | MB_OK);
#endif
		return 1;
	}
}
