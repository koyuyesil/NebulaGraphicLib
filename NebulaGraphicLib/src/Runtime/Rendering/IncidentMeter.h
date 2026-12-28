#pragma once

// Gelen ışık ölçümü (ISO 2720, düz alıcı): kameranın bulunduğu noktadaki aydınlık E (lx). Kamera algılayıcısının
// otomatik pozlaması uzayda bununla yapılır: EV100 = log2(E S / C), S = 100, C = 250 (PostProcessChain). Yansıyan ışık
// ölçümü kadrajın ortalamasını alır; kadrajın çoğu siyah uzay olunca güneşli küçük cisimleri aşırı pozlar.
//  - Güneş: E = ν E_güneş. ν, Güneş diskinin gök cismince örtülmeyen payıdır (konik gölge: tam gölge ve yarı gölge;
//    Montenbruck & Gill, "Satellite Orbits" §3.4.2, denk. 3.85–3.87). Alçak yörüngede geçiş birkaç saniye sürer.
//  - Yakındaki lambalar (LightComponent): E = I / d², menzil penceresi çizicininkiyle aynı (Karis 2013).
//  - E_güneş, sahnenin güneş aydınlığıdır (SceneEnvironment::sunIlluminanceLux); çizici de Güneş'i bu sabit aydınlıkla
//    çizdiği için ölçüm sahnenin ışığıyla tutarlıdır.
//  - Kamera bir atmosferin içindeyse (AtmosphereComponent: ekvator yarıçapı + üst sınır) gökyüzü de aydınlatır: gelen ışık
//    ölçümü yapılmaz (−1), yansıyan ölçüm sürer.

#include "../../Engine/Math/Vector.h"

namespace Nebula { class Scene; }

namespace NebulaApp
{
    // Güneş diskinin görünen payı ν ∈ [0, 1]; gök çerçevesiz sahnede 1.
    double SunVisibleFraction(const Nebula::Scene& scene, const Nebula::Math::DVec3& point);

    // Araç lambalarının ortam ışığına göre kısılması (ışık algılayıcılı kısıcı): gündüz tam güç, gölgede gece gücü. Çarpan
    // max(ν, gece / gündüz). Gece ışıklılığı NightLampLuminance: ILP PLG05 "Brightness of Illuminated Advertisements" gece
    // sınırları (300 cd/m² düzeyi, ışıma gücü 4 olan lambada). YAKLAŞIK: gerçek kısıcının eğrisi yerine doğrusal pay.
    constexpr double NightLampLuminance = 75.0;   // cd/m², ışıma gücü 1 için
    double LampDimming(const Nebula::Scene& scene, const Nebula::Math::DVec3& point);

    // lx; −1: ölçüm yok (gök çerçevesiz sahne ya da kamera atmosferde).
    double IncidentIlluminance(const Nebula::Scene& scene, const Nebula::Math::DVec3& camera);
}
