#include "../Engine/Graphics/Backends/DirectX11/DirectX11Backend.h"
#include "../Engine/Graphics/Backends/OpenGL/OpenGLBackend.h"
#include "../Engine/Graphics/Renderer/Renderer.h"
#include "../Engine/Graphics/PostProcess/PostProcessChain.h"
#include "../Engine/Simulation/NBodySimulation.h"
#include "../Engine/Simulation/BlackHoleRenderer.h"
#include "../Engine/Simulation/GravitationalWaves.h"

#include "ImGuiLayer.h"
#include "PrimitiveSystem.h"
#include "ViewerMath.h"
#include "ViewerShaders.h"

#include "imgui.h"
#include "imgui_impl_win32.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
#endif

using NebulaApp::Mat4;
using NebulaApp::Vec3;

namespace
{
	constexpr float Pi = 3.14159265358979323846f;
	constexpr float DegToRad = Pi / 180.0f;
	constexpr float MoveSpeedUnitsPerSecond = 1.8f;
	constexpr float RotationSpeedDegreesPerSecond = 90.0f;

	// ------------------------------------------------------------------
	// Ayarlar (settings.json)
	// ------------------------------------------------------------------
	struct AppSettings
	{
		uint32_t width = 1280;
		uint32_t height = 720;
		bool antialiasing = true;
		bool vsync = true;
		std::string backend = "opengl";
		std::string title = "Nebula Graphic Lib - Wireframe Viewer";
	};

#if defined(_WIN32)
	constexpr const char* OsDefaultBackend = "d3d11";
#else
	constexpr const char* OsDefaultBackend = "opengl";
#endif

	std::string ToLower(std::string text)
	{
		std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
			return static_cast<char>(std::tolower(c));
			});
		return text;
	}

	std::string ReadTextFile(const std::filesystem::path& file)
	{
		std::ifstream stream(file);
		if (!stream)
		{
			return {};
		}
		std::ostringstream buffer;
		buffer << stream.rdbuf();
		return buffer.str();
	}

	std::string ExtractJsonValue(const std::string& json, const std::string& key)
	{
		const std::string token = "\"" + key + "\"";
		const size_t keyPos = json.find(token);
		if (keyPos == std::string::npos) return {};
		const size_t colonPos = json.find(':', keyPos + token.size());
		if (colonPos == std::string::npos) return {};
		size_t start = colonPos + 1;
		while (start < json.size() && std::isspace(static_cast<unsigned char>(json[start]))) ++start;
		if (start >= json.size()) return {};

		if (json[start] == '"')
		{
			const size_t end = json.find('"', start + 1);
			if (end == std::string::npos) return {};
			return json.substr(start + 1, end - start - 1);
		}

		size_t end = start;
		while (end < json.size() && json[end] != ',' && json[end] != '}' && !std::isspace(static_cast<unsigned char>(json[end]))) ++end;
		return json.substr(start, end - start);
	}

	bool TryParseUInt(const std::string& value, uint32_t minValue, uint32_t& outValue)
	{
		try
		{
			const int parsed = std::stoi(value);
			outValue = static_cast<uint32_t>(std::max<int>(static_cast<int>(minValue), parsed));
			return true;
		}
		catch (...)
		{
			return false;
		}
	}

	bool TryParseBool(const std::string& raw, bool& out)
	{
		const std::string value = ToLower(raw);
		if (value == "true" || value == "false")
		{
			out = value == "true";
			return true;
		}
		return false;
	}

	bool IsBackendSupportedOnPlatform(const std::string& backend)
	{
#if defined(_WIN32)
		return backend == "d3d11" || backend == "opengl";
#else
		return backend == "opengl";
#endif
	}

	std::string GetBackendDisplayName(const std::string& backend)
	{
		if (backend == "d3d11") return "Direct3D 11";
		if (backend == "opengl") return "OpenGL";
		return "Unknown";
	}

	void SaveSettings(const std::filesystem::path& file, const AppSettings& settings)
	{
		std::ofstream stream(file);
		stream << "{\n"
			<< "  \"resolution\": {\n"
			<< "    \"width\": " << settings.width << ",\n"
			<< "    \"height\": " << settings.height << "\n"
			<< "  },\n"
			<< "  \"antialiasing\": " << (settings.antialiasing ? "true" : "false") << ",\n"
			<< "  \"vsync\": " << (settings.vsync ? "true" : "false") << ",\n"
			<< "  \"backend\": \"" << settings.backend << "\",\n"
			<< "  \"title\": \"" << settings.title << "\"\n"
			<< "}\n";
	}

	AppSettings LoadSettings(const std::filesystem::path& file)
	{
		AppSettings settings;
		bool shouldRewrite = false;

		const std::string json = ReadTextFile(file);
		if (json.empty())
		{
			settings.backend = OsDefaultBackend;
			SaveSettings(file, settings);
			std::cout << "[Settings] settings.json bulunamadi/gecersiz, varsayilan olusturuldu.\n";
			return settings;
		}

		const std::string width = ExtractJsonValue(json, "width");
		const std::string height = ExtractJsonValue(json, "height");
		const std::string antialiasing = ExtractJsonValue(json, "antialiasing");
		const std::string vsync = ExtractJsonValue(json, "vsync");
		const std::string backend = ToLower(ExtractJsonValue(json, "backend"));
		const std::string title = ExtractJsonValue(json, "title");

		uint32_t parsed = 0;
		if (!width.empty()) { if (TryParseUInt(width, 320, parsed)) settings.width = parsed; else shouldRewrite = true; }
		if (!height.empty()) { if (TryParseUInt(height, 240, parsed)) settings.height = parsed; else shouldRewrite = true; }
		if (!antialiasing.empty() && !TryParseBool(antialiasing, settings.antialiasing)) shouldRewrite = true;
		if (vsync.empty()) shouldRewrite = true; // yeni anahtar: dosyaya eklensin
		else if (!TryParseBool(vsync, settings.vsync)) shouldRewrite = true;
		if (!backend.empty()) settings.backend = backend;
		if (!title.empty()) settings.title = title;

		if (!IsBackendSupportedOnPlatform(settings.backend))
		{
			std::cout << "[Settings] Secilen backend desteklenmiyor: " << settings.backend
				<< ". Varsayilan backend kullanilacak: " << OsDefaultBackend << "\n";
			settings.backend = OsDefaultBackend;
			shouldRewrite = true;
		}

		if (shouldRewrite)
		{
			SaveSettings(file, settings);
			std::cout << "[Settings] Ayar dosyasi guncellendi.\n";
		}
		return settings;
	}

	// ------------------------------------------------------------------
	// Pencere
	// ------------------------------------------------------------------
