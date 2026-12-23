#pragma once

// Düşman araçlarının otonomisi: yalnız VehicleObservation'dan VehicleCommand üretir (insan, betik, dış yapay zekâ ile aynı
// arayüz; Engine/Control/VehicleControl.h). Gözlemin hedef alanları (targetRelative…) saldırı hedefini, savaş alanları
// (leadDirection…) seçili silahın nişan çözümünü taşır.
//
//  Avcı (Hunter): hedefin çevresinde bir duruş noktasına (hedeften standoff uzaklıkta, ilk geliş yönünde) gider, orada durur,
//   burnunu nişan yönüne çevirir ve ateş eder (kısa seriler). Öteleme: kayan kip / en hızlı frenleme yasası — istenen göreli hız
//   v_d = ê min(v_max, √(2 k a |e|)) (bang-bang en kısa süreli denetimin anahtarlama eğrisi, Bryson & Ho, "Applied Optimal
//   Control", 1975, §7.2; k < 1 pay bırakır), ivme komutu (v_d − v) / τ. Yörünge göreli hareketinin (Clohessy–Wiltshire)
//   etkisi geri beslemeyle karşılanır: duruşta yük RCS ile ~n² r (LEO, r = 600 m: ~7·10⁻⁴ m/s²).
//   Kaçınma (oyun kuralı): tohumlu aralıklarla görüş hattına dik kısa öteleme darbeleri.
//  Refakatçi (Escort): dost dron. Düzen noktasını avcıyla aynı kayan kip yasasıyla izler (ana motor da yardım eder), menzildeki
//   düşmana nişan alıp seri ateş eder. Hedef yoksa yalnız izler.
//  Dron (Drone): kamikaze; hedefe orantılı seyirle (Ballistics::ProportionalNavigation) ve istenen yaklaşma hızına çeken
//   eksenel terimle ivme ister; ana motoru o yöne çevirip yakar, küçük artığı RCS ile verir.

#include "CombatTypes.h"
#include "../Control/VehicleControl.h"

#include <cstdint>

namespace Nebula
{
    struct CombatAiState
    {
        bool initialized = false;
        double standoffDirection[3] = { 0, 0, 1 };   // hedeften avcıya (sahne ekseni, birim)
        double nextJink = 0.0, jinkUntil = 0.0;
        double jink[3] = { 0, 0, 0 };
        double burstUntil = 0.0, pauseUntil = 0.0;
        uint64_t rng = 0x2545F4914F6CDD1Dull;
    };

    struct CombatAiSettings
    {
        CombatAutonomy mode = CombatAutonomy::None;
        double standoff = 600.0;      // m
        double maxSpeed = 25.0;       // m/s: avcının en büyük yaklaşma hızı
        double fireRange = 1800.0;    // m
        double aimTolerance = 0.6;    // °: namlu ekseni ile nişan yönü arası
        double burst = 1.0, pause = 2.0;   // s
        double closingSpeed = 70.0;   // m/s: dronun istenen yaklaşma hızı
        double navigationGain = 4.0;
        bool jink = true;
        // Refakatçi (Escort): düzen noktası (izlenen araca göre) ve düzen noktasının hızı, gözleyen araca göre (sahne ekseni).
        bool hasAnchor = false;
        double anchorRelative[3] = { 0, 0, 0 }, anchorVelocity[3] = { 0, 0, 0 };
    };

    namespace CombatAI
    {
        VehicleCommand Decide(const VehicleObservation& o, const CombatAiSettings& s, CombatAiState& state);
    }
}
