#pragma once

// J2'li yol öngörüsü (güdüm için): merkez cismin nokta kütlesi + J2, serbest uçuş. Kepler koniğinin yetmediği yerde kullanılır:
// alçak geçişte J2, giriş açısını 16 dakikada ~0,1°, yerberi yüksekliğini yarım turda ~7 km kaydırır.
// Tümlev: Orbital/NBodyPropagator (Dormand–Prince 5(4)). Üçüncü cisimler yoktur (gözlem tarihi taşımaz).

#include "../Control/VehicleControl.h"
#include "../Orbital/NBodyPropagator.h"

namespace Nebula
{
    namespace OblatePrediction
    {
        // Gözlemde J2'li merkez var mı (sahne ayarı oblateness).
        bool Available(const VehicleObservation& o);
        // Aracın yarıçap radius'a içe giden kolda indiği an ve durum (Kepler kestirimi seconds çevresinde aranır).
        bool AtRadius(const VehicleObservation& o, double radius, double seconds, double& time, Orbital::CartesianState& state);
        // İlk yeröte (apoapsis = true) ya da yerberi geçişindeki merkez uzaklığı; en çok seconds ileri bakılır.
        bool ApsisRadius(const VehicleObservation& o, bool apoapsis, double seconds, double& radius);
    }
}