#if defined(_WIN32)
	struct WindowEvents
	{
		uint32_t pendingWidth = 0;
		uint32_t pendingHeight = 0;
		bool resizePending = false;
		bool suppressQuit = false; // backend geçişinde pencere kapatılırken uygulama sonlanmasın
	};
	WindowEvents g_windowEvents;

	LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
	{
		if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam))
		{
			return 1;
		}

		switch (message)
		{
		case WM_SIZE:
			if (wParam != SIZE_MINIMIZED)
			{
				g_windowEvents.pendingWidth = LOWORD(lParam);
				g_windowEvents.pendingHeight = HIWORD(lParam);
				g_windowEvents.resizePending = true;
			}
			return 0;
		case WM_SYSCOMMAND:
			if ((wParam & 0xFFF0) == SC_KEYMENU) return 0; // Alt tuşu menüyü açıp döngüyü dondurmasın
			break;
		case WM_CLOSE:
			DestroyWindow(window);
			return 0;
		case WM_DESTROY:
			if (!g_windowEvents.suppressQuit) PostQuitMessage(0);
			return 0;
		default:
			break;
		}
		return DefWindowProcW(window, message, wParam, lParam);
	}

	class ExampleWindow
	{
	public:
		ExampleWindow(uint32_t width, uint32_t height, const std::wstring& initialTitle, int x = CW_USEDEFAULT, int y = CW_USEDEFAULT)
		{
			const HINSTANCE instance = GetModuleHandleW(nullptr);
			WNDCLASSEXW wc{};
			wc.cbSize = sizeof(wc);
			wc.style = CS_OWNDC; // OpenGL için kalıcı DC
			wc.lpfnWndProc = WindowProcedure;
			wc.hInstance = instance;
			wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
			wc.lpszClassName = L"NebulaGraphicLibExampleWindow";
			static bool registered = false; // pencere sınıfı süreç başına bir kez kaydedilir
			if (!registered)
			{
				if (!RegisterClassExW(&wc)) throw std::runtime_error("RegisterClassExW failed");
				registered = true;
			}
			RECT r{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
			AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
			// Pencere çalışma alanından (görev çubuğu hariç ekran) büyükse sığdır.
			RECT workArea{};
			if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0))
			{
				const LONG maxW = workArea.right - workArea.left;
				const LONG maxH = workArea.bottom - workArea.top;
				if (r.right - r.left > maxW) r.right = r.left + maxW;
				if (r.bottom - r.top > maxH) r.bottom = r.top + maxH;
			}
			m_handle = CreateWindowExW(0, wc.lpszClassName, initialTitle.c_str(), WS_OVERLAPPEDWINDOW,
				x, y, r.right - r.left, r.bottom - r.top, nullptr, nullptr, instance, nullptr);
			if (!m_handle) throw std::runtime_error("CreateWindowExW failed");
			ShowWindow(m_handle, SW_SHOW);
			UpdateWindow(m_handle);
		}

		~ExampleWindow()
		{
			if (m_handle && IsWindow(m_handle))
			{
				g_windowEvents.suppressQuit = true;
				DestroyWindow(m_handle);
				g_windowEvents.suppressQuit = false;
			}
		}
		ExampleWindow(const ExampleWindow&) = delete;
		ExampleWindow& operator=(const ExampleWindow&) = delete;

		HWND GetHandle() const { return m_handle; }

		void GetPosition(int& x, int& y) const
		{
			RECT wr{};
			GetWindowRect(m_handle, &wr);
			x = wr.left;
			y = wr.top;
		}

		void GetClientSize(uint32_t& width, uint32_t& height) const
		{
			RECT rc{};
			GetClientRect(m_handle, &rc);
			width = static_cast<uint32_t>(std::max<LONG>(1, rc.right - rc.left));
			height = static_cast<uint32_t>(std::max<LONG>(1, rc.bottom - rc.top));
		}

		bool PumpMessages()
		{
			MSG msg{};
			while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
			{
				if (msg.message == WM_QUIT) return false;
				TranslateMessage(&msg);
				DispatchMessageW(&msg);
			}
			return true;
		}

		bool IsMinimized() const { return IsIconic(m_handle) != FALSE; }

		void SetTitle(const std::string& title) const
		{
			const int length = MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, nullptr, 0);
			std::wstring wide(static_cast<size_t>(std::max(length, 1)), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, wide.data(), length);
			SetWindowTextW(m_handle, wide.c_str());
		}

	private:
		HWND m_handle = nullptr;
	};
