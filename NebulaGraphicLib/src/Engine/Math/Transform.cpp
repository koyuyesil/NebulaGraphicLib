#include "Transform.h"
#include <algorithm>

namespace Nebula::Math {
namespace {
Vec3 RotateAroundX(Vec3 p, float a){ float s=std::sin(a),c=std::cos(a); return {p.x,p.y*c-p.z*s,p.y*s+p.z*c}; }
Vec3 RotateAroundY(Vec3 p, float a){ float s=std::sin(a),c=std::cos(a); return {p.x*c+p.z*s,p.y,-p.x*s+p.z*c}; }
Vec3 RotateAroundZ(Vec3 p, float a){ float s=std::sin(a),c=std::cos(a); return {p.x*c-p.y*s,p.x*s+p.y*c,p.z}; }
}
Vec3 ApplyRotation(Vec3 p, const Orientation& o){ p=RotateAroundX(p,o.pitch); p=RotateAroundY(p,o.yaw); return RotateAroundZ(p,o.roll); }
Vec3 ProjectToClipSpace(Vec3 point){ constexpr float cameraDistance=4.2f,focalLength=1.45f,nearPlane=0.1f,farPlane=20.0f; const float viewZ=point.z+cameraDistance; const float inverseZ=focalLength/std::max(0.05f,viewZ); const float depth=(viewZ-nearPlane)/(farPlane-nearPlane); return {point.x*inverseZ,point.y*inverseZ,depth*2.0f-1.0f}; }
}
