#pragma once

// Sahne dosyası (.nscene): okunabilir, satır tabanlı metin biçimi.
//
//   NebulaScene 1
//   name "Sahne"
//   environment
//     mode Physics
//     gravity 0 -9.8066500000000001 0
//     sun azimut yükseklik r g b şiddet
//     shadows açık haritaBoyutu mesafe
//     ambient gök.r g b zemin.r g b şiddet
//     fog yoğunluk r g b
//     ...
//   end
//   entity "Küp"
//     active 1
//     transform px py pz rx ry rz sx sy sz
//     mesh "Cube" 1
//     material r g b a metallic roughness er eg eb emissiveStrength normalScale occlusion uvScale alphaCutoff doubleSided
//     maps "taban" "metal-pürüzlülük" "normal" "örtme" "yayılım"
//     shadows cast receive
//     light r g b intensity range enabled
//     rigidbody m vx vy vz x y z useGravity mutualGravity kinematic
//     collider Sphere r e mu
//     rotator dx dy dz enabled
//     trail maxPoints spacing r g b a
//     physmat "steel" massFromVolume
//   end
//
// Sayılar %.17g ile yazılır: double değerler bit bit aynı geri okunur (IEEE 754 için 17 anlamlı basamak yeterlidir).
// Rijit cismin double konumu ayrıca saklanır; Transform'daki float konum yalnızca görüntü içindir.
// Bilinmeyen satırlar atlanır: biçime yeni alan eklemek eski dosyaları bozmaz.

#include "Scene.h"

#include <iosfwd>
#include <string>

namespace Nebula
{
    struct SceneSerializer
    {
        static bool Save(const Scene& scene, const std::string& path, std::string* error = nullptr);
        static bool Load(Scene& scene, const std::string& path, std::string* error = nullptr);

        static std::string ToText(const Scene& scene);
        static bool FromText(Scene& scene, const std::string& text, std::string* error = nullptr);

        // Tek nesne bloğu ("entity ... end"): sahne dosyası ve nesne varlığı (.nobject) dosyası ortak kullanır.
        static void WriteEntity(std::ostream& out, const Entity& entity);
        // Bir bileşen satırını okur (anahtar okunmuş olarak). Bilinmeyen anahtar yok sayılır (true).
        static bool ReadEntityLine(Entity& entity, const std::string& key, std::istringstream& in);

        // Biçim yardımcıları (tırnaklı dize, %.17g sayı).
        static std::string QuoteText(const std::string& text);
        static bool ReadQuotedText(std::istringstream& in, std::string& out);
        static std::string NumberText(double value);
    };
}