#endif

	// ------------------------------------------------------------------
	// Viewer durumu
	// ------------------------------------------------------------------
	enum class RenderMode { Wireframe, HiddenLine, Solid, SolidWireframe, XRay, Points, Count };
	enum class ColorMode { Flat, HeightGradient, DepthGradient, Rainbow, Position, Count };

	const char* RenderModeName(RenderMode mode)
	{
		switch (mode)
		{
		case RenderMode::Wireframe: return "Tel kafes (Wireframe)";
		case RenderMode::HiddenLine: return "Gizli çizgi (Hidden line)";
		case RenderMode::Solid: return "Katı (gölgeli)";
		case RenderMode::SolidWireframe: return "Katı + tel kafes";
		case RenderMode::XRay: return "X-Ray (eklemeli)";
		case RenderMode::Points: return "Noktalar";
		default: return "?";
		}
	}

	const char* ColorModeName(ColorMode mode)
	{
		switch (mode)
		{
		case ColorMode::Flat: return "Düz renk";
		case ColorMode::HeightGradient: return "Yükseklik gradyanı";
		case ColorMode::DepthGradient: return "Derinlik gradyanı";
		case ColorMode::Rainbow: return "Gökkuşağı (animasyonlu)";
		case ColorMode::Position: return "Konum renkleri (RGB)";
		default: return "?";
		}
	}

	struct EffectSettings
	{
		RenderMode renderMode = RenderMode::Wireframe;
		ColorMode colorMode = ColorMode::HeightGradient;
		float lineColor[4] = { 0.0f, 1.0f, 1.0f, 1.0f };
		float gradientColor[4] = { 0.85f, 0.25f, 1.0f, 1.0f };
		float fillColor[4] = { 0.08f, 0.20f, 0.24f, 1.0f };
		float background[3] = { 0.015f, 0.02f, 0.035f };
		float intensity = 1.6f;       // HDR: 1.0 üstü değerler bloom eşiğini aşar

		bool featureEdges = true;     // düzlemsel köşegenleri gizle
		float creaseAngle = 15.0f;

		bool depthFog = true;
		float fogFarVisibility = 0.18f;

		bool pulse = false;
		float pulseSpeed = 0.35f;
		float pulseWidth = 0.07f;
		float pulseStrength = 1.6f;


		float scanlines = 0.0f;       // hologram tarama çizgileri

		bool vertexDots = false;
		float pointSize = 4.0f;
	};

	enum class DemoScene { Primitives, Galaxy, PhysicalGalaxy, BlackHole, GravitationalWaves, LocalGroup };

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

	struct SceneSettings
	{
		bool showGrid = true;
		bool gridFollowsObject = true;
		float gridHeight = -1.0f;
		bool showAxes = true;
		bool showPanel = true;
	};

	struct ObjectTransform
	{
		Vec3 position{ 0, 0, 0 };
		Vec3 rotationDeg{ 0, 0, 0 }; // pitch (X), yaw (Y), roll (Z)
		Vec3 scale{ 1, 1, 1 };
		bool autoRotate = true;
		float autoRotateSpeed = 25.0f; // derece / sn

		Mat4 ModelMatrix() const
		{
			return Mat4::Translation(position)
				* Mat4::RotationZ(rotationDeg.z * DegToRad)
				* Mat4::RotationY(rotationDeg.y * DegToRad)
				* Mat4::RotationX(rotationDeg.x * DegToRad)
				* Mat4::Scale(scale);
		}

		float MaxScale() const { return std::max({ std::fabs(scale.x), std::fabs(scale.y), std::fabs(scale.z) }); }
	};

	struct OrbitCamera
	{
		Vec3 target{ 0, 0, 0 };
		float distance = 4.5f;
		float yawDeg = 35.0f;
		float pitchDeg = 22.0f;
		float fovDeg = 50.0f;
		bool orthographic = false;

		Vec3 Eye() const
		{
			const float yaw = yawDeg * DegToRad;
			const float pitch = pitchDeg * DegToRad;
			const Vec3 offset{ std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw) };
			return target + offset * distance;
		}

		Mat4 View() const { return Mat4::LookAt(Eye(), target, { 0, 1, 0 }); }

		Mat4 Projection(float aspect, float sceneRadius) const
		{
			const float nearPlane = std::max(0.01f, distance * 0.01f);
			const float farPlane = distance + sceneRadius * 4.0f + 50.0f;
			if (orthographic)
			{
				const float halfHeight = distance * std::tan(fovDeg * DegToRad * 0.5f);
				return Mat4::Orthographic(halfHeight, aspect, nearPlane, farPlane);
			}
			return Mat4::Perspective(fovDeg * DegToRad, aspect, nearPlane, farPlane);
		}

		// Nesneyi görüş açısına sığdıracak mesafe.
		void Frame(float radius)
		{
			const float halfFov = std::max(5.0f, fovDeg) * DegToRad * 0.5f;
			distance = std::clamp(radius / std::sin(halfFov) * 1.6f, 0.5f, 5000.0f);
		}
	};

	// ------------------------------------------------------------------
	// Shader sabitleri (ViewerShaders.h'deki düzen ile aynı)
	// ------------------------------------------------------------------
	// Kullanıcının seçtiği renkler sRGB'dir; ışık/karışım/bloom hesapları doğrusal uzayda yapılmalıdır.
	// Dönüşüm: IEC 61966-2-1 (sRGB) ters transfer fonksiyonu. Çıkışta composite shader tekrar sRGB'ye kodlar.
	float SrgbToLinear(float c)
	{
		return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
	}

	class ViewerConstants
	{
	public:
		Nebula::DrawConstants value{};

		void SetMatrix(int slot, const Mat4& m) { std::copy(m.m, m.m + 16, value.data.begin() + slot * 4); }
		void SetVec4(int slot, float x, float y, float z, float w)
		{
			float* p = value.data.data() + slot * 4;
			p[0] = x; p[1] = y; p[2] = z; p[3] = w;
		}
		// sRGB renk alır, doğrusal olarak yazar (alfa doğrusaldır, dönüştürülmez).
		void SetColor(int slot, const float* c, float alphaOverride = -1.0f)
		{
			SetVec4(slot, SrgbToLinear(c[0]), SrgbToLinear(c[1]), SrgbToLinear(c[2]), alphaOverride >= 0.0f ? alphaOverride : c[3]);
		}
	};

	struct FrameContext
	{
		Mat4 viewProjection;
		Vec3 cameraPosition;
		float time = 0.0f;
		float objectFogNear = 0.0f;
		float objectFogFar = 1.0f;
		const float* background = nullptr;
	};

	struct DrawParams
	{
		Mat4 model;
		const float* colorA = nullptr;
		const float* colorB = nullptr;
		ColorMode colorMode = ColorMode::Flat;
		float alpha = 1.0f;
		float intensity = 1.0f;
		bool fog = false;
		float fogNear = 0.0f;
		float fogFar = 1.0f;
		float fogFarVisibility = 1.0f;
		bool lit = false;
		float localMinY = -1.0f;
		float localMaxY = 1.0f;
		bool pulse = false;
		float pulseSpeed = 0.0f;
		float pulseWidth = 0.1f;
		float pulseStrength = 0.0f;
		float scanlines = 0.0f;
		float pointSize = 1.0f;
		bool additiveBackground = false; // eklemeli karışımda sis siyaha doğru solmalı
	};

	Nebula::DrawConstants BuildConstants(const FrameContext& frame, const DrawParams& p)
	{
		ViewerConstants c;
		c.SetMatrix(0, frame.viewProjection * p.model);
		c.SetMatrix(4, p.model);
		c.SetColor(8, p.colorA);
		c.SetColor(9, p.colorB ? p.colorB : p.colorA);
		c.SetVec4(10, static_cast<float>(p.colorMode), frame.time, p.intensity, p.alpha);
		c.SetVec4(11, p.fog ? 1.0f : 0.0f, p.fogNear, p.fogFar, p.fogFarVisibility);
		if (p.additiveBackground) c.SetVec4(12, 0, 0, 0, 0);
		else c.SetColor(12, frame.background, 1.0f);
		c.SetVec4(13, p.pulse ? 1.0f : 0.0f, p.pulseSpeed, p.pulseWidth, p.pulseStrength);
		c.SetVec4(14, p.localMinY, p.localMaxY, p.lit ? 1.0f : 0.0f, p.pointSize);
		c.SetVec4(15, frame.cameraPosition.x, frame.cameraPosition.y, frame.cameraPosition.z, p.scanlines);
		return c.value;
	}

	// ------------------------------------------------------------------
	// GPU mesh önbelleği: her primitive yalnızca bir kez yüklenir.
	// ------------------------------------------------------------------
	struct PrimitiveEntry
	{
		bool built = false;
		std::string name;
		NebulaApp::PrimitiveData data;
		Nebula::Geometry::Bounds bounds;
		std::shared_ptr<Nebula::Mesh> lines;
		std::shared_ptr<Nebula::Mesh> triangles;
		std::shared_ptr<Nebula::Mesh> points;
		std::shared_ptr<Nebula::Mesh> featureLines;
		float featureAngle = -1.0f;
		size_t featureLineCount = 0;
	};

	class PrimitiveCache
	{
	public:
		PrimitiveCache(Nebula::Renderer& renderer, std::vector<std::shared_ptr<NebulaApp::IPrimitiveGenerator>> generators)
			: m_renderer(renderer), m_generators(std::move(generators)), m_entries(m_generators.size())
		{
			for (size_t i = 0; i < m_generators.size(); ++i) m_entries[i].name = m_generators[i]->Name();
		}

		size_t Count() const { return m_entries.size(); }
		const std::string& Name(size_t index) const { return m_entries[index].name; }

		PrimitiveEntry& Get(size_t index, bool needFeatureLines, float creaseAngle)
		{
			PrimitiveEntry& e = m_entries[index];
			if (!e.built)
			{
				e.data = m_generators[index]->Generate();
				e.bounds = Nebula::Geometry::ComputeBounds(e.data);
				Nebula::Geometry::PrimitiveBuildOptions lineOptions{};
				lineOptions.wireframe = true;
				Nebula::Geometry::PrimitiveBuildOptions triOptions{};
				triOptions.wireframe = false;
				Nebula::Geometry::PrimitiveBuildOptions pointOptions{};
				pointOptions.asPoints = true;
				if (!e.data.pointCloud)
				{
					e.lines = m_renderer.CreateMesh(Nebula::Geometry::BuildMeshDescription(e.data, lineOptions));
					e.triangles = m_renderer.CreateMesh(Nebula::Geometry::BuildMeshDescription(e.data, triOptions));
				}
				e.points = m_renderer.CreateMesh(Nebula::Geometry::BuildMeshDescription(e.data, pointOptions));
				e.built = true;
			}
			if (needFeatureLines && !e.data.pointCloud && std::fabs(e.featureAngle - creaseAngle) > 0.01f)
			{
				NebulaApp::PrimitiveData edgeData = e.data;
				edgeData.lines = Nebula::Geometry::ExtractFeatureEdges(e.data, creaseAngle);
				e.featureLineCount = edgeData.lines.size() / 2;
				Nebula::Geometry::PrimitiveBuildOptions lineOptions{};
				lineOptions.wireframe = true;
				e.featureLines = m_renderer.CreateMesh(Nebula::Geometry::BuildMeshDescription(edgeData, lineOptions));
				e.featureAngle = creaseAngle;
			}
			return e;
		}

		void Clear() { m_entries.clear(); }

	private:
		Nebula::Renderer& m_renderer;
		std::vector<std::shared_ptr<NebulaApp::IPrimitiveGenerator>> m_generators;
		std::vector<PrimitiveEntry> m_entries;
	};

	Nebula::MeshDescription BuildLineMesh(const std::vector<Vec3>& vertices)
	{
		Nebula::MeshDescription m;
		m.layout = { { Nebula::VertexAttributeSemantic::Position, 0, 0, 3 } };
		m.vertexStrideBytes = 3 * sizeof(float);
		m.topology = Nebula::PrimitiveTopology::Lines;
		for (uint32_t i = 0; i < vertices.size(); ++i)
		{
			m.vertices.insert(m.vertices.end(), { vertices[i].x, vertices[i].y, vertices[i].z });
			m.indices.push_back(i);
		}
		return m;
	}

	Nebula::MeshDescription BuildGridMesh(float halfExtent, float step)
	{
		std::vector<Vec3> v;
		const int count = static_cast<int>(halfExtent / step);
		for (int i = -count; i <= count; ++i)
		{
			const float t = i * step;
			v.push_back({ t, 0, -halfExtent }); v.push_back({ t, 0, halfExtent });
			v.push_back({ -halfExtent, 0, t }); v.push_back({ halfExtent, 0, t });
		}
		return BuildLineMesh(v);
	}

	// ------------------------------------------------------------------
	// Kare istatistikleri
	// ------------------------------------------------------------------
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

	void HelpMarker(const char* text)
	{
		ImGui::SameLine();
		ImGui::TextDisabled("(?)");
		if (ImGui::BeginItemTooltip())
		{
			ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
			ImGui::TextUnformatted(text);
			ImGui::PopTextWrapPos();
			ImGui::EndTooltip();
		}
	}

	void ResetView(ObjectTransform& transform, OrbitCamera& camera, float radius)
	{
		const bool autoRotate = transform.autoRotate;
		const float speed = transform.autoRotateSpeed;
		transform = ObjectTransform{};
		transform.autoRotate = autoRotate;
		transform.autoRotateSpeed = speed;
		const float fov = camera.fovDeg;
		const bool ortho = camera.orthographic;
		camera = OrbitCamera{};
		camera.fovDeg = fov;
		camera.orthographic = ortho;
		camera.Frame(radius);
	}
}

