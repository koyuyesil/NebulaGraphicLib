#pragma once

// Gök cismi arazisi ağı: "terrain:<nesne adı>" mesh adı, o adlı nesnenin kraterli küre çarpıştırıcısından üretilir
// (CraterTerrain::Height; fizik ve ışın aynı fonksiyonu kullanır, görünen yüzey çarpışma yüzeyidir).
//
// Ağ, "Planet Surface" başlığıyla aynı düzendedir: yerel birim = küre yarıçapı R, tepe noktası orijinde, küre merkezi
// (0, −1, 0). Mesh nesnesi tepe noktasına konur, ölçeği R'dir ve dönmez; çarpıştırıcı nesnesi küre merkezindedir.
// Halkalar geometrik aralıklıdır (halka aralığı ≈ çevresel aralık = 2π θ / N): çözünürlük tepeden uzaklıkla orantılı
// azalır, bu da iniş bölgesinden bakan gözün gördüğü açısal çözünürlüğe denktir (uzaktaki kraterler büyük olmalıdır:
// yarıçap ≳ 0,06 × uzaklık, bkz. MinimumCraterRadius).
// Köşe konumu tepeye göre yazılır: y = −2 sin²(θ/2) + (h/R) cos θ (iptalsiz; float duyarlığı tepede korunur).
// Normaller yükseklik fonksiyonunun analitik eğiminden (CraterTerrain::SurfaceNormal).

#include "../../Engine/Geometry/PrimitiveFactory.h"
#include "../../Engine/Scene/Scene.h"

#include <cstdint>
#include <string>

namespace NebulaApp
{
    namespace TerrainMesh
    {
        constexpr const char* Prefix = "terrain:";
        constexpr int Segments = 512;            // halka başına köşe
        constexpr double ThetaMin = 4.0e-7;      // rad: ilk halka (Ay'da ~0,7 m)
        constexpr double ThetaMax = 0.04;        // rad: başlığın açısal yarıçapı (Ay'da ~70 km)

        inline bool IsTerrainMesh(const std::string& mesh) { return mesh.rfind(Prefix, 0) == 0; }
        inline std::string SourceOf(const std::string& mesh) { return IsTerrainMesh(mesh) ? mesh.substr(8) : std::string(); }
        // Tepeden s metre uzaktaki bir kraterin ağda en az ~5 köşe aralığıyla çizilmesi için gereken yarıçap (m).
        inline double MinimumCraterRadius(double s) { return 5.0 * 2.0 * 3.14159265358979323846 / Segments * s; }

        // Kraterlerin ve yarıçapın özeti (değişince ağ yeniden üretilir).
        uint64_t Fingerprint(const Nebula::ColliderComponent& collider, double worldRadius);
        Nebula::Geometry::PrimitiveData Build(const Nebula::ColliderComponent& collider, double worldRadius);
    }
}
