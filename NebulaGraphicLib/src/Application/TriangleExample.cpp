#include "../Backends/DirectX11/DirectX11Backend.h"
#include "../Backends/OpenGL/OpenGLBackend.h"
#include "../Renderer/Renderer.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#endif

namespace
{
    constexpr float Pi = 3.14159265358979323846f;
    constexpr float FixedFrameTimeSeconds = 1.0f / 60.0f;
    constexpr float RotationSpeedRadiansPerSecond = Pi / 3.0f;

    constexpr uint32_t WindowWidth = 1280;
    constexpr uint32_t WindowHeight = 720;

#if defined(_WIN32)
    LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(window, message, wParam, lParam);
        }
    }

    class ExampleWindow
    {
    public:
        ExampleWindow(uint32_t width, uint32_t height)
        {
            const HINSTANCE instance = GetModuleHandleW(nullptr);

            WNDCLASSEXW windowClass{};
            windowClass.cbSize = sizeof(windowClass);
            windowClass.lpfnWndProc = WindowProcedure;
            windowClass.hInstance = instance;
            windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            windowClass.lpszClassName = L"NebulaGraphicLibExampleWindow";

            if (!RegisterClassExW(&windowClass))
            {
                throw std::runtime_error("RegisterClassExW failed for the example window.");
            }

            RECT windowRectangle{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
            AdjustWindowRect(&windowRectangle, WS_OVERLAPPEDWINDOW, FALSE);

            m_handle = CreateWindowExW(
                0,
                windowClass.lpszClassName,
                L"Nebula Graphic Lib - Rotating Prism",
                WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                CW_USEDEFAULT,
                CW_USEDEFAULT,
                windowRectangle.right - windowRectangle.left,
                windowRectangle.bottom - windowRectangle.top,
                nullptr,
                nullptr,
                instance,
                nullptr);

            if (!m_handle)
            {
                throw std::runtime_error("CreateWindowExW failed for the example window.");
            }

            ShowWindow(m_handle, SW_SHOW);
        }

        HWND GetHandle() const
        {
            return m_handle;
        }

        bool PumpMessages()
        {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                if (message.message == WM_QUIT)
                {
                    return false;
                }

                TranslateMessage(&message);
                DispatchMessageW(&message);
            }

            return true;
        }

    private:
        HWND m_handle = nullptr;
    };
#endif

    struct Vec3
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };

    Vec3 RotateAroundX(Vec3 point, float angleRadians)
    {
        const float sine = std::sin(angleRadians);
        const float cosine = std::cos(angleRadians);
        return Vec3{
            point.x,
            point.y * cosine - point.z * sine,
            point.y * sine + point.z * cosine
        };
    }

    Vec3 RotateAroundY(Vec3 point, float angleRadians)
    {
        const float sine = std::sin(angleRadians);
        const float cosine = std::cos(angleRadians);
        return Vec3{
            point.x * cosine + point.z * sine,
            point.y,
            -point.x * sine + point.z * cosine
        };
    }

    Vec3 RotateAroundZ(Vec3 point, float angleRadians)
    {
        const float sine = std::sin(angleRadians);
        const float cosine = std::cos(angleRadians);
        return Vec3{
            point.x * cosine - point.y * sine,
            point.x * sine + point.y * cosine,
            point.z
        };
    }

    Vec3 RotateOnAllAxes(Vec3 point, float angleRadians)
    {
        point = RotateAroundX(point, angleRadians);
        point = RotateAroundY(point, angleRadians);
        return RotateAroundZ(point, angleRadians);
    }

    Vec3 ProjectToClipSpace(Vec3 point)
    {
        constexpr float cameraDistance = 3.0f;
        constexpr float focalLength = 1.3f;
        constexpr float nearPlane = 0.1f;
        constexpr float farPlane = 10.0f;

        const float viewZ = point.z + cameraDistance;
        const float inverseZ = focalLength / viewZ;
        const float depth = (viewZ - nearPlane) / (farPlane - nearPlane);

        return Vec3{
            point.x * inverseZ,
            point.y * inverseZ,
            depth * 2.0f - 1.0f
        };
    }

    Nebula::MeshDescription CreateRotatingSquarePrismMesh(float timeSeconds)
    {
        constexpr std::array<Vec3, 8> prismCorners = {
            Vec3{ -0.7f, -0.7f, -0.7f },
            Vec3{  0.7f, -0.7f, -0.7f },
            Vec3{  0.7f,  0.7f, -0.7f },
            Vec3{ -0.7f,  0.7f, -0.7f },
            Vec3{ -0.7f, -0.7f,  0.7f },
            Vec3{  0.7f, -0.7f,  0.7f },
            Vec3{  0.7f,  0.7f,  0.7f },
            Vec3{ -0.7f,  0.7f,  0.7f }
        };

        Nebula::MeshDescription mesh;
        mesh.vertices.reserve(prismCorners.size() * 3);

        const float angle = timeSeconds * RotationSpeedRadiansPerSecond;
        for (const Vec3& corner : prismCorners)
        {
            const Vec3 projected = ProjectToClipSpace(RotateOnAllAxes(corner, angle));
            mesh.vertices.push_back(projected.x);
            mesh.vertices.push_back(projected.y);
            mesh.vertices.push_back(projected.z);
        }

        mesh.indices = {
            0, 1, 2, 0, 2, 3, // Back square face
            4, 6, 5, 4, 7, 6, // Front square face
            0, 4, 5, 0, 5, 1, // Bottom face
            3, 2, 6, 3, 6, 7, // Top face
            1, 5, 6, 1, 6, 2, // Right face
            0, 3, 7, 0, 7, 4  // Left face
        };
        mesh.vertexStrideBytes = 3 * sizeof(float);
        mesh.layout = {
            { Nebula::VertexAttributeSemantic::Position, 0, 0, 3 }
        };
        return mesh;
    }

    Nebula::ShaderDescription CreateOpenGLPrismShader()
    {
        return Nebula::ShaderDescription{
            Nebula::ShaderLanguage::GLSL,
            R"glsl(
                #version 330 core
                layout(location = 0) in vec3 a_Position;
                out vec3 v_Color;

                void main()
                {
                    gl_Position = vec4(a_Position, 1.0);
                    v_Color = a_Position * 0.5 + vec3(0.5);
                }
            )glsl",
            R"glsl(
                #version 330 core
                in vec3 v_Color;
                out vec4 FragColor;

                void main()
                {
                    FragColor = vec4(v_Color, 1.0);
                }
            )glsl",
            "OpenGL Rotating Square Prism Shader"
        };
    }

    Nebula::ShaderDescription CreateDirectXPrismShader()
    {
        return Nebula::ShaderDescription{
            Nebula::ShaderLanguage::HLSL,
            R"hlsl(
                struct VSInput
                {
                    float3 Position : POSITION;
                };

                struct VSOutput
                {
                    float4 Position : SV_POSITION;
                    float3 Color : COLOR0;
                };

                VSOutput VSMain(VSInput input)
                {
                    VSOutput output;
                    output.Position = float4(input.Position.xy, input.Position.z * 0.5f + 0.5f, 1.0f);
                    output.Color = input.Position * 0.5f + float3(0.5f, 0.5f, 0.5f);
                    return output;
                }
            )hlsl",
            R"hlsl(
                struct PSInput
                {
                    float4 Position : SV_POSITION;
                    float3 Color : COLOR0;
                };

                float4 PSMain(PSInput input) : SV_TARGET
                {
                    return float4(input.Color, 1.0f);
                }
            )hlsl",
            "DirectX 11 Rotating Square Prism Shader"
        };
    }
}

