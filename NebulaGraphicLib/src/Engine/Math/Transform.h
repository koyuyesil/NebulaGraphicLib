#pragma once
#include <cmath>

namespace Nebula::Math {
constexpr float Pi = 3.14159265358979323846f;
struct Vec3 { float x = 0.0f, y = 0.0f, z = 0.0f; };
struct Orientation { float pitch = 0.0f, yaw = 0.0f, roll = 0.0f; };
struct Transform { Vec3 position{}; Orientation orientation{}; Vec3 scale{1.0f,1.0f,1.0f}; };
Vec3 ApplyRotation(Vec3 p, const Orientation& o);
Vec3 ProjectToClipSpace(Vec3 point);
}
