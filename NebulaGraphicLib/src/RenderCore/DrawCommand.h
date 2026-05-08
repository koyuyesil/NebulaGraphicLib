#pragma once

#include "../Renderer/Resources.h"

#include <memory>

namespace Nebula
{
    struct DrawCommand
    {
        std::shared_ptr<Mesh> mesh;
        std::shared_ptr<Material> material;
    };
}
