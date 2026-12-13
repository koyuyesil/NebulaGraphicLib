#pragma once

// Ayardaki backend adından ("d3d11" / "opengl") render backend'i ve görüntüleyici shader'ının o dildeki halini üretir.

#include "../../Engine/Graphics/Backends/IRenderBackend.h"

#include <memory>
#include <string>

namespace NebulaApp
{
    struct CreatedBackend
    {
        std::unique_ptr<Nebula::IRenderBackend> backend;
        Nebula::ShaderDescription viewerShader;
    };

    CreatedBackend CreateBackend(const std::string& name);
}
