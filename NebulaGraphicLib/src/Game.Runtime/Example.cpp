#include "../Engine/Graphics/Backends/DirectX11/DirectX11Backend.h"
#include "../Engine/Graphics/Renderer/Renderer.h"
#include "App/EngineModules.h"

#include <windows.h>

#include <chrono>
#include <iostream>
#include <memory>
#include <stdexcept>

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
}

int main()
{
    constexpr uint32_t kWidth = 1280;
    constexpr uint32_t kHeight = 720;

    const HINSTANCE instance = GetModuleHandle(nullptr);
    const HWND window = CreateMainWindow(instance, static_cast<int>(kWidth), static_cast<int>(kHeight));

    Nebula::Renderer renderer(std::make_unique<Nebula::DirectX11Backend>());
    Nebula::BackendInitInfo init{};
    init.nativeWindow = window;
    init.width = kWidth;
    init.height = kHeight;
    init.antialiasingEnabled = true;
    renderer.Initialize(init);

    Nebula::ShaderDescription shader{
        Nebula::ShaderLanguage::HLSL,
        "struct VSIn{ float3 pos:POSITION; }; struct VSOut{ float4 pos:SV_POSITION; }; VSOut main(VSIn input){ VSOut o; o.pos=float4(input.pos,1.0); return o; }",
        "float4 main():SV_TARGET { return float4(0.0,1.0,1.0,1.0); }",
        "WireframeShader"
    };

    Nebula::App::MaterialSystem materials;
    materials.wireframeMaterial = renderer.CreateMaterial(renderer.CreateShader(shader));

    Nebula::App::GeometryFactory geometryFactory;
    Nebula::App::WireframePipeline wireframe(renderer);
    Nebula::App::InputSystem input;
    Nebula::App::DebugOverlay overlay;

    Nebula::App::TransformComponent objectTransform{};
    objectTransform.scale = {0.7f, 0.7f, 0.7f};
    Nebula::App::MeshType activeType = Nebula::App::MeshType::Icosphere;
    bool aaEnabled = true;

    auto meshSource = geometryFactory.CreateIcosphere(1);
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
            activeType = activeType == Nebula::App::MeshType::Icosphere ? Nebula::App::MeshType::UVSphere : Nebula::App::MeshType::Icosphere;
            meshSource = activeType == Nebula::App::MeshType::Icosphere ? geometryFactory.CreateIcosphere(1) : geometryFactory.CreateUVSphere(16, 24);
        }

        auto renderMesh = wireframe.BuildRenderMesh(*meshSource, objectTransform, 1.0f, true);
        renderer.BeginFrame(0, 0, 0, 1);
        renderer.Submit(renderMesh, materials.wireframeMaterial);
        renderer.Flush();
        renderer.EndFrame();

        const auto now = std::chrono::steady_clock::now();
        const float fps = 1.0f / std::chrono::duration<float>(now - lastTime).count();
        lastTime = now;
        std::cout << "\r" << overlay.Compose(fps, aaEnabled, activeType, objectTransform) << "       " << std::flush;
    }

    renderer.Shutdown();
    return 0;
}
