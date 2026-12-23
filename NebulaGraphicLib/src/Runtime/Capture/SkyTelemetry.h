#pragma once

// Gökyüzü doğrulaması (yakalama telemetrisi): Dünya'nın herhangi bir noktasındaki gözlemcinin gördüğü gök.
//
//  - ApplyObserverSite: gök çerçeveli (Physics/CelestialFrame) Dünya sahnesinde gözlem yerini ve anı değiştirir.
//    Coğrafi (jeodezik) enlem, çerçevenin istediği jeosentrik enleme çevrilir: tan ψ = (b/a)² tan φ (WGS 84). Gözlemci
//    elipsoidin üstünde verilen yükseklikte, yerel başucunda (+Y) durur. UTC → Jülyen günü: Meeus, "Astronomical
//    Algorithms" 2. bs. böl. 7. Motor TT ≈ UT alır (fark ~69 s: Ay'da ≤ 0,04°).
//  - SkyToJson: Güneş, Ay, gezegenler ve parlak yıldızlar için yerel ufukta azimut (kuzeyden doğuya), yükseklik,
//    açısal çap, uzaklık ve kamerada piksel konumu. Cisimler sahnedeki konumlarından (efemeris), yıldızlar kataloğun
//    J2000 yönünden (özdevinimli; StarField::ApparentDirection) çerçeve dönüşümüyle (CelestialFrame::FrameAt) —
//    yıldız çiziminden ayrı bir yol: görüntüdeki yıldızla bu konum uyuşmalıdır. Kırılma (refraksiyon) yoktur.
// Elle doğrulama: aynı yer/an için Stellarium vb. ile azimut/yükseklik karşılaştırılır; oyunun Tools/sky_overlay.py beklenen
// konumları görüntünün üstüne çizer.

#include "../Camera/OrbitCamera.h"
#include "../Core/Json.h"

#include <string>

namespace Nebula { class Scene; }

namespace NebulaApp
{
    // "YYYY-MM-DDTHH:MM[:SS][Z]" → Jülyen günü (UTC). Geçersizse false.
    bool ParseUtcToJulianDate(const std::string& text, double& jd);

    // Gözlem yeri ve anı. simulationTime: sahnenin şimdiki fizik saati (epochJd buna göre kaydırılır). Gözlemcinin sahne
    // konumunu döner (çerçeve sahnenin orijinindeki yüzey noktasıdır). Sahne gök çerçeveli değilse false.
    bool ApplyObserverSite(Nebula::Scene& scene, double latitudeDeg, double longitudeDeg, double heightM, double utcJd,
        double simulationTime, DVec3& observer);

    // Sahnedeki bir gök cisminin (ad) gözlemciden yerel azimut/yüksekliği (derece). Yoksa false.
    bool BodyHorizon(const Nebula::Scene& scene, const std::string& name, const DVec3& eye, double& azimuthDeg, double& altitudeDeg);

    // Kamera yönü: azimut/yükseklik → OrbitCamera yaw/pitch (göz hedefe yakın; +X doğu, +Y başucu, +Z güney).
    void LookAtHorizon(OrbitCamera& camera, double azimuthDeg, double altitudeDeg);

    Json SkyToJson(const Nebula::Scene& scene, const OrbitCamera& camera, double simulationTime, uint32_t width, uint32_t height,
        const std::string& starCatalogPath, float starMagnitudeLimit = 3.5f);
}
