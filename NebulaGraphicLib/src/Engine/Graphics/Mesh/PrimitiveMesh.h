#pragma once

// Geometri verisini (PrimitiveData) GPU mesh tanımına (MeshDescription) çeviren köprü.
// Yön: Graphics -> Geometry. Geometri modülü grafik tiplerini bilmez.

#include "../../Geometry/PrimitiveFactory.h"
#include "../RenderCore/Resources.h"

#include <memory>
#include <vector>

namespace Nebula::Geometry {

struct PrimitiveBuildOptions {
    bool wireframe = true;
    bool asPoints = false;
};

MeshDescription BuildMeshDescription(const PrimitiveData& data, PrimitiveBuildOptions options);

} // namespace Nebula::Geometry

namespace NebulaApp {
using Vec3 = Nebula::Geometry::Vec3;
using PrimitiveData = Nebula::Geometry::PrimitiveData;
using IPrimitiveGenerator = Nebula::Geometry::IPrimitiveGenerator;

std::vector<std::shared_ptr<IPrimitiveGenerator>> CreatePrimitivePipeline();
Nebula::MeshDescription BuildMesh(const PrimitiveData& data, bool wireframe);
Nebula::MeshDescription BuildPointMesh(const PrimitiveData& data);
}
