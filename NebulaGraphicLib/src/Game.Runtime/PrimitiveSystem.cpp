#include "PrimitiveSystem.h"

namespace NebulaApp {
std::vector<std::shared_ptr<IPrimitiveGenerator>> CreatePrimitivePipeline() {
    return Nebula::Geometry::CreateDefaultPrimitivePipeline();
}

Nebula::MeshDescription BuildMesh(const PrimitiveData& data, bool wireframe) {
    Nebula::Geometry::PrimitiveBuildOptions options{}; options.wireframe = wireframe; return Nebula::Geometry::BuildMeshDescription(data, options);
}

Nebula::MeshDescription BuildPointMesh(const PrimitiveData& data) {
    Nebula::Geometry::PrimitiveBuildOptions options{}; options.asPoints = true; return Nebula::Geometry::BuildMeshDescription(data, options);
}
}
