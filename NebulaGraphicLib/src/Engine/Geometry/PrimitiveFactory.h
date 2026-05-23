#pragma once

#include "IPrimitiveGenerator.h"
#include "../Graphics/Renderer/Resources.h"

#include <memory>
#include <vector>

namespace Nebula::Geometry
{
    class PrimitiveFactory
    {
    public:
        static std::vector<std::shared_ptr<IPrimitiveGenerator>> CreateDefaultPipeline();

        static MeshDescription BuildMesh(const PrimitiveData& data, bool wireframe);
        static MeshDescription BuildPointMesh(const PrimitiveData& data);
    };
}
