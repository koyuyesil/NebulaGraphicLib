#include "../Engine/Graphics/Backends/DirectX11/DirectX11Backend.h"
#include "../Engine/Graphics/Backends/OpenGL/OpenGLBackend.h"
#include "../Engine/Graphics/Renderer/Renderer.h"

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
#include <mutex>
#include <atomic>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include "PrimitiveSystem.h"
//bunu koaybetme yoksa çalışmıyor ...
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif

namespace
{
    constexpr float Pi = 3.14159265358979323846f;
    constexpr float FixedFrameTimeSeconds = 1.0f / 60.0f;
    constexpr float RotationSpeedRadiansPerSecond = Pi / 2.0f;
    constexpr float MoveSpeedUnitsPerSecond = 1.8f;

    struct AppSettings
    {
        uint32_t width = 1280;
        uint32_t height = 720;
        bool antialiasing = true;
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
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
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
        if (keyPos == std::string::npos) { return {}; }
        const size_t colonPos = json.find(':', keyPos + token.size());
        if (colonPos == std::string::npos) { return {}; }
        size_t start = colonPos + 1;
        while (start < json.size() && std::isspace(static_cast<unsigned char>(json[start]))) { ++start; }
        if (start >= json.size()) { return {}; }

        if (json[start] == '"')
        {
            const size_t end = json.find('"', start + 1);
            if (end == std::string::npos) { return {}; }
            return json.substr(start + 1, end - start - 1);
        }

        size_t end = start;
        while (end < json.size() && json[end] != ',' && json[end] != '}' && !std::isspace(static_cast<unsigned char>(json[end]))) { ++end; }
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
        if (backend == "d3d11") { return "Direct3D 11"; }
        if (backend == "opengl") { return "OpenGL"; }
        return "Unknown";
    }

    std::string GetBackendRuntimeInfo(const std::string& backend)
    {
        if (backend == "d3d11")
        {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
            return "D3D 11.0";
#else
            return "D3D11 unavailable in this build";
#endif
        }

        if (backend == "opengl")
        {
#if defined(NEBULA_ENABLE_OPENGL)
            return "OpenGL 3.3 Core";
#else
            return "OpenGL unavailable in this build (NEBULA_ENABLE_OPENGL missing)";
#endif
        }

        return "Unknown backend";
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
        const std::string antialiasing = ToLower(ExtractJsonValue(json, "antialiasing"));
        const std::string backend = ToLower(ExtractJsonValue(json, "backend"));
        const std::string title = ExtractJsonValue(json, "title");

        uint32_t parsedWidth = settings.width;
        if (!width.empty() && TryParseUInt(width, 320, parsedWidth)) { settings.width = parsedWidth; }
        else if (!width.empty()) { shouldRewrite = true; }

        uint32_t parsedHeight = settings.height;
        if (!height.empty() && TryParseUInt(height, 240, parsedHeight)) { settings.height = parsedHeight; }
        else if (!height.empty()) { shouldRewrite = true; }

        if (antialiasing == "true" || antialiasing == "false") { settings.antialiasing = antialiasing == "true"; }
        else if (!antialiasing.empty()) { shouldRewrite = true; }

        if (!backend.empty()) { settings.backend = backend; }
        if (!title.empty()) { settings.title = title; }

        if (!IsBackendSupportedOnPlatform(settings.backend))
        {
            std::cout << "[Settings] Secilen backend desteklenmiyor: " << settings.backend
                      << ". Varsayilan backend kullanilacak: " << OsDefaultBackend << "\n";
            settings.backend = OsDefaultBackend;
            shouldRewrite = true;
        }

        if (settings.backend == "opengl")
        {
#if !defined(NEBULA_ENABLE_OPENGL)
            std::cout << "[Settings] OpenGL backend secildi fakat bu build'de NEBULA_ENABLE_OPENGL tanimli degil.\n";
#endif
        }

        if (shouldRewrite)
        {
            SaveSettings(file, settings);
            std::cout << "[Settings] Ayar dosyasi duzeltildi ve yeniden yazildi.\n";
        }

        return settings;
    }

