#pragma once

#include "../Engine/Geometry/IPrimitiveGenerator.h"
#include "../Engine/Geometry/PrimitiveData.h"
#include "../Engine/Graphics/Renderer/Resources.h"

#include <memory>
#include <vector>

namespace NebulaApp
{
using Vec3 = Nebula::Geometry::Vec3;
using PrimitiveData = Nebula::Geometry::PrimitiveData;
using IPrimitiveGenerator = Nebula::Geometry::IPrimitiveGenerator;

std::vector<std::shared_ptr<IPrimitiveGenerator>> CreatePrimitivePipeline();
Nebula::MeshDescription BuildMesh(const PrimitiveData& data, bool wireframe);
Nebula::MeshDescription BuildPointMesh(const PrimitiveData& data);
}
