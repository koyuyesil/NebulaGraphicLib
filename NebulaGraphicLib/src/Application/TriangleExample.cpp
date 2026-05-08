#include "../Backends/DirectX11/DirectX11Backend.h"
#include "../Backends/OpenGL/OpenGLBackend.h"
#include "../Renderer/Renderer.h"

#include <iostream>
#include <memory>
#include <string>

namespace
{
    Nebula::MeshDescription CreateTriangleMesh()
    {
        Nebula::MeshDescription mesh;
        mesh.vertices = {
             0.0f,  0.5f, 0.0f,
             0.5f, -0.5f, 0.0f,
            -0.5f, -0.5f, 0.0f
        };
        mesh.indices = { 0, 1, 2 };
        mesh.vertexStrideBytes = 3 * sizeof(float);
        mesh.layout = {
            { Nebula::VertexAttributeSemantic::Position, 0, 0, 3 }
        };
        return mesh;
    }

    Nebula::ShaderDescription CreateOpenGLTriangleShader()
    {
        return Nebula::ShaderDescription{
            Nebula::ShaderLanguage::GLSL,
            R"glsl(
                #version 330 core
                layout(location = 0) in vec3 a_Position;
                void main()
                {
                    gl_Position = vec4(a_Position, 1.0);
                }
            )glsl",
            R"glsl(
                #version 330 core
                out vec4 FragColor;
                void main()
                {
                    FragColor = vec4(0.2, 0.7, 1.0, 1.0);
                }
            )glsl",
            "OpenGL Triangle Shader"
        };
    }

    Nebula::ShaderDescription CreateDirectXTriangleShader()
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
                };

                VSOutput VSMain(VSInput input)
                {
                    VSOutput output;
                    output.Position = float4(input.Position, 1.0f);
                    return output;
                }
            )hlsl",
            R"hlsl(
                float4 PSMain() : SV_TARGET
                {
                    return float4(0.2f, 0.7f, 1.0f, 1.0f);
                }
            )hlsl",
            "DirectX 11 Triangle Shader"
        };
    }
}

int main(int argc, char** argv)
{
    const std::string requestedBackend = argc > 1 ? argv[1] : "opengl";

    std::unique_ptr<Nebula::IRenderBackend> backend;
    Nebula::ShaderDescription shaderDescription;

    if (requestedBackend == "d3d11")
    {
        backend = std::make_unique<Nebula::DirectX11Backend>();
        shaderDescription = CreateDirectXTriangleShader();
    }
    else
    {
        backend = std::make_unique<Nebula::OpenGLBackend>();
        shaderDescription = CreateOpenGLTriangleShader();
    }

    Nebula::Renderer renderer(std::move(backend));

    // A real application layer supplies a Win32 HWND for DirectX 11 or a current OpenGL context here.
    renderer.Initialize(Nebula::BackendInitInfo{});

    auto mesh = renderer.CreateMesh(CreateTriangleMesh());
    auto shader = renderer.CreateShader(shaderDescription);
    auto material = renderer.CreateMaterial(shader);

    renderer.BeginFrame(0.02f, 0.02f, 0.04f, 1.0f);
    renderer.Submit(mesh, material);
    renderer.Flush();
    renderer.EndFrame();
    renderer.Shutdown();

    std::cout << "Submitted one triangle through the " << requestedBackend << " backend.\n";
    return 0;
}