    struct OrientationState { float pitch = 0.0f; float yaw = 0.0f; float roll = 0.0f; };
    struct Vec3 { float x = 0.0f; float y = 0.0f; float z = 0.0f; };
    struct TransformState { Vec3 position{ 0.0f,0.0f,0.0f }; OrientationState orientation{}; Vec3 scale{1.0f,1.0f,1.0f}; };

    enum class ShapeType : uint32_t { TriangularPrism = 0, SquarePrism = 1, Sphere = 2, HexagonalPrism = 3, Count = 4 };
#if defined(_WIN32)
    LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_CLOSE: DestroyWindow(window); return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        default: return DefWindowProcW(window, message, wParam, lParam);
        }
    }

    class ExampleWindow { public: explicit ExampleWindow(uint32_t width, uint32_t height, const std::wstring& initialTitle) { const HINSTANCE instance = GetModuleHandleW(nullptr); WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc); wc.lpfnWndProc = WindowProcedure; wc.hInstance = instance; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.lpszClassName = L"NebulaGraphicLibExampleWindow"; if (!RegisterClassExW(&wc)) throw std::runtime_error("RegisterClassExW failed"); RECT r{ 0,0,(LONG)width,(LONG)height }; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE); m_handle = CreateWindowExW(0, wc.lpszClassName, initialTitle.c_str(), WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, instance, nullptr); if (!m_handle) throw std::runtime_error("CreateWindowExW failed"); ShowWindow(m_handle, SW_SHOW); } HWND GetHandle() const { return m_handle; } bool PumpMessages() { MSG msg{}; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { if (msg.message == WM_QUIT) return false; TranslateMessage(&msg); DispatchMessageW(&msg); } return true; } void SetTitle(const std::wstring& t) const { SetWindowTextW(m_handle, t.c_str()); } private: HWND m_handle = nullptr; };

    bool IsKeyDown(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }
