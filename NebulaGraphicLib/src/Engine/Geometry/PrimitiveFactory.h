#pragma once

#include "../Graphics/Renderer/Resources.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Nebula::Geometry {

struct Vec3 { float x{}, y{}, z{}; };

struct PrimitiveData {
    std::vector<Vec3> vertices;
    std::vector<uint32_t> triangles;
    std::vector<uint32_t> lines;
    bool pointCloud = false;
};

class IPrimitiveGenerator {
public:
    virtual ~IPrimitiveGenerator() = default;
    virtual std::string Name() const = 0;
    virtual PrimitiveData Generate() const = 0;
};

struct PrimitiveBuildOptions {
    bool wireframe = true;
    bool asPoints = false;
};

std::vector<std::shared_ptr<IPrimitiveGenerator>> CreateDefaultPrimitivePipeline();
MeshDescription BuildMeshDescription(const PrimitiveData& data, PrimitiveBuildOptions options);
PrimitiveData TransformPrimitive(const PrimitiveData& source, const Vec3& position, const Vec3& rotation, const Vec3& scale);

} // namespace Nebula::Geometry
