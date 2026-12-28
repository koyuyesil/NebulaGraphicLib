#pragma once

// Otonom görevlerin zaman çizelgesine yazılması: uçuş bilgisayarının sıradaki işleri (yanma yönelimi, ateşleme, motor kesme, kuyruğu
// Güneş'e çevirme, dönüş düzeltmesi, ayrılma) güdümün kendi durumundan okunur. Zamanlar plan değiştikçe güncellenir, iş yapılınca
// o anda "tamam" olur. Görev paketindeki "ignition" algılayıcılı aşama yakınsa ateşleme ikinci kez yazılmaz.

#include "../Vehicle/ApsisManeuver.h"
#include "../Vehicle/EntryTargeting.h"
#include "MissionTimeline.h"

namespace Nebula
{
    struct AutonomyTimelineInput
    {
        double time = 0.0, met = 0.0;             // s: fizik saati ve görev saati
        const ApsisManeuver* maneuver = nullptr;
        const EntryTargeting* entry = nullptr;
        bool sunTail = false;                     // süzülüşte kuyruk Güneş'e tutuş etkin
        double tailAngleDeg = 0.0;                // kuyruk ile Güneş arasındaki açı
        double turnRateDeg = 0.5;                 // °/s: dönüş hızı (varış kestirimi)
    };

    class AutonomyTimeline
    {
    public:
        static constexpr double AlignedDeg = 5.0;  // bundan küçük açıda dönüş bitmiş sayılır
        void Reset() { *this = AutonomyTimeline{}; }
        void Update(MissionTimeline& timeline, const AutonomyTimelineInput& in);

    private:
        void UpdateManeuver(MissionTimeline& timeline, const AutonomyTimelineInput& in);
        void UpdateEntry(MissionTimeline& timeline, const AutonomyTimelineInput& in);
        int m_program = 0, m_completed = 0, m_turn = 0;
        bool m_turning = false;
        ManeuverPhase m_phase = ManeuverPhase::Idle;
    };
}