#endif

    Vec3 RotateAroundX(Vec3 p, float a) { float s = std::sin(a), c = std::cos(a); return { p.x,p.y * c - p.z * s,p.y * s + p.z * c }; }
    Vec3 RotateAroundY(Vec3 p, float a) { float s = std::sin(a), c = std::cos(a); return { p.x * c + p.z * s,p.y,-p.x * s + p.z * c }; }
    Vec3 RotateAroundZ(Vec3 p, float a) { float s = std::sin(a), c = std::cos(a); return { p.x * c - p.y * s,p.x * s + p.y * c,p.z }; }

    Vec3 ApplyRotation(Vec3 p, const OrientationState& o) { p = RotateAroundX(p, o.pitch); p = RotateAroundY(p, o.yaw); return RotateAroundZ(p, o.roll); }
    Vec3 Normalize(Vec3 v){ const float m=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z); if(m<1e-5f) return {0,0,0}; return {v.x/m,v.y/m,v.z/m}; }
    struct ProjectionParams{ float cameraDistance=4.2f; float focalLength=1.45f; float nearPlane=0.1f; float farPlane=20.0f; };
    ProjectionParams ComputeProjectionFromVertices(const std::vector<Vec3>& vertices,const TransformState& tr){ float maxRadius=0.0f; for(const Vec3& v:vertices){ Vec3 p=ApplyRotation(v,tr.orientation); p.x*=tr.scale.x; p.y*=tr.scale.y; p.z*=tr.scale.z; const float radius=std::sqrt(p.x*p.x+p.y*p.y+p.z*p.z); maxRadius=std::max(maxRadius,radius);} ProjectionParams params{}; params.cameraDistance=std::max(2.4f,maxRadius*2.3f+1.0f); params.nearPlane=std::max(0.05f,params.cameraDistance-maxRadius*1.6f); params.farPlane=params.cameraDistance+maxRadius*4.0f+10.0f; return params; }
    Vec3 ProjectToClipSpace(Vec3 point,const ProjectionParams& params){ const float viewZ=point.z+params.cameraDistance; const float inverseZ=params.focalLength/std::max(0.05f,viewZ); const float depth=(viewZ-params.nearPlane)/std::max(0.001f,params.farPlane-params.nearPlane); return {point.x*inverseZ,point.y*inverseZ,depth*2.0f-1.0f}; }
    NebulaApp::PrimitiveData TransformPrimitiveData(const NebulaApp::PrimitiveData& source,const TransformState& tr){ NebulaApp::PrimitiveData out=source; for(auto& v:out.vertices){ Vec3 p{v.x,v.y,v.z}; p=ApplyRotation(p,tr.orientation); p.x*=tr.scale.x; p.y*=tr.scale.y; p.z*=tr.scale.z; p.x+=tr.position.x; p.y+=tr.position.y; p.z+=tr.position.z; v={p.x,p.y,p.z}; } return out; }
    Nebula::MeshDescription BuildWireframeMesh(const std::vector<Vec3>& verts,const std::vector<uint32_t>& edges,const TransformState& tr){ Nebula::MeshDescription mesh; mesh.vertices.reserve(verts.size()*3); mesh.indices=edges; mesh.topology=Nebula::PrimitiveTopology::Lines; const ProjectionParams projection=ComputeProjectionFromVertices(verts,tr); for(const Vec3& v:verts){ Vec3 p=ApplyRotation(v,tr.orientation); p.x*=tr.scale.x; p.y*=tr.scale.y; p.z*=tr.scale.z; p.x+=tr.position.x; p.y+=tr.position.y; p.z+=tr.position.z; Vec3 clip=ProjectToClipSpace(p,projection); mesh.vertices.push_back(clip.x); mesh.vertices.push_back(clip.y); mesh.vertices.push_back(clip.z);} mesh.vertexStrideBytes=3*sizeof(float); mesh.layout={{Nebula::VertexAttributeSemantic::Position,0,0,3}}; return mesh; }
    Nebula::MeshDescription CreateShapeMesh(ShapeType shape,const TransformState& tr){ if(shape==ShapeType::TriangularPrism){ const std::vector<Vec3> v={{-0.8f,-0.55f,-0.6f},{0.8f,-0.55f,-0.6f},{0.0f,0.75f,-0.6f},{-0.8f,-0.55f,0.6f},{0.8f,-0.55f,0.6f},{0.0f,0.75f,0.6f}}; const std::vector<uint32_t> e={0,1,1,2,2,0,3,4,4,5,5,3,0,3,1,4,2,5}; return BuildWireframeMesh(v,e,tr);} if(shape==ShapeType::HexagonalPrism){ std::vector<Vec3> v; v.reserve(12); for(int i=0;i<6;++i){ float a=(2.0f*Pi*i)/6.0f; v.push_back({0.75f*std::cos(a),0.75f*std::sin(a),-0.55f}); } for(int i=0;i<6;++i){ float a=(2.0f*Pi*i)/6.0f; v.push_back({0.75f*std::cos(a),0.75f*std::sin(a),0.55f}); } std::vector<uint32_t> e; for(uint32_t i=0;i<6;++i){ e.push_back(i); e.push_back((i+1)%6); e.push_back(i+6); e.push_back(((i+1)%6)+6); e.push_back(i); e.push_back(i+6);} return BuildWireframeMesh(v,e,tr);} if(shape==ShapeType::Sphere){ const float phi=(1.0f+std::sqrt(5.0f))*0.5f; const float a=1.0f/phi; const float b=1.0f; std::vector<Vec3> v={{-a,0,b},{a,0,b},{-a,0,-b},{a,0,-b},{0,b,a},{0,b,-a},{0,-b,a},{0,-b,-a},{b,a,0},{-b,a,0},{b,-a,0},{-b,-a,0},{0.0f,0.0f,0.0f}}; for(auto& p:v){ p=Normalize(p); p.x*=0.95f; p.y*=0.95f; p.z*=0.95f;} std::vector<uint32_t> e={0,1,0,4,0,6,0,9,0,11,1,4,1,6,1,8,1,10,2,3,2,5,2,7,2,9,2,11,3,5,3,7,3,8,3,10,4,5,4,8,4,9,5,8,5,9,6,7,6,10,6,11,7,10,7,11,8,10,9,11}; return BuildWireframeMesh(v,e,tr);} const std::vector<Vec3> v={{-0.7f,-0.7f,-0.7f},{0.7f,-0.7f,-0.7f},{0.7f,0.7f,-0.7f},{-0.7f,0.7f,-0.7f},{-0.7f,-0.7f,0.7f},{0.7f,-0.7f,0.7f},{0.7f,0.7f,0.7f},{-0.7f,0.7f,0.7f}}; const std::vector<uint32_t> e={0,1,1,2,2,3,3,0,4,5,5,6,6,7,7,4,0,4,1,5,2,6,3,7}; return BuildWireframeMesh(v,e,tr);}
    const char* ShapeName(ShapeType s){ switch(s){ case ShapeType::TriangularPrism:return "Triangular Prism"; case ShapeType::SquarePrism:return "Square Prism"; case ShapeType::Sphere:return "Sphere"; case ShapeType::HexagonalPrism:return "Hexagonal Prism"; default:return "Unknown"; } }
    Nebula::ShaderDescription CreateOpenGLPrismShader(){ return {Nebula::ShaderLanguage::GLSL,R"glsl(#version 330 core
layout(location = 0) in vec3 a_Position;
void main(){ gl_Position = vec4(a_Position, 1.0); })glsl",R"glsl(#version 330 core
out vec4 FragColor;
void main(){ FragColor = vec4(0.0, 1.0, 1.0, 1.0); })glsl","OpenGL Wireframe Cyan Shader"}; }
    Nebula::ShaderDescription CreateDirectXPrismShader(){ return {Nebula::ShaderLanguage::HLSL,R"hlsl(struct VSInput{ float3 Position : POSITION; }; struct VSOutput{ float4 Position : SV_POSITION; }; VSOutput VSMain(VSInput input){ VSOutput output; output.Position = float4(input.Position.xy, input.Position.z * 0.5f + 0.5f, 1.0f); return output; })hlsl",R"hlsl(float4 PSMain() : SV_TARGET { return float4(0.0f, 1.0f, 1.0f, 1.0f); })hlsl","DirectX 11 Wireframe Cyan Shader"}; }

#if defined(_WIN32)
    struct ConsoleCommandState
    {
        std::mutex mutex;
        std::atomic<bool> running{ false };
        std::atomic<bool> openRequested{ false };
        bool hasResizeRequest = false;
        uint32_t resizeWidth = 0;
        uint32_t resizeHeight = 0;
        std::string lastStatus = "OSD active";
    };

    void ConsoleInputLoop(ConsoleCommandState* state)
    {
        std::cout << "[Console] Komutlar: help, resolution <w> <h>, status <metin>, quit\n";
        std::string line;
        while (state->running.load() && std::getline(std::cin, line))
        {
            std::istringstream iss(line);
            std::string cmd;
            iss >> cmd;
            cmd = ToLower(cmd);
            std::lock_guard<std::mutex> lock(state->mutex);
            if (cmd == "help")
            {
                state->lastStatus = "Komutlar: help | resolution <w> <h> | status <metin> | quit";
            }
            else if (cmd == "resolution")
            {
                uint32_t w = 0, h = 0;
                if (iss >> w >> h && w >= 320 && h >= 240)
                {
                    state->hasResizeRequest = true;
                    state->resizeWidth = w;
                    state->resizeHeight = h;
                    state->lastStatus = "Resolution istegi alindi: " + std::to_string(w) + "x" + std::to_string(h);
                }
                else
                {
                    state->lastStatus = "Hatali resolution. Ornek: resolution 1920 1080";
                }
            }
            else if (cmd == "status")
            {
                std::string statusText;
                std::getline(iss, statusText);
                if (!statusText.empty() && statusText.front() == ' ') statusText.erase(statusText.begin());
                state->lastStatus = statusText.empty() ? "Durum mesaji temizlendi" : statusText;
            }
            else if (cmd == "quit")
            {
                state->running.store(false);
                break;
            }
            else if (!cmd.empty())
            {
                state->lastStatus = "Bilinmeyen komut: " + cmd;
            }
        }
    }

    bool EnsureCommandConsole(ConsoleCommandState& state)
    {
        if (GetConsoleWindow() == nullptr)
        {
            if (!AllocConsole()) { return false; }
            FILE* outDummy = nullptr;
            freopen_s(&outDummy, "CONOUT$", "w", stdout);
            freopen_s(&outDummy, "CONOUT$", "w", stderr);
            FILE* inDummy = nullptr;
            freopen_s(&inDummy, "CONIN$", "r", stdin);
        }
        state.running.store(true);
        return true;
    }

    void DrawOverlayText(HWND hwnd, const std::vector<std::string>& lines)
    {
        HDC hdc = GetDC(hwnd);
        if (!hdc) { return; }
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(0, 255, 255));
        int y = 12;
        for (const std::string& line : lines)
        {
            TextOutA(hdc, 12, y, line.c_str(), static_cast<int>(line.size()));
            y += 18;
        }
        ReleaseDC(hwnd, hdc);
    }