int main(int argc, char** argv)
{
#if defined(_WIN32)
    const std::string defaultBackend = "d3d11";
#else
    const std::string defaultBackend = "opengl";
#endif
    const std::string requestedBackend = argc > 1 ? argv[1] : defaultBackend;
    const uint32_t frameCount = argc > 2 ? static_cast<uint32_t>(std::stoul(argv[2])) : 360;

    std::unique_ptr<Nebula::IRenderBackend> backend;
    Nebula::ShaderDescription shaderDescription;

    if (requestedBackend == "d3d11")
    {
        backend = std::make_unique<Nebula::DirectX11Backend>();
        shaderDescription = CreateDirectXPrismShader();
    }
    else
    {
        backend = std::make_unique<Nebula::OpenGLBackend>();
        shaderDescription = CreateOpenGLPrismShader();
    }

#if defined(_WIN32)
    std::unique_ptr<ExampleWindow> window;
    if (requestedBackend == "d3d11")
    {
        window = std::make_unique<ExampleWindow>(WindowWidth, WindowHeight);
    }
#endif

    Nebula::Renderer renderer(std::move(backend));

    Nebula::BackendInitInfo initInfo{};
    initInfo.width = WindowWidth;
    initInfo.height = WindowHeight;
#if defined(_WIN32)
    if (window)
    {
        initInfo.nativeWindow = window->GetHandle();
    }
#endif
    renderer.Initialize(initInfo);

    auto shader = renderer.CreateShader(shaderDescription);
    auto material = renderer.CreateMaterial(shader);

    for (uint32_t frameIndex = 0; frameIndex < frameCount; ++frameIndex)
    {
#if defined(_WIN32)
        if (window && !window->PumpMessages())
        {
            break;
        }
#endif

        const float animationTime = static_cast<float>(frameIndex) * FixedFrameTimeSeconds;
        auto mesh = renderer.CreateMesh(CreateRotatingSquarePrismMesh(animationTime));

        renderer.BeginFrame(0.02f, 0.02f, 0.04f, 1.0f);
        renderer.Submit(mesh, material);
        renderer.Flush();
        renderer.EndFrame();

        std::this_thread::sleep_for(std::chrono::duration<float>(FixedFrameTimeSeconds));
    }

    renderer.Shutdown();

    std::cout << "Submitted " << frameCount << " rotating square prism frames through the "
        << requestedBackend << " backend.\n";
    return 0;
}
