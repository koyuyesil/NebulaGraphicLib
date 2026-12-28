#pragma once

// Apsis manevraları (otonom beceri): yörüngenin bir apsisinde (yerberi/yeröte) ileri ya da geri yakarak karşı apsisi hedef
// yüksekliğe getirir; sıradaki yanmalardan sonra isteğe bağlı kat ayırır. Girdi yalnız VehicleObservation, çıktı
// VehicleCommand (ControlChannel, Autonomy kaynağı): insan, betik ve dış yapay zekâyla aynı arayüz.
//
//  - Yörünge öğeleri eylemsiz durumdan (Curtis §4.4, Algoritma 4.2); apsise kalan süre Kepler denkleminden (Curtis §3.4).
//  - Gereken Δv vis-viva ile, apsiste dürtüsel (Curtis §6.3): v = √(μ (2/r − 1/a)).
//  - Yanma süresi Ciolkovski'den: t_b = m (1 − e^(−Δv/v_e)) / ṁ, v_e = F/ṁ (Sutton & Biblarz §4.1). Yanma apsisin
//    çevresinde ortalanır (başlangıç = apsise kalan süre − t_b/2); sonlu yanma kaybını kesme ölçütü karşılar.
//  - Yakın geçiş yanması (flybyBody ≥ 0; ör. Ay'a geçiş, TLI): hedef karşı apsis değil, bir gök cisminin yanından verilen
//    yükseklikten geçmektir. Δv N-cisim atış yöntemiyle bulunur (Orbital/FlybyTargeter::SolveFlybyImpulse): cismin konumu varış
//    anındaki efemeristendir. Yanma sürerken kalan Δv eldeki durumdan yeniden çözülür (kapalı çevrim; aralık kalan sürenin
//    ~üçte biri), kesme anı t_go = m (1 − e^(−Δv/v_e)) / ṁ. Sonlu yanma kaybı böylece kendiliğinden karşılanır.
//  - Yol düzeltmesi (atTime ≥ 0): apsiste değil verilen anda (yanmanın ortası) yakılır; iki hedef birden: cismin yanından geçiş
//    yüksekliği ve sonrasında merkeze dönüşteki yerberi (Orbital::SolveFlybyReturn). Çözüm süzülüşte dakikada bir, yanma içinde sık
//    sık yenilenir; oyuncu araya girip kendisi yakarsa kalan düzeltme ona göre hesaplanır, gerekmiyorsa yanma yapılmaz.
//  - Sabit itki (fixedImpulse): önceden çözülmüş eylemsiz Δv, atTime çevresinde ortalanmış, yönü sabit yanma (Curtis §6.2, §6.11).
//  - Yönelim: yanmadan leadTime önce apsisteki hızın yönüne (ileri ya da geri), eylemsiz uzayda sabit (ĥ × ê, apsiste
//    yörüngeye teğet). Apsis çevresinde ortalanmış sabit yönlü yanmada radyal bileşenler birbirini götürür; hız vektörünü
//    izleyen yanma uzun yanmada karşı apsisi de kaydırır (Curtis §6.11 sonlu yanma).
//  - Kesme: karşı apsisin yüksekliği hedefe varınca (yükseltmede ≥, alçaltmada ≤). Merkezin J2'si etkinse yükseklik
//    oskülatör konikten değil, karşı apsise kadar sayısal yayılımdan alınır (OblatePrediction).
//  - Zaman hızlandırma: yanmaya kalan süre kademenin iki gerçek saniyesine (rate × 2 s) + 30 s'ye inince bir kademe düşürülür.

#include "../Control/VehicleControl.h"

#include <cstdint>
#include <vector>

namespace Nebula
{
    struct ApsisBurn
    {
        bool atApoapsis = true;           // yeröte (true) ya da yerberide yak
        double targetAltitude = 0.0;      // m: karşı apsisin hedef yüksekliği (referans yarıçapa göre); yakın geçişte cismin ortalama yarıçapına göre
        int flybyBody = -1;               // Ephemeris::Body: ≥ 0 ise yanından geçilecek cisim
        bool freeReturn = true;           // yakın geçişte cismin önünden (merkeze dönen "8" yolu); false: arkasından
        bool fixedImpulse = false;        // atTime anında verilen eylemsiz Δv (impulse; ör. RescuePlanner çözümü)
        double impulse[3] = { 0, 0, 0 };  // m/s
        double atTime = -1.0;             // s (fizik saati): ≥ 0 ise yol düzeltmesi, yanmanın ortası bu anda
        double returnPeriapsisAltitude = 0.0;   // m: düzeltmede merkeze dönüş yerberisinin hedefi (referans yarıçapa göre; atmosfere giriş için ≤ 0 olabilir)
    };

