#pragma once

// Giriş koridoru hedeflemesi (otonom beceri): dönüş yolunda giriş arayüzündeki (EI) uçuş yolu açısını hedefe getiren son
// düzeltme yanması, EI'den önce servis modülünün (en alttaki katın) ayrılması ve kapsülün tepki iticileriyle son ince ayar
// ("raise burn"). Girdi yalnız VehicleObservation, çıktı VehicleCommand (ControlChannel, Autonomy kaynağı).
//
//  - Öngörü: iki cisim koniği (Curtis §2.5–2.7). EI yarıçapında hız vis-viva ile, uçuş yolu açısı cos γ = h/(r v), içe
//    giden kolda γ < 0. EI'ye kalan süre Kepler denkleminden (eliptik: Curtis §3.4, hiperbolik: §3.5). Yerberi EI
//    yarıçapından yüksekse giriş yoktur (atmosferi sıyırıp geçer).
//  - Düzeltme yönü: yörünge düzleminde yerel yatay (ĥ × r̂). İleri yatay itki h'yi büyütür, yerberiyi yükseltir, γ'yı
//    sığlaştırır. Yanma, öngörülen γ hedefi geçince kesilir (kapalı döngü; dürtüsel Δv'yi ayrıca çözmek gerekmez).
//  - Ana motor yoksa (servis modülü ayrıldıktan sonra) itki gövde ekseninde öteleme iticileriyle verilir.
//  - Merkezin J2'si etkinse öngörü EI'ye kadar sayısal yayılımla düzeltilir (OblatePrediction).
//  - Öngörü üçüncü cisimleri (Ay, Güneş) içermez: yanmadan sonra kalan sapmayı son ince ayar düzeltir. EI'ye birkaç
//    dakika kala koniğin hatası açının yüzde birkaçı derecesidir.

#include "../Control/VehicleControl.h"

#include <cstdint>

namespace Nebula
{
    struct EntryProgram
    {
        double interfaceAltitude = 121920.0;   // m (400 000 ft, NASA giriş arayüzü)
        double referenceRadius = 6378137.0;    // m (WGS 84 ekvator yarıçapı)
        double targetFpaDeg = -6.0;            // hedef uçuş yolu açısı (eylemsiz, EI'de)
        double correctionTime = 600.0;         // s (sahne saati): son düzeltme yanmasının (RTC-3) başı
        double separationLead = 1200.0;        // s: EI'den bu kadar önce en alttaki katı (servis modülü) ayır
        double raiseLead = 960.0;              // s: EI'den bu kadar önce son ince ayar (kapsül iticileri)
        double raiseThresholdDeg = 0.01;       // ince ayar ancak sapma bundan büyükse
        double leadTime = 120.0;               // s: yanmadan önce yönelime başlama
    };

    enum class EntryPhase : uint8_t { Idle, Coast, Orient, Burn, AwaitSeparation, RaiseOrient, RaiseBurn, Done, Failed };
    const char* EntryPhaseName(EntryPhase phase);

    struct EntryPrediction
    {
        bool entry = false;            // yörünge EI yarıçapına iniyor mu (içe giden kolda)
        double fpaDeg = 0.0;           // EI'de uçuş yolu açısı (eylemsiz)
        double speed = 0.0;            // EI'de eylemsiz hız (m/s)
        double timeToInterface = 0.0;  // s
        double perigeeRadius = 0.0;    // m
    };

    struct EntryStatus
    {
        EntryPhase phase = EntryPhase::Idle;
        EntryPrediction prediction;
        double correctionDv = 0.0;     // m/s: düzeltme yanmalarında verilen (itki/kütle tümlevi)
        int corrections = 0;
        bool separated = false;
    };

    class EntryTargeting
    {
    public:
        void Start(const EntryProgram& program);
        void Stop() { m_status.phase = EntryPhase::Idle; }
        bool Active() const { return m_status.phase != EntryPhase::Idle && m_status.phase != EntryPhase::Done && m_status.phase != EntryPhase::Failed; }
        const EntryStatus& Status() const { return m_status; }
        const EntryProgram& Program() const { return m_program; }

        VehicleCommand Update(const VehicleObservation& o);

        // İki cisim öngörüsü (merkeze göre eylemsiz r, v).
        static EntryPrediction Predict(const double r[3], const double v[3], double mu, double interfaceRadius);

    private:
        EntryProgram m_program;
        EntryStatus m_status;
        double m_sign = 1.0;           // yanma başında sabitlenir: +1 ileri yatay (γ sığlaşır), −1 geri
        double m_lastTime = -1.0;
    };
}
