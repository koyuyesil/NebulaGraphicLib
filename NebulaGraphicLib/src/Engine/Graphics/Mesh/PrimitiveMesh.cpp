#include "PrimitiveMesh.h"

namespace Nebula::Geometry {
	MeshDescription BuildMeshDescription(const PrimitiveData& data, PrimitiveBuildOptions options) {
		MeshDescription m;
		m.layout = { {VertexAttributeSemantic::Position,0,0,3} };
		m.vertexStrideBytes = 3 * sizeof(float);
		for (const auto& v : data.vertices) { m.vertices.insert(m.vertices.end(), { v.x,v.y,v.z }); }
		if (options.asPoints || data.pointCloud) { m.topology = PrimitiveTopology::Points; m.indices.resize(data.vertices.size()); for (uint32_t i = 0; i < data.vertices.size(); ++i) m.indices[i] = i; return m; }
		if (options.wireframe) { m.indices = data.lines; m.topology = PrimitiveTopology::Lines; }
		else { m.indices = data.triangles; m.topology = PrimitiveTopology::Triangles; }
		return m;
	}
} // namespace Nebula::Geometry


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
