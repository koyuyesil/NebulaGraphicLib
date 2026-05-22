#pragma once
#include "../Engine/Graphics/Renderer/Resources.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace NebulaApp {
struct Vec3 { float x{}, y{}, z{}; };
struct PrimitiveData { std::vector<Vec3> vertices; std::vector<uint32_t> triangles; std::vector<uint32_t> lines; bool pointCloud = false; };
class IPrimitiveGenerator { public: virtual ~IPrimitiveGenerator() = default; virtual std::string Name() const = 0; virtual PrimitiveData Generate() const = 0; };

std::vector<std::shared_ptr<IPrimitiveGenerator>> CreatePrimitivePipeline();
Nebula::MeshDescription BuildMesh(const PrimitiveData& data, bool wireframe);
Nebula::MeshDescription BuildPointMesh(const PrimitiveData& data);
}
