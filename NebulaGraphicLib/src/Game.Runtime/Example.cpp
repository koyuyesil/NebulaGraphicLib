#include "../Engine/Graphics/Backends/DirectX11/DirectX11Backend.h"
#include "../Engine/Graphics/Backends/OpenGL/OpenGLBackend.h"
#include "../Engine/Graphics/Backends/IRenderBackend.h"
#include "../Engine/Graphics/Renderer/Renderer.h"
#include "App/EngineModules.h"

#include <windows.h>

#include <chrono>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <memory>
#include <regex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
//bunu koaybetme yoksa çalışmıyor 
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif

namespace
{
    LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        switch (msg)
        {
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProc(hwnd, msg, wParam, lParam);
        }
    }

    HWND CreateMainWindow(HINSTANCE instance, int width, int height)
    {
        constexpr wchar_t ClassName[] = L"NebulaGraphicLibWindow";
        WNDCLASS windowClass{};
        windowClass.lpfnWndProc = WindowProc;
        windowClass.hInstance = instance;
        windowClass.lpszClassName = ClassName;

        if (RegisterClass(&windowClass) == 0)
        {
            throw std::runtime_error("RegisterClass failed.");
        }

        const HWND window = CreateWindowEx(
            0,
            ClassName,
            L"NebulaGraphicLib",
            WS_OVERLAPPEDWINDOW,
            CW_USEDEFAULT,
            CW_USEDEFAULT,
            width,
            height,
            nullptr,
            nullptr,
            instance,
            nullptr);

        if (window == nullptr)
        {
            throw std::runtime_error("CreateWindowEx failed.");
        }

        ShowWindow(window, SW_SHOW);
        UpdateWindow(window);
        return window;
    }

    std::string ReadBackendSetting()
    {
        std::ifstream settingsFile("settings.json");
        if (!settingsFile)
        {
            return "d3d11";
        }

        const std::string content((std::istreambuf_iterator<char>(settingsFile)),
            std::istreambuf_iterator<char>());

        std::smatch match;
        const std::regex backendRegex(R""("backend"\s*:\s*"([^"]+)")"", std::regex_constants::icase);
        //codexe not const std::regex backendRegex(R""("backend"\s*:\s*"([^"]+)")"", std::regex_constants::icase); doðrusu bu eksik týrnak koyma codexciðim.
        if (std::regex_search(content, match, backendRegex) && match.size() == 2)
        {
            return match[1].str();
        }

        return "d3d11";
    }

    std::unique_ptr<Nebula::IRenderBackend> CreateBackendFromSettings()
    {
        const std::string backend = ReadBackendSetting();
        if (backend == "d3d11" || backend == "dx11")
        {
            return std::make_unique<Nebula::DirectX11Backend>();
        }

        if (backend == "opengl" || backend == "gl")
        {
            return std::make_unique<Nebula::OpenGLBackend>();
        }

        throw std::runtime_error("Unsupported backend in settings.json. Use 'd3d11' or 'opengl'.");
    }

    Nebula::ShaderDescription BuildWireframeShader(const Nebula::BackendType backendType)
    {
        if (backendType == Nebula::BackendType::DirectX11)
        {
            return {
                Nebula::ShaderLanguage::HLSL,
                "struct VSIn{ float3 pos:POSITION; }; struct VSOut{ float4 pos:SV_POSITION; }; VSOut VSMain(VSIn input){ VSOut o; o.pos=float4(input.pos,1.0); return o; }",
                "float4 PSMain():SV_TARGET { return float4(0.0,1.0,1.0,1.0); }",
                "WireframeShader"
            };
        }

        return {
            Nebula::ShaderLanguage::GLSL,
            "#version 330 core\nlayout(location = 0) in vec3 aPos;\nvoid main(){ gl_Position = vec4(aPos, 1.0); }",
            "#version 330 core\nout vec4 FragColor;\nvoid main(){ FragColor = vec4(0.0, 1.0, 1.0, 1.0); }",
            "WireframeShader"
        };
    }
}

