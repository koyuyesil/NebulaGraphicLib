#pragma once

// Sahne dosyası (.nscene): okunabilir, satır tabanlı metin biçimi.
//
//   NebulaScene 1
//   name "Sahne"
//   environment
//     mode Physics
//     gravity 0 -9.8066500000000001 0
//     ...
//   end
//   entity "Küp"
//     active 1
//     transform px py pz rx ry rz sx sy sz
//     mesh "Cube" 1
//     rigidbody m vx vy vz x y z useGravity mutualGravity kinematic
//     collider Sphere r e mu
//     rotator dx dy dz enabled
//     trail maxPoints spacing r g b a
//   end
//
// Sayılar %.17g ile yazılır: double değerler bit bit aynı geri okunur (IEEE 754 için 17 anlamlı basamak yeterlidir).
// Rijit cismin double konumu ayrıca saklanır; Transform'daki float konum yalnızca görüntü içindir.
// Bilinmeyen satırlar atlanır: biçime yeni alan eklemek eski dosyaları bozmaz.

#include "Scene.h"

#include <string>

namespace Nebula
{
    struct SceneSerializer
    {
        static bool Save(const Scene& scene, const std::string& path, std::string* error = nullptr);
        static bool Load(Scene& scene, const std::string& path, std::string* error = nullptr);

        static std::string ToText(const Scene& scene);
        static bool FromText(Scene& scene, const std::string& text, std::string* error = nullptr);
    };
}
