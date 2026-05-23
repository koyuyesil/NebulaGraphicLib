#pragma once

#include "../Engine/Geometry/PrimitiveFactory.h"

namespace NebulaApp {
using Vec3 = Nebula::Geometry::Vec3;
using PrimitiveData = Nebula::Geometry::PrimitiveData;
using IPrimitiveGenerator = Nebula::Geometry::IPrimitiveGenerator;

std::vector<std::shared_ptr<IPrimitiveGenerator>> CreatePrimitivePipeline();
Nebula::MeshDescription BuildMesh(const PrimitiveData& data, bool wireframe);
Nebula::MeshDescription BuildPointMesh(const PrimitiveData& data);
}
