#pragma once

// Otonom tırmanma güdümü (yörüngeye çıkış). Girdi yalnız VehicleObservation, çıktı VehicleCommand: insan, betik ve dış
// yapay zekâyla aynı arayüz (ControlChannel, Autonomy kaynağı).
//
// Evreler (Wiesel, "Spaceflight Dynamics" 3. bs., §7.2–7.4; Curtis, "Orbital Mechanics for Engineering Students" 3. bs.,
// §11.3; Thomson, "Introduction to Space Dynamics", §8.4):
//  1. Düşey tırmanış (verticalTime): itki yerel düşey (merkezden dışa) yönünde.
//  2. Yunuslama tekmesi (pitchKickDeg, pitchKickDuration): itki fırlatma azimutu yönüne doğru doğrusal yatırılır.
//  3. Yerçekimi dönüşü: hız vektörü tekme açısına yetişince itki havaya göre hız yönünde (sıfır hücum açısı); dönüşü
//     kütleçekim yapar. Boşalan yan iticiler (SRB) ayrılır.
//  4. Kapalı döngü (yan iticiler ayrılınca): yörünge düzleminde itki açısı θ (yerel ufka göre) zamana doğrusal,
//     θ(τ) = a + b τ ("doğrusal tanjant" yasasının küçük açı biçimi; Wiesel §7.4, Thomson §8.4). Öngörücü: merkezî çekim
//     ve boşluk itkisiyle RK4; kesme, özgül enerji hedefe varınca (ε* = −μ / (r_p + r_a)). Düzeltici: kesmede
//     |r| = r* ve h = h* = √(2 μ r_p r_a / (r_p + r_a)) için (a, b)'ye Newton (sonlu fark Jacobi), her saniye; kesmeye
//     8 s kala dondurulur. Enerji ve açısal momentum birlikte yörüngeyi (r_p, r_a) belirler.
//  5. Kesme (MECO), separationDelay sonra kat ayırma, yönelim tutma (SAS).
// İtkisiz kat (fırlatma kaçış kulesi, kaplama) jettisonTime'dan sonra, yan iticiler ayrıldıktan sonra atılır.

#include "../Control/VehicleControl.h"

namespace Nebula
{
    struct AscentProgram
    {
        double perigeeAltitude = 0.0;     // m: hedef yörünge (referans yarıçapa göre)
        double apogeeAltitude = 0.0;      // m
        double cutoffAltitude = 0.0;      // m: kesme anındaki hedef yükseklik
        double azimuthDeg = 90.0;         // fırlatma azimutu (kuzeyden doğuya)
        double verticalTime = 8.0;        // s
        double pitchKickDeg = 3.0;        // derece
        double pitchKickDuration = 10.0;  // s
        double jettisonTime = 0.0;        // s (kalkıştan): itkisiz kat bu andan sonra atılır
        double separationDelay = 5.0;     // s: kesmeden sonra kat ayırma
        double referenceRadius = 6378137.0;   // m: yükseklik referansı (WGS 84 ekvator yarıçapı)
    };

    enum class AscentPhase : uint8_t { Idle, Vertical, PitchOver, GravityTurn, ClosedLoop, Coast, Done, Failed };
    const char* AscentPhaseName(AscentPhase phase);

    struct AscentStatus
    {
        AscentPhase phase = AscentPhase::Idle;
        double missionTime = 0.0;         // s: kalkıştan
        double pitchDeg = 0.0;            // itkinin yerel ufka göre açısı
        double timeToGo = 0.0;            // s: kesmeye (kapalı döngüde)
        bool converged = false;           // son çözüm hedefi tuttu (|Δr| < 1 km, |Δh|/r < 1 m/s)
        double residualRadius = 0.0, residualMomentum = 0.0;   // m, m/s
        double cutoffTime = -1.0;         // s (kalkıştan); kesilmediyse < 0
        int stagings = 0;
    };

    class AscentGuidance
    {
    public:
        void Start(const AscentProgram& program, double time);
        void Stop();
        bool Active() const { return m_status.phase != AscentPhase::Idle && m_status.phase != AscentPhase::Done && m_status.phase != AscentPhase::Failed; }
        const AscentStatus& Status() const { return m_status; }
        const AscentProgram& Program() const { return m_program; }

        // Gözlemden bu karenin komutu (gaz, yön, kat ayırma). Gözlemde eylemsiz durum yoksa komut boştur.
        VehicleCommand Update(const VehicleObservation& o);

        // Öngörücü (test ve HUD): şimdiki durumdan (a, b) yasasıyla kesmeye dek; kesmedeki yarıçap ve açısal momentum.
        struct Prediction { bool ok = false; double radius = 0.0, momentum = 0.0, time = 0.0; };
        static Prediction Predict(const double r[3], const double v[3], double mass, double thrust, double massFlow, double fuel,
            double gm, double targetEnergy, double a, double b);

    private:
        bool Solve(const VehicleObservation& o);

        AscentProgram m_program;
        AscentStatus m_status;
        double m_start = 0.0;             // kalkış anı (fizik saati)
        double m_a = 0.0, m_b = 0.0, m_epoch = 0.0;   // θ(t) = a + b (t − epoch)
        bool m_solved = false;
        double m_nextSolve = 0.0;
        double m_cutoffAt = -1.0;         // görev saati (s): son verilen zamanlı kesme
        bool m_turning = false;           // yerçekimi dönüşü hız vektörünü izliyor
        double m_kickDir[3] = { 0, 1, 0 };
        bool m_separationPending = false;
    };
}
