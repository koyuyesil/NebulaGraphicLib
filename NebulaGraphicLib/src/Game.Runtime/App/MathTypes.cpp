#include "MathTypes.h"

namespace Nebula::App
{
    float Vec3::Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    Vec3 Vec3::Cross(const Vec3& a, const Vec3& b)
    {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    }
    float Vec3::Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }
    Vec3 Vec3::Normalize(const Vec3& v)
    {
        const float len = Length(v);
        return len > 0.0f ? Vec3{v.x / len, v.y / len, v.z / len} : Vec3{};
    }

    Mat4 Mat4::Identity() { Mat4 r{}; r.m = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; return r; }
    Mat4 Mat4::Translation(const Vec3& t) { Mat4 r = Identity(); r.m[12] = t.x; r.m[13] = t.y; r.m[14] = t.z; return r; }
    Mat4 Mat4::Scale(const Vec3& s) { Mat4 r = Identity(); r.m[0] = s.x; r.m[5] = s.y; r.m[10] = s.z; return r; }
    Mat4 Mat4::Multiply(const Mat4& a, const Mat4& b)
    {
        Mat4 r{};
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col)
            {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k)
                    sum += a.m[row * 4 + k] * b.m[k * 4 + col];
                r.m[row * 4 + col] = sum;
            }
        return r;
    }
}
