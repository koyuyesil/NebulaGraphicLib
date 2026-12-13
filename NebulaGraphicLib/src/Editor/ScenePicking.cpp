#include "ScenePicking.h"

#include <cmath>
#include <limits>

namespace NebulaApp
{
    bool InvertMatrix(const Mat4& mat, Mat4& out)
    {
        // Kofaktör (adjugate) yöntemi: A⁻¹ = adj(A) / det(A). Sütun-öncelikli düzen; formül düzenden bağımsızdır
        // (transpozun tersi tersin transpozudur).
        const float* m = mat.m;
        float inv[16];
        inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
        inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
        inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
        inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
        inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
        inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
        inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
        inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
        inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
        inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
        inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
        inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
        inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
        inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
        inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
        inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
        const float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
        if (det == 0.0f || !std::isfinite(det)) return false;
        const float invDet = 1.0f / det;
        for (int i = 0; i < 16; ++i) out.m[i] = inv[i] * invDet;
        return true;
    }

    namespace
    {
        bool Unproject(const Mat4& inverse, float x, float y, float z, Vec3& out)
        {
            const float v[4] = { x, y, z, 1.0f };
            float r[4];
            for (int row = 0; row < 4; ++row)
                r[row] = inverse.At(row, 0) * v[0] + inverse.At(row, 1) * v[1] + inverse.At(row, 2) * v[2] + inverse.At(row, 3) * v[3];
            if (std::fabs(r[3]) < 1e-20f) return false;
            out = { r[0] / r[3], r[1] / r[3], r[2] / r[3] };
            return true;
        }

        // Möller–Trumbore: O + t D = (1-u-v) A + u B + v C. İki yüzlü (arka yüz de seçilir).
        bool RayTriangle(const Vec3& o, const Vec3& d, const Vec3& a, const Vec3& b, const Vec3& c, float& t)
        {
            const Vec3 e1 = b - a, e2 = c - a;
            const Vec3 p = Cross(d, e2);
            const float det = Dot(e1, p);
            if (std::fabs(det) < 1e-12f) return false;   // ışın üçgen düzlemine paralel
            const float invDet = 1.0f / det;
            const Vec3 s = o - a;
            const float u = Dot(s, p) * invDet;
            if (u < 0.0f || u > 1.0f) return false;
            const Vec3 q = Cross(s, e1);
            const float v = Dot(d, q) * invDet;
            if (v < 0.0f || u + v > 1.0f) return false;
            t = Dot(e2, q) * invDet;
            return t >= 0.0f;
        }

        // |O + t D|² = r² (küre orijinde).
        bool RaySphere(const Vec3& o, const Vec3& d, float r, float& t)
        {
            const float a = Dot(d, d), b = 2.0f * Dot(o, d), c = Dot(o, o) - r * r;
            const float disc = b * b - 4.0f * a * c;
            if (a <= 0.0f || disc < 0.0f) return false;
            const float sq = std::sqrt(disc);
            float t0 = (-b - sq) / (2.0f * a);
            if (t0 < 0.0f) t0 = (-b + sq) / (2.0f * a);
            if (t0 < 0.0f) return false;
            t = t0;
            return true;
        }
    }

    bool ScreenToHorizontalPlane(const Mat4& viewProjection, float ndcX, float ndcY, float planeY, Vec3& out)
    {
        Mat4 inverseVP;
        Vec3 nearPoint, farPoint;
        if (!InvertMatrix(viewProjection, inverseVP) || !Unproject(inverseVP, ndcX, ndcY, -1.0f, nearPoint) ||
            !Unproject(inverseVP, ndcX, ndcY, 1.0f, farPoint))
            return false;
        const float dy = farPoint.y - nearPoint.y;
        if (std::fabs(dy) < 1e-12f) return false;
        const float t = (planeY - nearPoint.y) / dy;   // yakın düzlemden uzak düzleme [0, 1]
        if (t < 0.0f) return false;
        out = { nearPoint.x + (farPoint.x - nearPoint.x) * t, planeY, nearPoint.z + (farPoint.z - nearPoint.z) * t };
        return true;
    }

    Nebula::EntityId PickEntity(const Nebula::Scene& scene, PrimitiveCache& meshes, const Mat4& viewProjection, const DVec3& origin,
        float ndcX, float ndcY, float creaseAngle)
    {
        Mat4 inverseVP;
        if (!InvertMatrix(viewProjection, inverseVP)) return Nebula::InvalidEntity;
        Vec3 nearPoint, farPoint;
        // Clip uzayı derinliği OpenGL kuralında [-1, 1] (ViewerMath.h; D3D shader'ı z'yi kendisi dönüştürür).
        if (!Unproject(inverseVP, ndcX, ndcY, -1.0f, nearPoint) || !Unproject(inverseVP, ndcX, ndcY, 1.0f, farPoint))
            return Nebula::InvalidEntity;

        // t, yakın düzlemden uzak düzleme [0, 1] parametresidir; model uzayına doğrusal dönüşümde aynı kalır.
        float bestTriangle = std::numeric_limits<float>::max(), bestBounds = std::numeric_limits<float>::max();
        Nebula::EntityId triangleHit = Nebula::InvalidEntity, boundsHit = Nebula::InvalidEntity;
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.meshRenderer || !e.meshRenderer->visible) continue;
            const int index = meshes.Find(e.meshRenderer->mesh);
            if (index < 0) continue;
            const PrimitiveEntry& entry = meshes.Get(static_cast<size_t>(index), false, creaseAngle);
            Mat4 inverseModel;
            if (!InvertMatrix(TransformMatrix(e.transform, origin), inverseModel)) continue;
            const Vec3 o = inverseModel.TransformPoint(nearPoint);
            const Vec3 d = inverseModel.TransformPoint(farPoint) - o;

            const auto& vertices = entry.data.vertices;
            const auto& triangles = entry.data.triangles;
            if (!entry.data.pointCloud && triangles.size() >= 3)
            {
                for (size_t i = 0; i + 2 < triangles.size(); i += 3)
                {
                    float t = 0.0f;
                    if (RayTriangle(o, d, vertices[triangles[i]], vertices[triangles[i + 1]], vertices[triangles[i + 2]], t) && t < bestTriangle)
                    {
                        bestTriangle = t;
                        triangleHit = e.id;
                    }
                }
            }
            else
            {
                float t = 0.0f;
                if (RaySphere(o, d, entry.bounds.radius, t) && t < bestBounds)
                {
                    bestBounds = t;
                    boundsHit = e.id;
                }
            }
        }
        // Yüzeyi olan nesne önceliklidir; yalnız çizgi/nokta nesneleri sınır küresiyle, başka isabet yoksa seçilir.
        return triangleHit != Nebula::InvalidEntity ? triangleHit : boundsHit;
    }
}