#endif
}

int main(int argc, char** argv)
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

#if !defined(NEBULA_ENABLE_OPENGL)
    if (requestedBackend == "opengl")
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        std::cout << "[Startup] NEBULA_OPENGL_MISSING: OpenGL backend derlemeye dahil degil. "
                     "D3D11 backend'e otomatik geciliyor.\n";
        requestedBackend = "d3d11";
        settings.backend = requestedBackend;
        SaveSettings(settingsPath, settings);
#else
        std::cout << "[Startup] NEBULA_OPENGL_MISSING: OpenGL backend derlemeye dahil degil. "
                     "Program OpenGL backend'i no-op modda calistiracak.\n";
#endif
    }
#endif

    std::unique_ptr<Nebula::IRenderBackend> backend; Nebula::ShaderDescription shaderDescription;
    if (requestedBackend == "d3d11") { backend = std::make_unique<Nebula::DirectX11Backend>(); shaderDescription = CreateDirectXPrismShader(); }
    else { backend = std::make_unique<Nebula::OpenGLBackend>(); shaderDescription = CreateOpenGLPrismShader(); }

#if defined(_WIN32)
    std::unique_ptr<ExampleWindow> window;
    const std::wstring initialTitle(settings.title.begin(), settings.title.end());
    window = std::make_unique<ExampleWindow>(settings.width, settings.height, initialTitle);
