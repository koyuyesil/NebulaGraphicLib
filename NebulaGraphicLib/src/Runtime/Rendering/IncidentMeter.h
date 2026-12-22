#pragma once

// Gelen ışık ölçümü (ISO 2720, düz alıcı): kameranın bulunduğu noktadaki Güneş aydınlığı E (lx). Kamera algılayıcısının
// otomatik pozlaması uzayda bununla yapılır: EV100 = log2(E S / C), S = 100, C = 250 (PostProcessChain). Yansıyan ışık
// ölçümü kadrajın ortalamasını alır; kadrajın çoğu siyah uzay olunca güneşli küçük cisimleri aşırı pozlar.
//  - Tutulma: Güneş noktasal kaynak, gölge silindirik model (Vallado, "Fundamentals of Astrodynamics and Applications"
//    4. bs. §5.3, cylindrical shadow): Güneş'e giden ışın bir gök cismine çarpıyorsa E = 0.
//  - E, sahnenin güneş aydınlığıdır (SceneEnvironment::sunIlluminanceLux); çizici de Güneş'i bu sabit aydınlıkla çizdiği
//    için ölçüm sahnenin ışığıyla tutarlıdır.
//  - Kamera bir atmosferin içindeyse (AtmosphereComponent: ekvator yarıçapı + üst sınır) gökyüzü de aydınlatır: gelen ışık
//    ölçümü yapılmaz (−1), yansıyan ölçüm sürer.

#include "../../Engine/Math/Vector.h"

namespace Nebula { class Scene; }

namespace NebulaApp
{
    // lx; −1: ölçüm yok (gök çerçevesiz sahne ya da kamera atmosferde).
    double IncidentIlluminance(const Nebula::Scene& scene, const Nebula::Math::DVec3& camera);
}
