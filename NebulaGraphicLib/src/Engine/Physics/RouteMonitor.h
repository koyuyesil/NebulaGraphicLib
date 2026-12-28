#pragma once

// Rota izleme: hedefli yakın geçiş (aracın manevra programındaki geçiş irtifası) sürerken itkisiz yol aralıklarla N-cisimle yeniden
// hesaplanır (TrajectoryForecast) ve hedefle karşılaştırılır. Sapma ReportStep'i geçince, geçiş ya da dönüş yitirilince bildirim verir.
//
//  - Aralık CheckPeriod × zaman hızlandırma (fizik saatinde): gerçek zamanda birkaç dakikada bir hesap. Ayrıca itkiden (elle müdahale,
//    yanma) SettleTime sonra. Çağıran, güdüm ızgarasında çağırır: sonuç kare hızına bağlı değildir.
//  - Planlanmış otonom yanma öngörüye dürtüsel eşdeğeriyle girer; bu durumda yalnız geçişin varlığı denetlenir (sonlu süreli yanmanın
//    kesmesi güdümce ayarlandığından dürtüsel yolun irtifası hedeften farklıdır).
//  - En yakın an geçilince izleme biter.

#include "../Orbital/RescuePlanner.h"
#include "../Scene/Scene.h"
#include "TrajectoryForecast.h"

#include <string>
#include <vector>

namespace Nebula
{
    struct RouteStatus
    {
        bool tracked = false;             // hedefli geçiş izleniyor ve en az bir kez hesaplandı
        bool planned = false;             // yol yapılmamış manevrayı içeriyor
        bool passes = false, impact = false, returns = false;
        int body = -1;                    // Ephemeris::Body
        double altitude = 0.0, targetAltitude = 0.0;   // m: geçiş irtifası
        double closestTime = 0.0;         // s: fizik saati
        double returnAltitude = 0.0;      // m: dönüş yerberisi (merkezin ortalama yarıçapına göre)
        double checkedAt = -1.0;          // s
    };

    class RouteMonitor
    {
    public:
        static constexpr double CheckPeriod = 120.0;   // s
        static constexpr double SettleTime = 3.0;      // s: itki bittikten sonra
        static constexpr double ReportStep = 5000.0;   // m

        void Reset() { *this = RouteMonitor{}; }
        // Hedef bırakıldı (ör. doğrudan dönüşe geçildi).
        void Abandon();
        // pending: güdüm süren programın itkisini henüz çözmedi (öngörü yapılamaz). Yeni hesap yapıldıysa true.
        bool Update(const Scene& scene, const Entity& craft, double time, double h, double timeWarp, const ForecastImpulse& impulse, bool pending);
        const RouteStatus& Status() const { return m_status; }

        struct Notice { std::string text; bool bad = false; int serial = 0; };
        const Notice& LastNotice() const { return m_notice; }
        void Notify(const std::string& text, bool bad) { m_notice = { text, bad, m_notice.serial + 1 }; }
        int Checks() const { return m_checks; }

    private:
        void Judge(const TrajectoryForecast& f, double time);
        RouteStatus m_status;
        Notice m_notice;
        double m_next = 0.0, m_quiet = 0.0, m_pushed = 0.0;   // sıradaki hesap; itkisiz geçen süre; son hesaptan beri verilen Δv
        double m_reported = 0.0;          // m: bildirilen sapma
        bool m_failed = false, m_noReturn = false, m_done = false;
        int m_checks = 0;
    };

    // Sahnedeki araç için kurtarma seçenekleri (Orbital/RescuePlanner). Merkez Dünya değilse ya da gök çerçevesi yoksa boş.
    std::vector<Orbital::RescueOption> PlanRescue(const Scene& scene, const Entity& craft, double time);
}