    struct ManeuverProgram
    {
        std::vector<ApsisBurn> burns;
        bool separateAtEnd = false;       // son yanmadan sonra en alttaki katı ayır
        double separationDelay = 60.0;    // s
        double leadTime = 120.0;          // s: yanmadan önce yönelime başlama
        double referenceRadius = 6378137.0;   // m (WGS 84 ekvator yarıçapı)
    };

    enum class ManeuverPhase : uint8_t { Idle, Coast, Orient, Burn, Separation, Done, Failed };
    const char* ManeuverPhaseName(ManeuverPhase phase);

    struct ManeuverStatus
    {
        ManeuverPhase phase = ManeuverPhase::Idle;
        int burn = 0;                     // sıradaki/sürmekte olan yanma
        double timeToBurn = 0.0;          // s: yanma başlangıcına
        double deltaV = 0.0;              // m/s: gereken (dürtüsel)
        double burnDuration = 0.0;        // s: kestirilen
        double burnRemaining = -1.0;      // s: süren yanmada kesmeye kalan (−1: yok)
        double periapsisAltitude = 0.0, apoapsisAltitude = 0.0;   // m (referans yarıçapa göre)
        int completedBurns = 0;
        int flybyBody = -1;               // sıradaki yanma yakın geçiş yanmasıysa cisim (Ephemeris::Body)
        double flybyAltitude = 0.0;       // m: çözümün öngördüğü yakın geçiş yüksekliği
        bool correction = false;          // sıradaki yanma yol düzeltmesi
        double returnPeriapsisAltitude = 0.0;   // m: düzeltmeden sonra öngörülen dönüş yerberisi
        double flybyJd = 0.0;             // öngörülen en yakın an (Jülyen günü)
        // Kalan itkinin dürtüsel eşdeğeri (rota öngörüsü için): fizik saatinde an ve eylemsiz Δv (m/s). Yoksa impulseTime < 0.
        double impulseTime = -1.0;
        double impulse[3] = { 0, 0, 0 };
    };

    class ApsisManeuver
    {
    public:
        void Start(const ManeuverProgram& program, double time);
        void Stop() { m_status.phase = ManeuverPhase::Idle; }
        bool Active() const { return m_status.phase != ManeuverPhase::Idle && m_status.phase != ManeuverPhase::Done && m_status.phase != ManeuverPhase::Failed; }
        const ManeuverStatus& Status() const { return m_status; }
        const ManeuverProgram& Program() const { return m_program; }

        VehicleCommand Update(const VehicleObservation& o);

    private:
        ManeuverProgram m_program;
        ManeuverStatus m_status;
        double m_separateAt = 0.0;
        double m_burnSign = 1.0;
        VehicleCommand UpdateFlyby(const VehicleObservation& o, const ApsisBurn& burn, double toApsis, double period);
        VehicleCommand UpdateCorrection(const VehicleObservation& o, const ApsisBurn& burn);
        VehicleCommand UpdateFixed(const VehicleObservation& o, const ApsisBurn& burn);
        void FinishBurn(const VehicleObservation& o, VehicleCommand& c);
        double m_flybyDv = -1.0;          // m/s: çözülmüş Δv (−1: çözülmedi)
        double m_nextSolve = 0.0;         // fizik saati (s): yanma içinde bir sonraki çözüm
        double m_planScale = 1.0;         // gösterilen plan: yanmanın ortasındaki Δv / şimdiki andaki Δv
        bool m_burnSolved = false;        // yanma içinde kalan Δv şimdiki andan çözüldü (öncesinde plan geçerli: yanmanın ortası)
        double m_cutoffAt = -1.0;         // fizik saati (s): son verilen zamanlı kesme
        double m_hold[3] = { 0, 0, 0 };   // yanma yönü (eylemsiz, birim)
        bool m_announceCoast = false;      // ilk güncellemede süzülüş kipi istenir
        bool m_holdValid = false;          // yanma başında sabitlenir: hedefte Δv sıfırdan geçerken yön dönmez
    };
}
