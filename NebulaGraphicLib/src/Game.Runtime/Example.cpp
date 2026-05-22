#include "../Engine/Graphics/Backends/OpenGL/OpenGLBackend.h"
#include "../Engine/Graphics/Renderer/Renderer.h"
#include "App/EngineModules.h"

#include <chrono>
#include <iostream>

int main()
{
    Nebula::Renderer renderer(std::make_unique<Nebula::OpenGLBackend>());
    Nebula::BackendInitInfo init{};
    init.width = 1280;
    init.height = 720;
    init.antialiasingEnabled = true;
    renderer.Initialize(init);

    Nebula::ShaderDescription shader{
        Nebula::ShaderLanguage::GLSL,
        "#version 330 core\nlayout(location=0) in vec3 a_Position; void main(){ gl_Position=vec4(a_Position,1.0); }",
        "#version 330 core\nout vec4 FragColor; void main(){ FragColor=vec4(0.0,1.0,1.0,1.0); }",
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

    for (;;)
    {
        input.Poll();
        if (input.aaTogglePressed) { aaEnabled = !aaEnabled; renderer.SetAntiAliasingEnabled(aaEnabled); }
        if (input.meshSwitchPressed)
        {
            activeType = activeType == Nebula::App::MeshType::Icosphere ? Nebula::App::MeshType::UVSphere : Nebula::App::MeshType::Icosphere;
            meshSource = activeType == Nebula::App::MeshType::Icosphere ? geometryFactory.CreateIcosphere(1) : geometryFactory.CreateUVSphere(16, 24);
        }

        auto renderMesh = wireframe.BuildRenderMesh(*meshSource, objectTransform, 1.0f, true);
        renderer.BeginFrame(0,0,0,1);
        renderer.Submit(renderMesh, materials.wireframeMaterial);
        renderer.Flush();
        renderer.EndFrame();

        const auto now = std::chrono::steady_clock::now();
        const float fps = 1.0f / std::chrono::duration<float>(now - lastTime).count();
        lastTime = now;
        std::cout << "\r" << overlay.Compose(fps, aaEnabled, activeType, objectTransform) << "       " << std::flush;
    }

    return 0;
}
