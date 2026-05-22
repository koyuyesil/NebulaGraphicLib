#pragma once

#include <array>
#include <cmath>

namespace Nebula::App
{
    struct Vec3
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };

    struct Mat4
    {
        std::array<float, 16> m{};

        static Mat4 Identity();
        static Mat4 Translation(const Vec3& t);
        static Mat4 Scale(const Vec3& s);
        static Mat4 RotationXYZ(const Vec3& euler);
        static Mat4 Multiply(const Mat4& a, const Mat4& b);
    };
}
