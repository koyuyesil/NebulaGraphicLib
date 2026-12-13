#include "BackendFactory.h"

#include "../../Engine/Graphics/Backends/DirectX11/DirectX11Backend.h"
#include "../../Engine/Graphics/Backends/OpenGL/OpenGLBackend.h"
#include "../Rendering/ViewerShaders.h"

namespace NebulaApp
{
    CreatedBackend CreateBackend(const std::string& name)
    {
        CreatedBackend out;
        if (name == "d3d11")
        {
            out.backend = std::make_unique<Nebula::DirectX11Backend>();
            out.viewerShader = CreateViewerShaderHLSL();
        }
        else
        {
            out.backend = std::make_unique<Nebula::OpenGLBackend>();
            out.viewerShader = CreateViewerShaderGLSL();
        }
        return out;
    }
}
