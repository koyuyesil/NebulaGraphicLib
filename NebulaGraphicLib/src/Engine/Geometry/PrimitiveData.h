#pragma once

#include <cstdint>
#include <vector>

namespace Nebula::Geometry
{
    struct Vec3
    {
        float x{};
        float y{};
        float z{};
    };

    struct PrimitiveData
    {
        std::vector<Vec3> vertices;
        std::vector<uint32_t> triangles;
        std::vector<uint32_t> lines;
        bool pointCloud = false;
    };
}