#endif

    Nebula::Renderer renderer(std::move(backend)); Nebula::BackendInitInfo initInfo{}; initInfo.width = settings.width; initInfo.height = settings.height;
#if defined(_WIN32)
    if (window) { initInfo.nativeWindow = window->GetHandle(); }
#endif
    initInfo.antialiasingEnabled = settings.antialiasing;
    renderer.Initialize(initInfo);
    renderer.SetAntiAliasingEnabled(settings.antialiasing);
    auto shader = renderer.CreateShader(shaderDescription); auto material = renderer.CreateMaterial(shader);

    TransformState transform{}; bool lastRDown = false; bool lastMDown=false; bool lastFDown=false; bool wireframe=true;
    bool showPrimitiveModels = false; bool lastPDown = false;
    auto primitivePipeline = NebulaApp::CreatePrimitivePipeline();
    size_t primitiveIndex = 0;
    ShapeType activeShape = ShapeType::SquarePrism;
    struct CameraState{Vec3 position{0,0,0}; OrientationState orientation{}; float fov=1.45f;} camera;
    auto fpsStart = std::chrono::steady_clock::now(); uint32_t fpsFrames = 0; float fps = 0.0f;
    const std::string backendInfo = GetBackendRuntimeInfo(requestedBackend);
#if defined(_WIN32)
    ConsoleCommandState consoleState;
    std::thread consoleThread;
    bool lastTildeDown = false;
    bool lastCtrlNum1Down = false;
    POINT prevMouse{0,0}; GetCursorPos(&prevMouse); float mouseDeltaX=0.0f, mouseDeltaY=0.0f;
    std::string overlayStatus = "OSD aktif | ` tusu: komut konsolu";
