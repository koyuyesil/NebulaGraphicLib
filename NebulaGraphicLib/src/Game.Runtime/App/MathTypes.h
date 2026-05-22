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

        Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
        Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
        Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
        Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }

        static float Dot(const Vec3& a, const Vec3& b);
        static Vec3 Cross(const Vec3& a, const Vec3& b);
        static float Length(const Vec3& v);
        static Vec3 Normalize(const Vec3& v);
    };

    struct Mat4
    {
        std::array<float, 16> m{};

        static Mat4 Identity();
        static Mat4 Translation(const Vec3& t);
        static Mat4 Scale(const Vec3& s);
        static Mat4 Multiply(const Mat4& a, const Mat4& b);
    };
}
