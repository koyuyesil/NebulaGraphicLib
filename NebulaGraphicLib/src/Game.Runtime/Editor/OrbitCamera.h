#pragma once

// Editör kamerası: hedef etrafında yörünge (yaw/pitch/mesafe), perspektif veya ortografik izdüşüm.

#include "../ViewerMath.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    struct OrbitCamera
    {
        static constexpr float DegToRad = 3.14159265358979323846f / 180.0f;
        static constexpr float MinDistance = 0.2f;
        static constexpr float MaxDistance = 5000.0f;

        Vec3 target{ 0, 0, 0 };
        float distance = 4.5f;
        float yawDeg = 35.0f;
        float pitchDeg = 22.0f;
        float fovDeg = 50.0f;
        bool orthographic = false;

        Vec3 Eye() const
        {
            const float yaw = yawDeg * DegToRad;
            const float pitch = pitchDeg * DegToRad;
            const Vec3 offset{ std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw) };
            return target + offset * distance;
        }

        Mat4 View() const { return Mat4::LookAt(Eye(), target, { 0, 1, 0 }); }

        Mat4 Projection(float aspect, float sceneRadius) const
        {
            const float nearPlane = std::max(0.01f, distance * 0.01f);
            const float farPlane = distance + sceneRadius * 4.0f + 50.0f;
            if (orthographic)
            {
                const float halfHeight = distance * std::tan(fovDeg * DegToRad * 0.5f);
                return Mat4::Orthographic(halfHeight, aspect, nearPlane, farPlane);
            }
            return Mat4::Perspective(fovDeg * DegToRad, aspect, nearPlane, farPlane);
        }

        // Verilen yarıçaptaki küreyi görüş açısına sığdıracak mesafe.
        void Frame(float radius)
        {
            const float halfFov = std::max(5.0f, fovDeg) * DegToRad * 0.5f;
            distance = std::clamp(radius / std::sin(halfFov) * 1.6f, 0.5f, MaxDistance);
        }
    };
}
