#pragma once

#include "../../Engine/Graphics/Renderer/Renderer.h"

namespace NebulaApp
{
    // ImGui'yi aktif render backend'ine (D3D11 veya OpenGL) ve Win32 penceresine bağlar.
    // Engine'i ImGui'ye bağımlı kılmamak için bu katman Runtime tarafında durur.
    class ImGuiLayer
    {
    public:
        ImGuiLayer() = default;
        ~ImGuiLayer();

        ImGuiLayer(const ImGuiLayer&) = delete;
        ImGuiLayer& operator=(const ImGuiLayer&) = delete;

        // iniFile: pencere yerleşiminin saklandığı dosya (nullptr: saklanmaz; dışa aktarılan oyun).
        void Initialize(void* nativeWindow, const Nebula::Renderer& renderer, float dpiScale, const char* iniFile = "imgui_viewer.ini");
        void BeginFrame();
        void Render(); // sahne çizildikten sonra, EndFrame (Present) öncesinde çağrılır
        void Shutdown();

        bool WantsMouse() const;
        bool WantsKeyboard() const;

    private:
        Nebula::BackendType m_backend = Nebula::BackendType::OpenGL;
        bool m_initialized = false;
    };
}
