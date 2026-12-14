#pragma once

// Otonom yaklaşma ve kenetlenme güdümü (motor; insan, betik ve yapay zekâ aynı sınıfı PilotAssist üzerinden kullanır).
// Hedefin LVLH çerçevesinde (Orbital/RelativeMotion.h: x radyal, y V-bar, z H-bar) yaklaşma ekseni −V-bar'dır.
//
//  Evreler:
//   1. AKTARIM: bekleme noktasına H = (0, −holdDistance, 0) iki itkili CW hedeflemesi (Curtis §7.5, denk. 7.56). Varış anı
//      sabittir; her karede o anki durumdan aynı varışa yeniden çözülür (kapalı döngü; doğrusallaştırma hatası ve gelgit
//      düzeltilir). Kalan süre kesimin %20'sinin altına inince son çözüm dondurulur (Φrv tekilliği).
//   2. KAYMA EĞİMİ (glideslope): Hablani, Tapper & Dana-Bashian, "Guidance and Relative Navigation for Autonomous
//      Rendezvous in a Circular Orbit", JGCD 25(4), 2002, §III: ρ̇ = a ρ + ρ̇_T, a = (ρ̇0 − ρ̇_T)/ρ0 < 0;
//      ρ(t) = ρ0 e^{at} + (ρ̇_T/a)(e^{at} − 1), toplam süre T = ln(ρ̇_T/ρ̇0)/a; N itki, her biri bir sonraki ara noktaya CW
//      hedeflemesi.
//   3. SON YAKLAŞMA: ρ̇_T sabit kapanma hızıyla temasa; yanal sapma ve göreli hız sönümlenir.
//  Çıkış: kazanılacak hız v_g (Battin, "An Introduction to the Mathematics and Methods of Astrodynamics", §14.6):
//  sahne eksenlerinde; araç öteleme iticileriyle v_g yönünde iter, |v_g| ölü bandın altına inince durur.

#include <string>

namespace Nebula
{
    class Scene;

    enum class RendezvousPhase : uint8_t { Off, Transfer, Glideslope, Final, Docked, Failed };
    const char* RendezvousPhaseName(RendezvousPhase phase);

    struct RendezvousSettings
    {
        double holdDistance = 200.0;        // m: V-bar bekleme noktası
        double contactDistance = 8.0;       // m: temas (merkezler arası; kenetlenme halkası)
        double glideslopeStartRate = 0.5;   // m/s: ρ̇0 (kapanma)
        double glideslopeEndRate = 0.08;    // m/s: ρ̇_T
        int glideslopePulses = 8;
        double dockSpeedLimit = 0.15;       // m/s: kenetlenmede en büyük kapanma hızı
        double dockLateralLimit = 0.5;      // m: kenetlenmede en büyük yanal sapma
        double deadband = 0.01;             // m/s: |v_g| altında itme yok
    };

    struct RendezvousStatus
    {
        RendezvousPhase phase = RendezvousPhase::Off;
        double velocityToGain[3] = { 0, 0, 0 };   // sahne eksenleri (m/s)
        double relative[3] = { 0, 0, 0 };         // takipçinin hedefe göre LVLH konumu (m)
        double relativeVelocity[3] = { 0, 0, 0 }; // LVLH (m/s)
        double waypoint[3] = { 0, 0, 0 };         // etkin ara nokta (LVLH)
        double timeToWaypoint = 0.0;              // s
        double range = 0.0, rangeRate = 0.0;      // m, m/s (rangeRate < 0: yaklaşıyor)
        double dvUsed = 0.0;                      // m/s: verilen toplam v_g (kestirim)
        std::string message;
    };

    class RendezvousGuidance
    {
    public:
        RendezvousSettings settings;

        // chaser ve target'ın baskın çekiciye göre eylemsiz durumu (aynı eksenler): CelestialFrame::OrbitStateAbout.
        void Start(double time);
        void Stop();
        bool Active() const { return m_status.phase != RendezvousPhase::Off; }
        // Her kare: mu çekicinin GM'i; t fizik saati. Dönüş: güncel durum.
        const RendezvousStatus& Update(double mu, const double rTarget[3], const double vTarget[3], const double rChaser[3],
            const double vChaser[3], double time);
        const RendezvousStatus& Status() const { return m_status; }

    private:
        void BeginTransfer(double n, double range, double time);
        bool BeginGlideslope(double time);

        RendezvousStatus m_status;
        double m_segmentStart = 0.0, m_arrival = 0.0;
        double m_frozen[3] = { 0, 0, 0 };     // dondurulan LVLH hız hedefi (varışa yakın)
        bool m_hasFrozen = false;
        int m_pulse = 0;
        double m_glideA = 0.0, m_glidePulseDt = 0.0, m_glideStartRange = 0.0, m_glideStartTime = 0.0;
    };
}
