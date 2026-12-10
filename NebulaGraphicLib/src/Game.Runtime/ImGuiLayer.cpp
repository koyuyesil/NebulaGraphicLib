#include "ImGuiLayer.h"

#include "imgui.h"
#include "imgui_impl_win32.h"
#include "ImGuizmo.h"
#if defined(NEBULA_ENABLE_D3D11)
#include "imgui_impl_dx11.h"
#include <d3d11.h>
#endif
#if defined(NEBULA_ENABLE_OPENGL)
#include "imgui_impl_opengl3.h"
#endif

#include <stdexcept>

namespace NebulaApp
{
    namespace
    {
        void ApplyNebulaStyle(float dpiScale)
        {
            ImGui::StyleColorsDark();
            ImGuiStyle& style = ImGui::GetStyle();
            style.WindowRounding = 6.0f;
            style.FrameRounding = 4.0f;
            style.GrabRounding = 4.0f;
            style.WindowBorderSize = 1.0f;
            style.FramePadding = ImVec2(6.0f, 4.0f);
            style.ItemSpacing = ImVec2(8.0f, 5.0f);

            ImVec4* c = style.Colors;
            const ImVec4 accent(0.0f, 0.78f, 0.86f, 1.0f);
            c[ImGuiCol_WindowBg] = ImVec4(0.05f, 0.07f, 0.09f, 0.92f);
            c[ImGuiCol_TitleBg] = ImVec4(0.04f, 0.10f, 0.12f, 1.0f);
            c[ImGuiCol_TitleBgActive] = ImVec4(0.0f, 0.30f, 0.34f, 1.0f);
            c[ImGuiCol_Header] = ImVec4(0.0f, 0.38f, 0.42f, 0.55f);
            c[ImGuiCol_HeaderHovered] = ImVec4(0.0f, 0.50f, 0.56f, 0.80f);
            c[ImGuiCol_HeaderActive] = ImVec4(0.0f, 0.60f, 0.66f, 1.0f);
            c[ImGuiCol_FrameBg] = ImVec4(0.10f, 0.16f, 0.19f, 1.0f);
            c[ImGuiCol_FrameBgHovered] = ImVec4(0.12f, 0.26f, 0.30f, 1.0f);
            c[ImGuiCol_FrameBgActive] = ImVec4(0.14f, 0.34f, 0.38f, 1.0f);
            c[ImGuiCol_SliderGrab] = accent;
            c[ImGuiCol_SliderGrabActive] = ImVec4(0.4f, 0.95f, 1.0f, 1.0f);
            c[ImGuiCol_CheckMark] = accent;
            c[ImGuiCol_Button] = ImVec4(0.0f, 0.36f, 0.40f, 0.70f);
            c[ImGuiCol_ButtonHovered] = ImVec4(0.0f, 0.52f, 0.58f, 1.0f);
            c[ImGuiCol_ButtonActive] = ImVec4(0.0f, 0.64f, 0.70f, 1.0f);
            c[ImGuiCol_PlotLines] = accent;
            c[ImGuiCol_PlotHistogram] = accent;
            c[ImGuiCol_Separator] = ImVec4(0.0f, 0.40f, 0.45f, 0.6f);

            style.ScaleAllSizes(dpiScale);
            style.FontScaleDpi = dpiScale;
        }
    }

    ImGuiLayer::~ImGuiLayer()
    {
        Shutdown();
    }

    void ImGuiLayer::Initialize(void* nativeWindow, const Nebula::Renderer& renderer, float dpiScale)
    {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        // NavEnableKeyboard bilinçli olarak kapalı: açıkken odaktaki panel tüm klavyeyi
        // sahiplenir ve viewer kısayolları (M, F, WASD...) çalışmaz.
        io.IniFilename = "imgui_viewer.ini";
        // Kenetlenebilir (docking) pencereler: ImGui docking dalı (v1.92.8-docking).
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.ConfigWindowsMoveFromTitleBarOnly = true; // sahne penceresinde sürükleme kamerayı döndürsün, pencereyi taşımasın
        ApplyNebulaStyle(dpiScale);

        m_backend = renderer.GetBackendType();
        const Nebula::BackendNativeHandles handles = renderer.GetNativeHandles();

        if (m_backend == Nebula::BackendType::DirectX11)
        {
#if defined(NEBULA_ENABLE_D3D11)
            ImGui_ImplWin32_Init(nativeWindow);
            ImGui_ImplDX11_Init(static_cast<ID3D11Device*>(handles.device), static_cast<ID3D11DeviceContext*>(handles.context));
#else
            throw std::runtime_error("ImGuiLayer: D3D11 bu derlemede kapali.");
#endif
        }
        else
        {
#if defined(NEBULA_ENABLE_OPENGL)
            (void)handles;
            ImGui_ImplWin32_InitForOpenGL(nativeWindow);
            ImGui_ImplOpenGL3_Init("#version 330");
#else
            throw std::runtime_error("ImGuiLayer: OpenGL bu derlemede kapali.");
#endif
        }
        m_initialized = true;
    }

    void ImGuiLayer::BeginFrame()
    {
        if (!m_initialized) return;
#if defined(NEBULA_ENABLE_D3D11)
        if (m_backend == Nebula::BackendType::DirectX11) ImGui_ImplDX11_NewFrame();
#endif
#if defined(NEBULA_ENABLE_OPENGL)
        if (m_backend == Nebula::BackendType::OpenGL) ImGui_ImplOpenGL3_NewFrame();
#endif
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        ImGuizmo::BeginFrame();
    }

    void ImGuiLayer::Render()
    {
        if (!m_initialized) return;
        ImGui::Render();
#if defined(NEBULA_ENABLE_D3D11)
        if (m_backend == Nebula::BackendType::DirectX11) ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
#endif
#if defined(NEBULA_ENABLE_OPENGL)
        if (m_backend == Nebula::BackendType::OpenGL) ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
#endif
    }

    void ImGuiLayer::Shutdown()
    {
        if (!m_initialized) return;
#if defined(NEBULA_ENABLE_D3D11)
        if (m_backend == Nebula::BackendType::DirectX11) ImGui_ImplDX11_Shutdown();
#endif
#if defined(NEBULA_ENABLE_OPENGL)
        if (m_backend == Nebula::BackendType::OpenGL) ImGui_ImplOpenGL3_Shutdown();
#endif
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        m_initialized = false;
    }

    bool ImGuiLayer::WantsMouse() const
    {
        return m_initialized && ImGui::GetIO().WantCaptureMouse;
    }

    bool ImGuiLayer::WantsKeyboard() const
    {
        return m_initialized && ImGui::GetIO().WantCaptureKeyboard;
    }
}
