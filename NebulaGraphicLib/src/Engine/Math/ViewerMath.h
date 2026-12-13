#pragma once

// Viewer için küçük, bağımlılıksız matris yardımcıları.
// Kural: sağ el koordinat sistemi, kamera -Z'ye bakar, matrisler sütun-öncelikli (column-major),
// clip-space derinliği OpenGL kuralında [-1, 1]. D3D11 shader'ı z'yi [0, 1]'e kendisi dönüştürür.

#include "Vector.h"

#include <cmath>

// Operatörler Vec3'ün kendi ad alanında tanımlı ki ADL (argümana bağlı arama) her yerden bulsun.
namespace Nebula::Math
{
    inline Vec3 operator+(const Vec3& a, const Vec3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
    inline Vec3 operator-(const Vec3& a, const Vec3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
    inline Vec3 operator*(const Vec3& a, float s) { return { a.x * s, a.y * s, a.z * s }; }
    inline float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    inline Vec3 Cross(const Vec3& a, const Vec3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    inline float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }
    inline Vec3 Normalize(const Vec3& v)
    {
        const float len = Length(v);
        return len > 1e-6f ? v * (1.0f / len) : Vec3{};
    }

    inline DVec3 operator+(const DVec3& a, const DVec3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
    inline DVec3 operator-(const DVec3& a, const DVec3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
    inline DVec3 operator*(const DVec3& a, double s) { return { a.x * s, a.y * s, a.z * s }; }
    inline double Dot(const DVec3& a, const DVec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    inline double Length(const DVec3& v) { return std::sqrt(Dot(v, v)); }
    // double → float yalnız açıkça (kameraya göreli küçük farklar için).
    inline Vec3 ToFloat(const DVec3& v) { return { static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) }; }
}

namespace NebulaApp
{
    using Vec3 = Nebula::Math::Vec3;
    using DVec3 = Nebula::Math::DVec3;
    using Nebula::Math::ToFloat;
    using Nebula::Math::Dot;
    using Nebula::Math::Cross;
    using Nebula::Math::Length;
    using Nebula::Math::Normalize;

    struct Mat4
    {
        // m[col * 4 + row]
        float m[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };

        static Mat4 Identity() { return {}; }

        float& At(int row, int col) { return m[col * 4 + row]; }
        float At(int row, int col) const { return m[col * 4 + row]; }

        friend Mat4 operator*(const Mat4& a, const Mat4& b)
        {
            Mat4 r;
            for (int c = 0; c < 4; ++c)
                for (int rr = 0; rr < 4; ++rr)
                {
                    float sum = 0.0f;
                    for (int k = 0; k < 4; ++k) sum += a.At(rr, k) * b.At(k, c);
                    r.At(rr, c) = sum;
                }
            return r;
        }

        Vec3 TransformPoint(const Vec3& p) const
        {
            return {
                At(0,0) * p.x + At(0,1) * p.y + At(0,2) * p.z + At(0,3),
                At(1,0) * p.x + At(1,1) * p.y + At(1,2) * p.z + At(1,3),
                At(2,0) * p.x + At(2,1) * p.y + At(2,2) * p.z + At(2,3)
            };
        }

        static Mat4 Translation(const Vec3& t)
        {
            Mat4 r;
            r.At(0, 3) = t.x; r.At(1, 3) = t.y; r.At(2, 3) = t.z;
            return r;
        }

        static Mat4 Scale(const Vec3& s)
        {
            Mat4 r;
            r.At(0, 0) = s.x; r.At(1, 1) = s.y; r.At(2, 2) = s.z;
            return r;
        }

        static Mat4 RotationX(float a)
        {
            Mat4 r; const float c = std::cos(a), s = std::sin(a);
            r.At(1, 1) = c; r.At(1, 2) = -s; r.At(2, 1) = s; r.At(2, 2) = c;
            return r;
        }

        static Mat4 RotationY(float a)
        {
            Mat4 r; const float c = std::cos(a), s = std::sin(a);
            r.At(0, 0) = c; r.At(0, 2) = s; r.At(2, 0) = -s; r.At(2, 2) = c;
            return r;
        }

        static Mat4 RotationZ(float a)
        {
            Mat4 r; const float c = std::cos(a), s = std::sin(a);
            r.At(0, 0) = c; r.At(0, 1) = -s; r.At(1, 0) = s; r.At(1, 1) = c;
            return r;
        }

        static Mat4 Perspective(float fovYRadians, float aspect, float nearPlane, float farPlane)
        {
            Mat4 r;
            const float f = 1.0f / std::tan(fovYRadians * 0.5f);
            r.At(0, 0) = f / aspect;
            r.At(1, 1) = f;
            r.At(2, 2) = (farPlane + nearPlane) / (nearPlane - farPlane);
            r.At(2, 3) = (2.0f * farPlane * nearPlane) / (nearPlane - farPlane);
            r.At(3, 2) = -1.0f;
            r.At(3, 3) = 0.0f;
            return r;
        }

        static Mat4 Orthographic(float halfHeight, float aspect, float nearPlane, float farPlane)
        {
            Mat4 r;
            const float halfWidth = halfHeight * aspect;
            r.At(0, 0) = 1.0f / halfWidth;
            r.At(1, 1) = 1.0f / halfHeight;
            r.At(2, 2) = -2.0f / (farPlane - nearPlane);
            r.At(2, 3) = -(farPlane + nearPlane) / (farPlane - nearPlane);
            return r;
        }

        static Mat4 LookAt(const Vec3& eye, const Vec3& target, const Vec3& up)
        {
            const Vec3 f = Normalize(target - eye);
            Vec3 s = Cross(f, up);
            if (Length(s) < 1e-5f) s = Cross(f, Vec3{ 0, 0, 1 }); // yukarı vektörüne paralel bakış
            s = Normalize(s);
            const Vec3 u = Cross(s, f);
            Mat4 r;
            r.At(0, 0) = s.x;  r.At(0, 1) = s.y;  r.At(0, 2) = s.z;  r.At(0, 3) = -Dot(s, eye);
            r.At(1, 0) = u.x;  r.At(1, 1) = u.y;  r.At(1, 2) = u.z;  r.At(1, 3) = -Dot(u, eye);
            r.At(2, 0) = -f.x; r.At(2, 1) = -f.y; r.At(2, 2) = -f.z; r.At(2, 3) = Dot(f, eye);
            return r;
        }
    };
}