#if defined(_WIN32)
// Çift GPU'lu dizüstülerde (NVIDIA Optimus / AMD PowerXpress) sürücüden yüksek performanslı GPU'yu ister.
extern "C"
{
	__declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
	__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

int main(int argc, char** argv)
{
	try
	{
		const std::filesystem::path settingsPath = "settings.json";
		AppSettings settings = LoadSettings(settingsPath);
		std::string requestedBackend = argc > 1 ? ToLower(argv[1]) : settings.backend;
		if (!IsBackendSupportedOnPlatform(requestedBackend))
		{
			std::cout << "[Startup] Komut satiri backend desteklenmiyor: " << requestedBackend << ". "
				<< OsDefaultBackend << " kullanilacak.\n";
			requestedBackend = OsDefaultBackend;
		}

		// Backend geçişinde korunan uygulama durumu; pencere ve tüm GPU kaynakları her geçişte yeniden kurulur.
		EffectSettings fx;
		SceneSettings scene;
		ObjectTransform transform;
		OrbitCamera camera;
		size_t primitiveIndex = 0;
		Nebula::PostProcessSettings postSettings;
		const Nebula::PhysicalUnitSystem physicalUnits;
		GalaxySceneState galaxyStates[3] = { GalaxySceneState{}, MakePhysicalGalaxyState(physicalUnits), MakeLocalGroupState() }; // [1]: fiziksel, [2]: Yerel Küme
		Nebula::BlackHoleSettings blackHoleSettings;
		Nebula::GravitationalWaveSetup gravitationalWaveSetup;
		Nebula::GravitationalWaveStepSettings gravitationalWaveStep;
		Nebula::GravitationalWaveRenderSettings gravitationalWaveRender;
		float gravitationalWaveMassMsun = 60.0f;   // yalnızca fiziksel birim gösterimi için
		DemoScene demoScene = DemoScene::Primitives;
		float rayTraceScale = 0.75f;     // kara delik ışın izleme çözünürlük ölçeği
		bool showGraphicsWindow = false;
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
			std::unique_ptr<Nebula::IRenderBackend> backend;
			Nebula::ShaderDescription shaderDescription;
			if (requestedBackend == "d3d11")
			{
				backend = std::make_unique<Nebula::DirectX11Backend>();
				shaderDescription = NebulaApp::CreateViewerShaderHLSL();
			}
			else
			{
				backend = std::make_unique<Nebula::OpenGLBackend>();
				shaderDescription = NebulaApp::CreateViewerShaderGLSL();
			}

	#if defined(_WIN32)
			ImGui_ImplWin32_EnableDpiAwareness();
			const std::wstring initialTitle(settings.title.begin(), settings.title.end());
			g_windowEvents = WindowEvents{};
			ExampleWindow window(windowWidth, windowHeight, initialTitle, windowX, windowY);
			uint32_t viewportWidth = settings.width;
			uint32_t viewportHeight = settings.height;
			window.GetClientSize(viewportWidth, viewportHeight);
			const float dpiScale = ImGui_ImplWin32_GetDpiScaleForHwnd(window.GetHandle());
	#else
			uint32_t viewportWidth = settings.width;
			uint32_t viewportHeight = settings.height;
			const float dpiScale = 1.0f;
	#endif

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
			ui.Initialize(window.GetHandle(), renderer, dpiScale);
			{
				// Türkçe karakterler (ş, ğ, ı, İ) için sistem fontu; yoksa ImGui'nin gömülü fontu kalır.
				ImGuiIO& io = ImGui::GetIO();
				const char* fontPath = "C:\\Windows\\Fonts\\segoeui.ttf";
				if (std::filesystem::exists(fontPath))
				{
					io.Fonts->AddFontFromFileTTF(fontPath, 17.0f);
					// Astronomi sembolleri (☉ vb.) Segoe UI'da yok: Segoe UI Symbol yedek font olarak birleştirilir.
					const char* symbolPath = "C:\\Windows\\Fonts\\seguisym.ttf";
					if (std::filesystem::exists(symbolPath))
					{
						ImFontConfig merge;
						merge.MergeMode = true;
						io.Fonts->AddFontFromFileTTF(symbolPath, 17.0f, &merge);
					}
				}
			}
	#endif

			{
				// Tüm GPU kaynakları bu blokta yaşar: renderer.Shutdown()'dan önce serbest kalırlar.
				auto shader = renderer.CreateShader(shaderDescription);
				auto material = renderer.CreateMaterial(shader);

				PrimitiveCache primitives(renderer, NebulaApp::CreatePrimitivePipeline());
				auto gridMesh = renderer.CreateMesh(BuildGridMesh(10.0f, 0.5f));
				auto axisX = renderer.CreateMesh(BuildLineMesh({ { 0, 0, 0 }, { 1.5f, 0, 0 } }));
				auto axisY = renderer.CreateMesh(BuildLineMesh({ { 0, 0, 0 }, { 0, 1.5f, 0 } }));
				auto axisZ = renderer.CreateMesh(BuildLineMesh({ { 0, 0, 0 }, { 0, 0, 1.5f } }));

				// HDR sahne hedefi + bloom + ton eşleme. MSAA, sahne hedefinin örnek sayısıdır.
				Nebula::PostProcessChain post;
				post.Initialize(renderer);
				auto sceneSampleCount = [&]() { return settings.antialiasing ? renderer.GetMaxSampleCount() : 1u; };
				post.Resize(viewportWidth, viewportHeight, sceneSampleCount());

				FrameStats stats;
				if (firstRun) camera.Frame(primitives.Get(primitiveIndex, false, fx.creaseAngle).bounds.radius);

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
						if (!computeAvailable) { demoScene = DemoScene::Primitives; return; }
						if (!gravitationalWaves.IsReady())
						{
							gravitationalWaves.Initialize(renderer);
							gravitationalWaves.Reset(gravitationalWaveSetup);
						}
						frameGravitationalWaves();
					}
					else
					{
						ResetView(transform, camera, primitives.Get(primitiveIndex, false, fx.creaseAngle).bounds.radius);
					}
				};
				// Tek tuşla (Backspace) tüm görsel efektler varsayılana döner; fizik parametrelerine dokunulmaz.
				auto resetEffects = [&]() {
					fx = EffectSettings{};
					postSettings = Nebula::PostProcessSettings{};
					for (GalaxySceneState& state : galaxyStates) state.render = Nebula::NBodyRenderSettings{};
					const float spin = blackHoleSettings.spin; // spin fiziksel bir parametre, efekt değil
					blackHoleSettings = Nebula::BlackHoleSettings{};
					blackHoleSettings.spin = spin;
				};
				if (firstRun)
				{
					if (argc > 2 && ToLower(argv[2]) == "galaxy") setScene(DemoScene::Galaxy);
					if (argc > 2 && ToLower(argv[2]) == "physical") setScene(DemoScene::PhysicalGalaxy);
					if (argc > 2 && ToLower(argv[2]) == "waves") setScene(DemoScene::GravitationalWaves);
					if (argc > 2 && ToLower(argv[2]) == "localgroup") setScene(DemoScene::LocalGroup);
					if (argc > 2 && ToLower(argv[2]) == "blackhole") setScene(DemoScene::BlackHole);
				}
				else
				{
					// Backend geçişi: sahneyi kamerayı değiştirmeden yeni API'de yeniden kur.
					const OrbitCamera keepCamera = camera;
					if (demoScene != DemoScene::Primitives) setScene(demoScene);
					if (IsGalaxyScene(demoScene) && !computeAvailable) demoScene = DemoScene::Primitives;
					camera = keepCamera;
				}
				firstRun = false;
				float blackHoleInfoTimer = 0.0f;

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
							post.Resize(viewportWidth, viewportHeight, sceneSampleCount());
						}
					}
	#endif
					const auto now = std::chrono::steady_clock::now();
					const float dt = std::min(std::chrono::duration<float>(now - lastFrame).count(), 0.1f);
					lastFrame = now;
					const float time = std::chrono::duration<float>(now - startTime).count();
					stats.Push(dt);

					ui.BeginFrame();
					ImGuiIO& io = ImGui::GetIO();

					// ---------------- Girdi ----------------
					const size_t primitiveCount = primitives.Count();
					bool primitiveChanged = false;
					if (!ui.WantsKeyboard())
					{
						const float move = MoveSpeedUnitsPerSecond * dt;
						const float rot = RotationSpeedDegreesPerSecond * dt;
						if (demoScene == DemoScene::Primitives)
						{
							if (ImGui::IsKeyDown(ImGuiKey_W)) transform.position.z -= move;
							if (ImGui::IsKeyDown(ImGuiKey_S)) transform.position.z += move;
							if (ImGui::IsKeyDown(ImGuiKey_A)) transform.position.x -= move;
							if (ImGui::IsKeyDown(ImGuiKey_D)) transform.position.x += move;
							if (ImGui::IsKeyDown(ImGuiKey_Q)) transform.position.y -= move;
							if (ImGui::IsKeyDown(ImGuiKey_E)) transform.position.y += move;
							if (ImGui::IsKeyDown(ImGuiKey_UpArrow)) transform.rotationDeg.x -= rot;
							if (ImGui::IsKeyDown(ImGuiKey_DownArrow)) transform.rotationDeg.x += rot;
							if (ImGui::IsKeyDown(ImGuiKey_LeftArrow)) transform.rotationDeg.y -= rot;
							if (ImGui::IsKeyDown(ImGuiKey_RightArrow)) transform.rotationDeg.y += rot;
							if (ImGui::IsKeyDown(ImGuiKey_Z)) transform.rotationDeg.z -= rot;
							if (ImGui::IsKeyDown(ImGuiKey_C)) transform.rotationDeg.z += rot;

							if (ImGui::IsKeyPressed(ImGuiKey_M, false) || ImGui::IsKeyPressed(ImGuiKey_PageDown, false))
							{
								primitiveIndex = (primitiveIndex + 1) % primitiveCount;
								primitiveChanged = true;
							}
							if (ImGui::IsKeyPressed(ImGuiKey_N, false) || ImGui::IsKeyPressed(ImGuiKey_PageUp, false))
							{
								primitiveIndex = (primitiveIndex + primitiveCount - 1) % primitiveCount;
								primitiveChanged = true;
							}
							if (ImGui::IsKeyPressed(ImGuiKey_F, false))
							{
								fx.renderMode = static_cast<RenderMode>((static_cast<int>(fx.renderMode) + 1) % static_cast<int>(RenderMode::Count));
							}
							if (ImGui::IsKeyPressed(ImGuiKey_R, false))
							{
								ResetView(transform, camera, primitives.Get(primitiveIndex, false, fx.creaseAngle).bounds.radius);
							}
							if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) transform.autoRotate = !transform.autoRotate;
							if (ImGui::IsKeyPressed(ImGuiKey_G, false)) scene.showGrid = !scene.showGrid;
							if (ImGui::IsKeyPressed(ImGuiKey_T, false)) fx.featureEdges = !fx.featureEdges;
						}
						else if (demoScene == DemoScene::BlackHole)
						{
							if (ImGui::IsKeyPressed(ImGuiKey_R, false)) frameBlackHole();
						}
						else if (demoScene == DemoScene::GravitationalWaves)
						{
							if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) gravitationalWaveStep.paused = !gravitationalWaveStep.paused;
							if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
								gravitationalWaves.Reset(gravitationalWaveSetup);
							if (ImGui::IsKeyPressed(ImGuiKey_R, false)) frameGravitationalWaves();
						}
						else
						{
							if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) galaxyStep.paused = !galaxyStep.paused;
							if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) restartGalaxy();
							if (ImGui::IsKeyPressed(ImGuiKey_R, false)) frameGalaxy();
							if (ImGui::IsKeyPressed(ImGuiKey_G, false)) scene.showGrid = !scene.showGrid;
						}
						if (ImGui::IsKeyPressed(ImGuiKey_F2, false))
							setScene(demoScene == DemoScene::Galaxy ? DemoScene::Primitives : DemoScene::Galaxy);
						if (ImGui::IsKeyPressed(ImGuiKey_F7, false))
							setScene(demoScene == DemoScene::LocalGroup ? DemoScene::Primitives : DemoScene::LocalGroup);
						if (ImGui::IsKeyPressed(ImGuiKey_F6, false))
							setScene(demoScene == DemoScene::GravitationalWaves ? DemoScene::Primitives : DemoScene::GravitationalWaves);
						if (ImGui::IsKeyPressed(ImGuiKey_F5, false))
							setScene(demoScene == DemoScene::PhysicalGalaxy ? DemoScene::Primitives : DemoScene::PhysicalGalaxy);
						if (ImGui::IsKeyPressed(ImGuiKey_F4, false)) showGraphicsWindow = !showGraphicsWindow;
						if (ImGui::IsKeyPressed(ImGuiKey_F3, false))
							setScene(demoScene == DemoScene::BlackHole ? DemoScene::Primitives : DemoScene::BlackHole);
						if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false)) resetEffects();
						if (ImGui::IsKeyPressed(ImGuiKey_P, false)) camera.orthographic = !camera.orthographic;
						if (ImGui::IsKeyPressed(ImGuiKey_F1, false) || ImGui::IsKeyPressed(ImGuiKey_Tab, false)) scene.showPanel = !scene.showPanel;
						if (ImGui::IsKeyDown(ImGuiKey_LeftCtrl) && ImGui::IsKeyPressed(ImGuiKey_Keypad1, false))
						{
							settings.antialiasing = !settings.antialiasing;
							renderer.SetAntiAliasingEnabled(settings.antialiasing);
							post.Resize(viewportWidth, viewportHeight, sceneSampleCount());
							SaveSettings(settingsPath, settings);
						}
						if (ImGui::IsKeyPressed(ImGuiKey_B, false)) postSettings.bloomEnabled = !postSettings.bloomEnabled;
					}

					if (!ui.WantsMouse())
					{
						const ImVec2 delta = io.MouseDelta;
						if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
						{
							camera.yawDeg -= delta.x * 0.35f;
							camera.pitchDeg = std::clamp(camera.pitchDeg + delta.y * 0.35f, -89.0f, 89.0f);
						}
						if (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle))
						{
							const Mat4 view = camera.View();
							const Vec3 right{ view.At(0, 0), view.At(0, 1), view.At(0, 2) };
							const Vec3 up{ view.At(1, 0), view.At(1, 1), view.At(1, 2) };
							const float k = camera.distance * 0.0016f / std::max(dpiScale, 0.5f);
							camera.target = camera.target - right * (delta.x * k) + up * (delta.y * k);
						}
						if (io.MouseWheel != 0.0f)
						{
							camera.distance = std::clamp(camera.distance * std::pow(0.88f, io.MouseWheel), 0.2f, 5000.0f);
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
							camera.target = transform.position;
							camera.Frame(primitives.Get(primitiveIndex, false, fx.creaseAngle).bounds.radius * transform.MaxScale());
						}
					}

					if (transform.autoRotate && demoScene == DemoScene::Primitives)
					{
						transform.rotationDeg.y = std::fmod(transform.rotationDeg.y + transform.autoRotateSpeed * dt, 360.0f);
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

					// ---------------- Panel ----------------
					if (scene.showPanel)
					{
						ImGui::SetNextWindowPos(ImVec2(12.0f * dpiScale, 12.0f * dpiScale), ImGuiCond_FirstUseEver);
						ImGui::SetNextWindowSize(ImVec2(380.0f * dpiScale, 720.0f * dpiScale), ImGuiCond_FirstUseEver);
						ImGui::Begin("Nebula Viewer", &scene.showPanel);

						ImGui::Text("%s  |  %.0f FPS  |  %.2f ms", backendName.c_str(), stats.fps, stats.fps > 0 ? 1000.0f / stats.fps : 0.0f);
						ImGui::PlotLines("##frametimes", stats.frameTimesMs.data(), static_cast<int>(stats.frameTimesMs.size()),
							static_cast<int>(stats.cursor), "kare süresi (ms)", 0.0f, 40.0f, ImVec2(-1.0f, 42.0f * dpiScale));
						ImGui::TextDisabled("%s", deviceDescription.c_str());

						if (ImGui::RadioButton("Primitif", demoScene == DemoScene::Primitives)) setScene(DemoScene::Primitives);
						ImGui::SameLine();
						ImGui::BeginDisabled(!computeAvailable);
						if (ImGui::RadioButton("Galaksi (F2)", demoScene == DemoScene::Galaxy)) setScene(DemoScene::Galaxy);
						ImGui::EndDisabled();
						ImGui::SameLine();
						if (ImGui::RadioButton("Kara delik (F3)", demoScene == DemoScene::BlackHole)) setScene(DemoScene::BlackHole);
						ImGui::BeginDisabled(!computeAvailable);
						if (ImGui::RadioButton("Galaksi — fiziksel birimler (F5)", demoScene == DemoScene::PhysicalGalaxy)) setScene(DemoScene::PhysicalGalaxy);
						if (ImGui::RadioButton("Kütleçekim dalgası (F6)", demoScene == DemoScene::GravitationalWaves)) setScene(DemoScene::GravitationalWaves);
						ImGui::SameLine();
						if (ImGui::RadioButton("Yerel Küme (F7)", demoScene == DemoScene::LocalGroup)) setScene(DemoScene::LocalGroup);
						ImGui::EndDisabled();
						if (!computeAvailable) ImGui::TextDisabled("Compute desteklenmiyor (OpenGL 4.3 gerekli).");
						if (ImGui::Button("Efektleri sıfırla (Backspace)", ImVec2(-1.0f, 0.0f))) resetEffects();
						if (ImGui::Button("Grafik ayarları (F4)", ImVec2(-1.0f, 0.0f))) showGraphicsWindow = !showGraphicsWindow;

						auto drawGalaxyViewPanel = [&]() {
							if (!ImGui::CollapsingHeader("Görünüm (galaksi)", ImGuiTreeNodeFlags_DefaultOpen)) return;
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
						};

						if (demoScene == DemoScene::Primitives)
						{
							if (ImGui::CollapsingHeader("Nesne", ImGuiTreeNodeFlags_DefaultOpen))
							{
								if (ImGui::ArrowButton("##prev", ImGuiDir_Left))
								{
									primitiveIndex = (primitiveIndex + primitiveCount - 1) % primitiveCount;
									primitiveChanged = true;
								}
								ImGui::SameLine();
								ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
								if (ImGui::BeginCombo("##primitive", primitives.Name(primitiveIndex).c_str()))
								{
									for (size_t i = 0; i < primitiveCount; ++i)
									{
										const bool selected = i == primitiveIndex;
										if (ImGui::Selectable(primitives.Name(i).c_str(), selected))
										{
											primitiveIndex = i;
											primitiveChanged = true;
										}
										if (selected) ImGui::SetItemDefaultFocus();
									}
									ImGui::EndCombo();
								}
								ImGui::SameLine();
								if (ImGui::ArrowButton("##next", ImGuiDir_Right))
								{
									primitiveIndex = (primitiveIndex + 1) % primitiveCount;
									primitiveChanged = true;
								}

								const PrimitiveEntry& info = primitives.Get(primitiveIndex, fx.featureEdges, fx.creaseAngle);
								ImGui::TextDisabled("Köşe: %zu   Üçgen: %zu   Kenar: %zu",
									info.data.vertices.size(), info.data.triangles.size() / 3,
									fx.featureEdges && !info.data.pointCloud ? info.featureLineCount : info.data.lines.size() / 2);

								ImGui::DragFloat3("Konum", &transform.position.x, 0.01f);
								ImGui::DragFloat3("Dönüş (°)", &transform.rotationDeg.x, 0.5f);
								ImGui::DragFloat3("Ölçek", &transform.scale.x, 0.01f, 0.01f, 20.0f);
								ImGui::Checkbox("Otomatik döndür", &transform.autoRotate);
								ImGui::SameLine();
								ImGui::SetNextItemWidth(-1.0f);
								ImGui::SliderFloat("##spin", &transform.autoRotateSpeed, -180.0f, 180.0f, "%.0f °/sn");
								if (ImGui::Button("Sıfırla (R)"))
								{
									ResetView(transform, camera, info.bounds.radius);
								}
							}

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

							if (ImGui::CollapsingHeader("Tel kafes efektleri", ImGuiTreeNodeFlags_DefaultOpen))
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
								ImGui::Checkbox("Yığılma diski", &blackHoleSettings.showDisk);
								ImGui::SameLine();
								ImGui::Checkbox("Frekans kayması", &blackHoleSettings.frequencyShift);
								HelpMarker("Kapalı: disk durgun çerçevedeki rengiyle çizilir (Doppler ışıması ve kütleçekimsel kızıla kayma yok).");
								ImGui::Checkbox("Disk iç kenarı = ISCO", &blackHoleSettings.diskInnerAtIsco);
								if (!blackHoleSettings.diskInnerAtIsco)
									ImGui::SliderFloat("Disk iç yarıçapı", &blackHoleSettings.diskInner, 1.0f, 15.0f, "%.1f M");
								ImGui::SliderFloat("Disk dış yarıçapı", &blackHoleSettings.diskOuter, 8.0f, 60.0f, "%.1f M");
								ImGui::SliderFloat("Tepe sıcaklığı", &blackHoleSettings.peakTemperatureK, 1500.0f, 30000.0f, "%.0f K", ImGuiSliderFlags_Logarithmic);
								ImGui::SliderFloat("Disk parlaklığı", &blackHoleSettings.diskBrightness, 0.05f, 8.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
								ImGui::SliderFloat("Yıldız parlaklığı", &blackHoleSettings.starBrightness, 0.0f, 4.0f);
								ImGui::Checkbox("Damalı gökyüzü (merceklenme)", &blackHoleSettings.checkerSky);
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
							drawGalaxyViewPanel();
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
							drawGalaxyViewPanel();
						}

						if (ImGui::CollapsingHeader("Kamera"))
						{
							ImGui::Checkbox("Ortografik (P)", &camera.orthographic);
							ImGui::SliderFloat("Görüş açısı (FOV)", &camera.fovDeg, 10.0f, 120.0f, "%.0f°");
							ImGui::SliderFloat("Mesafe", &camera.distance, 0.2f, 60.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
							ImGui::SliderFloat("Yatay açı", &camera.yawDeg, -180.0f, 180.0f, "%.0f°");
							ImGui::SliderFloat("Dikey açı", &camera.pitchDeg, -89.0f, 89.0f, "%.0f°");
							ImGui::DragFloat3("Hedef", &camera.target.x, 0.01f);
							if (ImGui::Button("Nesneye odaklan"))
							{
								camera.target = transform.position;
								camera.Frame(primitives.Get(primitiveIndex, false, fx.creaseAngle).bounds.radius * transform.MaxScale());
							}
						}

						if (ImGui::CollapsingHeader("Sahne"))
						{
							ImGui::ColorEdit3("Arka plan", fx.background);
							ImGui::Checkbox("Zemin ızgarası (G)", &scene.showGrid);
							ImGui::SameLine();
							ImGui::Checkbox("Eksenler", &scene.showAxes);
							ImGui::Checkbox("Izgara nesnenin altında", &scene.gridFollowsObject);
							if (!scene.gridFollowsObject) ImGui::SliderFloat("Izgara yüksekliği", &scene.gridHeight, -5.0f, 5.0f);
						}

						if (ImGui::CollapsingHeader("Kısayollar"))
						{
							ImGui::TextUnformatted(
								"Sol sürükle   : kamerayı yörüngede döndür\n"
								"Sağ/orta sürükle: kaydır\n"
								"Tekerlek      : yakınlaş / uzaklaş\n"
								"Çift tık      : nesneye odaklan\n"
								"M / N         : sonraki / önceki nesne\n"
								"F             : görünüm modunu değiştir\n"
								"WASD QE       : nesneyi taşı\n"
								"Oklar, Z / C  : nesneyi döndür\n"
								"Boşluk        : otomatik dönüş\n"
								"T             : üçgenleri göster / gizle\n"
								"B             : bloom aç / kapat\n"
								"Backspace     : tüm efektleri sıfırla\n"
								"F2            : galaksi çarpışması demosu\n"
								"F3            : kara delik demosu\n"
								"F5            : galaksi çarpışması, fiziksel birimler\n"
								"F6            : kütleçekim dalgası (doğrusal GR)\n"
								"F4            : grafik ayarları (API, MSAA, VSync, bloom)\n"
								"Demo: Boşluk duraklat, Enter yeniden başlat, R kamera\n"
								"G / P / R     : ızgara / ortografik / sıfırla\n"
								"F1 / Tab      : paneli gizle / göster");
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
							ImGui::Text("%s  |  %.0f FPS  |  Üçgenler: %s (T)  |  F1: panel", primitives.Name(primitiveIndex).c_str(), stats.fps,
								fx.featureEdges ? "gizli" : "açık");
						ImGui::End();
					}

					// ---------------- Grafik ayarları ----------------
					if (showGraphicsWindow)
					{
						ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 400.0f * dpiScale, 12.0f * dpiScale), ImGuiCond_FirstUseEver);
						ImGui::SetNextWindowSize(ImVec2(388.0f * dpiScale, 560.0f * dpiScale), ImGuiCond_FirstUseEver);
						ImGui::Begin("Grafik ayarları", &showGraphicsWindow);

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
							post.Resize(viewportWidth, viewportHeight, sceneSampleCount());
							SaveSettings(settingsPath, settings);
						}
						ImGui::SameLine();
						ImGui::TextDisabled("%ux", post.GetSampleCount());
						if (ImGui::Checkbox("VSync", &settings.vsync))
						{
							renderer.SetVSyncEnabled(settings.vsync);
							SaveSettings(settingsPath, settings);
						}
						ImGui::Text("Çözünürlük: %u x %u", viewportWidth, viewportHeight);

						ImGui::SeparatorText("Işın izleme (kara delik)");
						ImGui::SliderFloat("Çözünürlük ölçeği", &rayTraceScale, 0.25f, 1.0f, "%.2f");
						HelpMarker("Işınlar bu oranda küçültülmüş bir hedefe izlenir ve ekrana doğrusal (bilinear) filtreyle büyütülür. "
							"Fizik değişmez; düşük değer daha hızlıdır ama görüntüyü yumuşatır.");
						if (demoScene == DemoScene::BlackHole)
							ImGui::TextDisabled("İzleme çözünürlüğü: %u x %u", blackHole.GetTraceWidth(), blackHole.GetTraceHeight());

						if (ImGui::CollapsingHeader("Bloom ve ton eşleme", ImGuiTreeNodeFlags_DefaultOpen))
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
						ImGui::End();
					}

					if (primitiveChanged)
					{
						camera.target = transform.position;
						camera.Frame(primitives.Get(primitiveIndex, false, fx.creaseAngle).bounds.radius * transform.MaxScale());
					}

					// ---------------- Sahne çizimi ----------------
					const PrimitiveEntry& entry = primitives.Get(primitiveIndex, fx.featureEdges, fx.creaseAngle);
					const float aspect = static_cast<float>(viewportWidth) / static_cast<float>(std::max(1u, viewportHeight));
					const float objectRadius = std::max(entry.bounds.radius * transform.MaxScale(), 0.01f);
					const Mat4 model = transform.ModelMatrix();
					const Vec3 eye = camera.Eye();

					FrameContext frame;
					frame.viewProjection = camera.Projection(aspect, objectRadius + Length(transform.position)) * camera.View();
					frame.cameraPosition = eye;
					frame.time = time;
					frame.background = fx.background;
					const float centerDistance = Length(transform.position - eye);
					frame.objectFogNear = std::max(0.0f, centerDistance - objectRadius);
					frame.objectFogFar = centerDistance + objectRadius;

					const float clearLinear[4] = { SrgbToLinear(fx.background[0]), SrgbToLinear(fx.background[1]), SrgbToLinear(fx.background[2]), 1.0f };
					if (demoScene == DemoScene::BlackHole)
					{
						const Vec3 eyePosition = camera.Eye();
						const Vec3 forward = Normalize(camera.target - eyePosition);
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
						blackHole.Trace(bh, blackHoleSettings, viewportWidth, viewportHeight, rayTraceScale);
					}

					post.BeginScene(clearLinear);

					if (demoScene == DemoScene::BlackHole)
					{
						blackHole.Composite();
					}
					else if (demoScene == DemoScene::GravitationalWaves)
					{
						gravitationalWaves.Step(gravitationalWaveStep);
						const Mat4 waveViewProjection = camera.Projection(aspect, gravitationalWaveRender.latticeHalfSize * 8.0f) * camera.View();
						gravitationalWaves.Draw(waveViewProjection.m, viewportWidth, viewportHeight, camera.distance, gravitationalWaveRender);
					}
					else if (IsGalaxyScene(demoScene))
					{
						galaxy.Step(galaxyStep);
						const Mat4 galaxyViewProjection = camera.Projection(aspect, galaxy.GetSceneRadius() * 3.0f) * camera.View();
						galaxy.Draw(galaxyViewProjection.m, viewportWidth, viewportHeight, galaxyRender);
					}
					else
					{
						// Zemin ızgarası
						if (scene.showGrid)
						{
							const float gridY = scene.gridFollowsObject
								? transform.position.y - objectRadius * 1.02f // dönen nesnenin en alt noktası en fazla bu kadar iner
								: scene.gridHeight;
							static const float gridColor[4] = { 0.20f, 0.42f, 0.50f, 0.55f };
							DrawParams p;
							p.model = Mat4::Translation({ transform.position.x, gridY, transform.position.z });
							p.colorA = gridColor;
							p.fog = true;
							p.fogNear = centerDistance * 0.5f;
							p.fogFar = centerDistance + 10.0f;
							p.fogFarVisibility = 0.0f;
							renderer.Submit(gridMesh, material, BuildConstants(frame, p), { Nebula::DepthMode::TestWrite, Nebula::BlendMode::Alpha, false });
						}

						if (scene.showAxes)
						{
							static const float red[4] = { 1.0f, 0.25f, 0.3f, 1.0f };
							static const float green[4] = { 0.3f, 1.0f, 0.35f, 1.0f };
							static const float blue[4] = { 0.3f, 0.5f, 1.0f, 1.0f };
							const std::pair<std::shared_ptr<Nebula::Mesh>, const float*> axes[] = { { axisX, red }, { axisY, green }, { axisZ, blue } };
							for (const auto& [mesh, color] : axes)
							{
								DrawParams p;
								p.model = Mat4::Translation(transform.position) * Mat4::Scale({ objectRadius, objectRadius, objectRadius });
								p.colorA = color;
								p.alpha = 0.8f;
								renderer.Submit(mesh, material, BuildConstants(frame, p), { Nebula::DepthMode::TestWrite, Nebula::BlendMode::Alpha, false });
							}
						}

						// Nesne için ortak efekt parametreleri
						DrawParams base;
						base.model = model;
						base.colorA = fx.lineColor;
						base.colorB = fx.gradientColor;
						base.colorMode = fx.colorMode;
						base.intensity = fx.intensity;
						base.fog = fx.depthFog;
						base.fogNear = frame.objectFogNear;
						base.fogFar = frame.objectFogFar;
						base.fogFarVisibility = fx.fogFarVisibility;
						base.localMinY = entry.bounds.min.y;
						base.localMaxY = entry.bounds.max.y;
						base.pulse = fx.pulse;
						base.pulseSpeed = fx.pulseSpeed;
						base.pulseWidth = fx.pulseWidth;
						base.pulseStrength = fx.pulseStrength;
						base.scanlines = fx.scanlines;
						base.pointSize = fx.pointSize * dpiScale;

						const std::shared_ptr<Nebula::Mesh>& lineMesh = (fx.featureEdges && entry.featureLines) ? entry.featureLines : entry.lines;
						const RenderMode mode = entry.data.pointCloud ? RenderMode::Points : fx.renderMode;
						const bool xray = mode == RenderMode::XRay;

						auto submitFill = [&](const float* color, bool lit, bool useColorMode) {
							DrawParams p = base;
							p.colorA = color;
							p.colorB = useColorMode ? fx.gradientColor : (lit ? fx.lineColor : color);
							p.colorMode = useColorMode ? fx.colorMode : ColorMode::Flat;
							p.lit = lit;
							p.pulse = lit && fx.pulse;
							p.scanlines = lit ? fx.scanlines : 0.0f;
							p.fog = lit && fx.depthFog;
							renderer.Submit(entry.triangles, material, BuildConstants(frame, p), { Nebula::DepthMode::TestWrite, Nebula::BlendMode::Opaque, true });
						};

						auto submitLines = [&](Nebula::DepthMode depth, Nebula::BlendMode blend) {
							DrawParams p = base;
							p.additiveBackground = blend == Nebula::BlendMode::Additive;
							renderer.Submit(lineMesh, material, BuildConstants(frame, p), { depth, blend, false });

						};

						switch (mode)
						{
						case RenderMode::Wireframe:
							submitLines(Nebula::DepthMode::TestWrite, Nebula::BlendMode::Alpha);
							break;
						case RenderMode::HiddenLine:
						{
							const float bg[4] = { fx.background[0], fx.background[1], fx.background[2], 1.0f };
							submitFill(bg, false, false);
							submitLines(Nebula::DepthMode::TestWrite, Nebula::BlendMode::Alpha);
							break;
						}
						case RenderMode::Solid:
							submitFill(fx.lineColor, true, true);
							break;
						case RenderMode::SolidWireframe:
							submitFill(fx.fillColor, true, false);
							submitLines(Nebula::DepthMode::TestWrite, Nebula::BlendMode::Alpha);
							break;
						case RenderMode::XRay:
						{
							DrawParams p = base;
							p.alpha = 0.07f;
							p.fog = false;
							p.additiveBackground = true;
							renderer.Submit(entry.triangles, material, BuildConstants(frame, p), { Nebula::DepthMode::Disabled, Nebula::BlendMode::Additive, false });
							submitLines(Nebula::DepthMode::Disabled, Nebula::BlendMode::Additive);
							break;
						}
						case RenderMode::Points:
						default:
						{
							DrawParams p = base;
							renderer.Submit(entry.points, material, BuildConstants(frame, p), { Nebula::DepthMode::TestWrite, Nebula::BlendMode::Alpha, false });
							break;
						}
						}

						if (fx.vertexDots && mode != RenderMode::Points)
						{
							static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
							DrawParams p = base;
							p.colorA = white;
							p.colorMode = ColorMode::Flat;
							p.pulse = false;
							p.additiveBackground = xray;
							renderer.Submit(entry.points, material, BuildConstants(frame, p),
								{ xray ? Nebula::DepthMode::Disabled : Nebula::DepthMode::TestOnly, Nebula::BlendMode::Alpha, false });
						}

					}

					renderer.Flush();
					post.Finish(postSettings);
					if (IsGalaxyScene(demoScene) && galaxy.IsReady())
					{
						const Mat4 markerViewProjection = camera.Projection(aspect, galaxy.GetSceneRadius() * 3.0f) * camera.View();
						galaxy.DrawMarkers(markerViewProjection.m, viewportWidth, viewportHeight, galaxyRender);
						renderer.Flush();
					}
					ui.Render();
					renderer.EndFrame();

	#if defined(_WIN32)
					titleTimer += dt;
					if (titleTimer >= 0.5f)
					{
						titleTimer = 0.0f;
						std::ostringstream title;
						title << settings.title << "  |  " << backendName << "  |  " << static_cast<int>(stats.fps + 0.5f) << " FPS";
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