int main()
{
    constexpr uint32_t kWidth = 1280;
    constexpr uint32_t kHeight = 720;

    const HINSTANCE instance = GetModuleHandle(nullptr);
    const HWND window = CreateMainWindow(instance, static_cast<int>(kWidth), static_cast<int>(kHeight));

    auto backend = CreateBackendFromSettings();
    const Nebula::BackendType backendType = backend->GetType();
    Nebula::Renderer renderer(std::move(backend));
    Nebula::BackendInitInfo init{};
    init.nativeWindow = window;
    init.width = kWidth;
    init.height = kHeight;
    init.antialiasingEnabled = true;
    renderer.Initialize(init);

    Nebula::ShaderDescription shader = BuildWireframeShader(backendType);

    Nebula::App::MaterialSystem materials;
    materials.wireframeMaterial = renderer.CreateMaterial(renderer.CreateShader(shader));

    Nebula::App::GeometryFactory geometryFactory;
    Nebula::App::WireframePipeline wireframe(renderer);
    Nebula::App::InputSystem input;
    Nebula::App::OSDRenderer overlay;
    overlay.Initialize(window);
    Nebula::App::Camera camera;

    Nebula::App::TransformComponent objectTransform{};
    objectTransform.scale = {0.7f, 0.7f, 0.7f};
    Nebula::App::MeshType activeType = Nebula::App::MeshType::IcosphereL1;
    bool aaEnabled = true;

    auto shape = geometryFactory.CreateIcosphereL1();
    auto lastTime = std::chrono::steady_clock::now();

    MSG message{};
    while (message.message != WM_QUIT)
    {
        while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE) != 0)
        {
            TranslateMessage(&message);
            DispatchMessage(&message);
        }

        if (message.message == WM_QUIT)
        {
            break;
        }

        input.Poll();
        if (input.aaTogglePressed) { aaEnabled = !aaEnabled; renderer.SetAntiAliasingEnabled(aaEnabled); }
        if (input.meshSwitchPressed)
        {
            if (activeType == Nebula::App::MeshType::IcosphereL1) { activeType = Nebula::App::MeshType::UVSphere; }
            else if (activeType == Nebula::App::MeshType::UVSphere) { activeType = Nebula::App::MeshType::Cube; }
            else { activeType = Nebula::App::MeshType::IcosphereL1; }
            shape = activeType == Nebula::App::MeshType::IcosphereL1 ? geometryFactory.CreateIcosphereL1()
                : (activeType == Nebula::App::MeshType::UVSphere ? geometryFactory.CreateUVSphere(16, 24) : geometryFactory.CreateCube());
        }

        const auto now = std::chrono::steady_clock::now();
        const float deltaTime = std::chrono::duration<float>(now - lastTime).count();
        constexpr float moveSpeed = 2.2f;
        constexpr float rotateSpeed = 1.8f;
        camera.yaw += input.yawDelta * rotateSpeed * deltaTime;
        camera.pitch += input.pitchDelta * rotateSpeed * deltaTime;
        camera.position += camera.Forward() * (input.moveForward * moveSpeed * deltaTime);
        camera.position += camera.Right() * (input.moveRight * moveSpeed * deltaTime);
        camera.position += camera.Up() * (input.moveUp * moveSpeed * deltaTime);

        auto renderMesh = wireframe.BuildRenderMesh(*shape, objectTransform, camera);
        renderer.BeginFrame(0, 0, 0, 1);
        renderer.Submit(renderMesh, materials.wireframeMaterial);
        renderer.Flush();
        renderer.EndFrame();

        const float fps = 1.0f / std::chrono::duration<float>(now - lastTime).count();
        lastTime = now;
        overlay.Present(overlay.Compose(fps, aaEnabled, activeType, camera, objectTransform));
    }

    renderer.Shutdown();
    return 0;
}
