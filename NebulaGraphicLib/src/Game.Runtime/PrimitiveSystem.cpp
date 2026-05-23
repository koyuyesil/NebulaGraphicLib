#include "PrimitiveSystem.h"

#include "../Engine/Geometry/PrimitiveFactory.h"

namespace NebulaApp
{
std::vector<std::shared_ptr<IPrimitiveGenerator>> CreatePrimitivePipeline()
{
    return Nebula::Geometry::PrimitiveFactory::CreateDefaultPipeline();
}

Nebula::MeshDescription BuildMesh(const PrimitiveData& data, bool wireframe)
{
    return Nebula::Geometry::PrimitiveFactory::BuildMesh(data, wireframe);
}

Nebula::MeshDescription BuildPointMesh(const PrimitiveData& data)
{
    return Nebula::Geometry::PrimitiveFactory::BuildPointMesh(data);
}
}