#endif
    std::cout << "[Renderer] Backend: " << GetBackendDisplayName(requestedBackend) << " | " << backendInfo << "\n";

    while (true)
    {
#if defined(_WIN32)
        if (window && !window->PumpMessages()) { break; }
        const float dt = FixedFrameTimeSeconds;
        const float moveStep = MoveSpeedUnitsPerSecond * dt;
        const float rotStep = RotationSpeedRadiansPerSecond * dt;
        if (IsKeyDown('W')) transform.position.z += moveStep;
        if (IsKeyDown('S')) transform.position.z -= moveStep;
        if (IsKeyDown('A')) transform.position.x -= moveStep;
        if (IsKeyDown('D')) transform.position.x += moveStep;
        if (IsKeyDown('Q')) transform.position.y -= moveStep;
        if (IsKeyDown('E')) transform.position.y += moveStep;
        if (IsKeyDown(VK_UP)) transform.orientation.pitch += rotStep;
        if (IsKeyDown(VK_DOWN)) transform.orientation.pitch -= rotStep;
        if (IsKeyDown(VK_LEFT)) transform.orientation.yaw -= rotStep;
        if (IsKeyDown(VK_RIGHT)) transform.orientation.yaw += rotStep;
        if (IsKeyDown('Z')) transform.orientation.roll -= rotStep;
        if (IsKeyDown('C')) transform.orientation.roll += rotStep;
        const bool rDown = IsKeyDown('R');
        if (rDown && !lastRDown) { transform = TransformState{}; camera = CameraState{}; }
        lastRDown = rDown;
        const bool ctrlNum1 = IsKeyDown(VK_CONTROL) && IsKeyDown(VK_NUMPAD1);
        if (ctrlNum1 && !lastCtrlNum1Down){ settings.antialiasing = !settings.antialiasing; renderer.SetAntiAliasingEnabled(settings.antialiasing); SaveSettings(settingsPath, settings); overlayStatus = std::string("AA toggled: ") + (settings.antialiasing?"ON":"OFF"); }
        lastCtrlNum1Down = ctrlNum1;
        const bool mDown = IsKeyDown('M');
        if (mDown && !lastMDown) {
            if (showPrimitiveModels) primitiveIndex = (primitiveIndex + 1) % primitivePipeline.size();
            else activeShape = static_cast<ShapeType>((static_cast<uint32_t>(activeShape) + 1u) % static_cast<uint32_t>(ShapeType::Count));
        }
        lastMDown = mDown;
        const bool pDown = IsKeyDown('P');
        if (pDown && !lastPDown) { showPrimitiveModels = !showPrimitiveModels; }
        lastPDown = pDown;
        const bool fDown = IsKeyDown('F');
        if (fDown && !lastFDown) wireframe = !wireframe;
        lastFDown = fDown;
        POINT mousePos{}; GetCursorPos(&mousePos); mouseDeltaX = static_cast<float>(mousePos.x - prevMouse.x); mouseDeltaY = static_cast<float>(mousePos.y - prevMouse.y); prevMouse=mousePos;

        const bool tildeDown = IsKeyDown(VK_OEM_3);
        if (tildeDown && !lastTildeDown)
        {
            if (EnsureCommandConsole(consoleState) && !consoleThread.joinable())
            {
                consoleThread = std::thread(ConsoleInputLoop, &consoleState);
                overlayStatus = "Komut konsolu acildi";
            }
        }
        lastTildeDown = tildeDown;

        {
            std::lock_guard<std::mutex> lock(consoleState.mutex);
            if (!consoleState.lastStatus.empty())
            {
                overlayStatus = consoleState.lastStatus;
            }
            if (consoleState.hasResizeRequest && window)
            {
                settings.width = consoleState.resizeWidth;
                settings.height = consoleState.resizeHeight;
                RECT r{ 0,0,(LONG)settings.width,(LONG)settings.height };
                AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
                SetWindowPos(window->GetHandle(), nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
                SaveSettings(settingsPath, settings);
                overlayStatus = "Pencere boyutu guncellendi: " + std::to_string(settings.width) + "x" + std::to_string(settings.height);
                consoleState.hasResizeRequest = false;
            }
        }
#endif

        auto primitive = primitivePipeline[primitiveIndex]->Generate();
        Nebula::MeshDescription meshDesc;
        if (showPrimitiveModels)
        {
            auto transformedPrimitive = TransformPrimitiveData(primitive, transform);
            meshDesc = transformedPrimitive.pointCloud ? NebulaApp::BuildPointMesh(transformedPrimitive) : NebulaApp::BuildMesh(transformedPrimitive, wireframe);
        }
        else
        {
            meshDesc = CreateShapeMesh(activeShape, transform);
        }
        auto mesh = renderer.CreateMesh(meshDesc);
        renderer.BeginFrame(0.0f, 0.0f, 0.0f, 1.0f);
        renderer.Submit(mesh, material); renderer.Flush(); renderer.EndFrame();
#if defined(_WIN32)
        if (window)
        {
            auto f3 = [](float v) { std::ostringstream s; s.setf(std::ios::fixed); s.precision(3); s << v; return s.str(); };
            Vec3 right = ApplyRotation({1,0,0}, transform.orientation);
            Vec3 up = ApplyRotation({0,1,0}, transform.orientation);
            Vec3 forward = ApplyRotation({0,0,1}, transform.orientation);
            std::vector<std::string> osdLines = {
                "Backend: " + GetBackendDisplayName(requestedBackend) + " (" + backendInfo + ")",
                std::string("Mode   : ") + (showPrimitiveModels ? "Primitive" : "Basic Shape"),
                std::string("Object : ") + (showPrimitiveModels ? primitivePipeline[primitiveIndex]->Name() : ShapeName(activeShape)),
                "Pos X:" + f3(transform.position.x) + " Y:" + f3(transform.position.y) + " Z:" + f3(transform.position.z),
                "Rot P:" + f3(transform.orientation.pitch) + " Y:" + f3(transform.orientation.yaw) + " R:" + f3(transform.orientation.roll),
                "Forward: " + f3(forward.x) + "," + f3(forward.y) + "," + f3(forward.z),
                "Up     : " + f3(up.x) + "," + f3(up.y) + "," + f3(up.z),
                "Right  : " + f3(right.x) + "," + f3(right.y) + "," + f3(right.z),
                "Scale  : " + f3(transform.scale.x) + "," + f3(transform.scale.y) + "," + f3(transform.scale.z),
                "FPS    : " + f3(fps),
                "MouseD : " + f3(mouseDeltaX) + "," + f3(mouseDeltaY),
                "AA     : " + std::string(settings.antialiasing ? "ON" : "OFF"),
                std::string("Render : ") + (showPrimitiveModels ? (primitive.pointCloud ? "Points" : (wireframe?"Wireframe":"Solid")) : "Wireframe"),
                "Level  : " + std::to_string(static_cast<int>(primitiveIndex)+1),
                "Verts  : " + std::to_string(primitive.vertices.size()),
                "Tris   : " + std::to_string(primitive.triangles.size()/3),
                "Keys   : P mode | M next object | R reset | F wireframe"
            };
            DrawOverlayText(window->GetHandle(), osdLines);
        }
#endif

        ++fpsFrames;
        const auto now = std::chrono::steady_clock::now();
        const float elapsed = std::chrono::duration<float>(now - fpsStart).count();
        if (elapsed >= 0.5f) { fps = static_cast<float>(fpsFrames) / elapsed; fpsFrames = 0; fpsStart = now; }
#if defined(_WIN32)
        if (window)
        {
            wchar_t title[768];
            swprintf_s(title, L"[ %S ] | OSD | Backend:%S (%S) | AA:%S | Shape:%S | FPS:%.1f",
                settings.title.c_str(), GetBackendDisplayName(requestedBackend).c_str(), backendInfo.c_str(), settings.antialiasing ? "On" : "Off", (showPrimitiveModels ? primitivePipeline[primitiveIndex]->Name() : ShapeName(activeShape)), fps);
            window->SetTitle(title);
        }
#endif
        std::this_thread::sleep_for(std::chrono::duration<float>(FixedFrameTimeSeconds));
    }

#if defined(_WIN32)
    consoleState.running.store(false);
    if (consoleThread.joinable()) { consoleThread.join(); }
#endif

    renderer.Shutdown();
    std::cout << "Interactive wireframe viewer ended on " << requestedBackend << " backend.\n";
    return 0;
}
