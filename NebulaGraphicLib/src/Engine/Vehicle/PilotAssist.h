#pragma once

// Pilot yardımcısı (motor; oyuncu, betik ve ileride yapay zekâ aynı sınıfı kullanır):
//
//  1. HEDEF: işaretli (MarkerComponent) nesneler arasından seçilir (Tab sonraki, Shift+Tab önceki; yakından uzağa, sonda
//     "hedef yok"). Göreli konum ve hız çift duyarlıkla hesaplanır (CelestialFrame::LocalState).
//  2. OTOMATİK YÖNELİM: aracın itki ekseni seçilen yöne çevrilir. Yönler: yörünge ileri/geri (eylemsiz hız; düşük irtifada
//     yüzeye göre hız), yörünge normali, radyal, hedefe/hedeften, göreli hızı sıfırlama yönü, manevra (plan Δv) yönü.
//     Denetim yasası: öz-eksen (eigenaxis) dönüşü, hız sınırlı geri besleme (Wie, "Space Vehicle Dynamics and Control",
//     2. bs., §7.3; Wie, Weiss & Arapostathis 1989, JGCD 12(3)): istenen açısal hız öz-eksen boyunca
//     ω_d = min(ω_max, θ/τ, √(2 α θ)) (son terim en çok ivmeyle tam zamanında durma eğrisi), tork komutu
//     u = I (ω_d − ω) / (τ_r T_max), [−1, 1]'e kırpılır. İtki ekseni etrafındaki dönme sönümlenir.
//  3. TRANSFER PLANI (P): hedefe iki itkili aktarım. Uçuş süresi ızgarasında Lambert çözülür (Orbital/Lambert.h), toplam
//     Δv'si en küçük ve yüzeye çarpmayan (yol boyunca r > arazi üst sınırı + 2 km) seçilir; varış anı sabitlenir. Her karede
//     aracın o anki durumundan aynı varış noktasına Lambert yeniden çözülür (Lambert güdümü; Battin, "An Introduction to
//     the Mathematics and Methods of Astrodynamics" §14): gereken Δv birinci itkiden sonra düzeltme Δv'si olarak küçük
//     kalır. Hedefe 2 km'den yakında ya da varışta yanaşma evresine geçilir: Δv = göreli hızı sıfırlama.
//     Plan iki cisim modelindedir (merkez cisim; gelgit ve hedefin itkisi yok): gerçek yol fizikle (N-cisim) ilerler,
//     sapma düzeltme Δv'sinde görünür. Tam modelde atış yöntemiyle iyileştirme Aşama 7'de.
//  4. OTONOM YAKLAŞMA (O): RendezvousGuidance (CW aktarımı → kayma eğimi → son yaklaşma → kenetlenme). Yönelim "hedefe"
//     kipine geçer; öteleme komutu kazanılacak hız v_g (RendezvousCommand). Araç (betik) v_g'yi öteleme iticileriyle uygular.

#include "../Scene/Scene.h"
#include "../Scripting/ScriptSystem.h"
#include "RendezvousGuidance.h"
#include "../Orbital/RouteTube.h"
#include "../Orbital/RelativeMotion.h"

#include <string>
#include <vector>

namespace Nebula
{
    enum class AttitudeMode : uint8_t
    {
        Manual,            // otomatik yönelim kapalı
        Hold,              // dönmeyi sönümle (SAS)
        Prograde, Retrograde, Normal, AntiNormal, RadialOut, RadialIn,
        Target, AntiTarget,
        KillRelative,      // göreli hızı sıfırlama yönü (hedefin hızı − aracın hızı)
        Maneuver,          // plan Δv yönü
        Count
    };
    const char* AttitudeModeName(AttitudeMode mode);

    struct RelativeState
    {
        bool valid = false;
        double r[3] = { 0, 0, 0 };   // hedef − araç (m, sahne eksenleri)
        double v[3] = { 0, 0, 0 };   // hedefin hızı − aracın hızı (m/s)
        double distance = 0.0, speed = 0.0;
        double closingSpeed = 0.0;   // > 0: yaklaşıyor
        double closestTime = 0.0;    // s: doğrusal en yakın geçiş (göreli hız sabit kabul; yakın mesafe göstergesi)
        double closestDistance = 0.0;
    };

    struct OrbitSummary
    {
        bool valid = false;
        double altitude = 0.0;               // m: ortalama yarıçapın üstünde
        double periapsisAltitude = 0.0, apoapsisAltitude = 0.0;   // m; kaçış yörüngesinde yeröte HUGE_VAL
        double eccentricity = 0.0, orbitalSpeed = 0.0, surfaceSpeed = 0.0;
        bool surfaceFrame = false;           // ileri/geri yönleri yüzeye göre hızdan
        std::string body;                    // yörüngesi hesaplanan cisim (etki alanının sahibi)
        double inclinationDeg = 0.0;         // cismin ekvatoruna göre eğim (IAU kutbu; gök çerçevesi yoksa sahne +Y'ye göre)
        EntityId bodyEntity = InvalidEntity;
        double bodyCenter[3] = { 0, 0, 0 }; // cismin sahnedeki merkezi (ufuk çizgisi, irtifa)
        double bodyRadius = 0.0;             // m: ortalama yarıçap
    };

    // Hedefe göre buluşma geometrisi (araç ve hedef aynı baskın çekicinin etrafındaysa): LVLH durumu, yörünge karşılaştırması.
    struct RendezvousGeometry
    {
        bool valid = false;
        RelativeMotion::State lvlh;          // takipçinin hedefe göre LVLH konumu ve hızı (x radyal, y V-bar, z H-bar)
        RelativeMotion::Comparison compare;  // parametre eşleştirme
        double axes[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };   // LVLH eksenleri sahne eksenlerinde (satırlar: x̂, ŷ, ẑ)
        double meanMotion = 0.0;             // rad/s (hedefin yörüngesi; CW öngörüsü)
        double targetPeriapsisAltitude = 0.0, targetApoapsisAltitude = 0.0, targetInclinationDeg = 0.0;
        double targetSemiMajorAxis = 0.0, semiMajorAxis = 0.0;
    };

    enum class PlanPhase : uint8_t { None, Transfer, Approach };

    struct TransferPlan
    {
        PlanPhase phase = PlanPhase::None;
        double arrivalTime = 0.0;            // fizik saati (s)
        double dv[3] = { 0, 0, 0 };          // şimdi gereken Δv (sahne eksenleri)
        double arrivalDv[3] = { 0, 0, 0 };   // varışta hızı eşlemek için
        // Önerilen yol: plan anında dondurulur (ilk itkiden sonraki eylemsiz durum idealR/idealV, an idealEpoch) ve her karede
        // şimdiden varışa örneklenir. Sapma yolu: aracın o anki durumundan itkisiz öngörü, aynı anlarda. İkisi de dünya
        // konumlarıdır; her örnek kendi anındaki sahne eksenlerinde (dönen çerçevede aracın izleyeceği yol).
        std::vector<Geometry::DVec3> route;
        std::vector<Geometry::DVec3> predicted;
        std::vector<uint8_t> predictedInside;    // öngörü noktası tünelin içinde mi (RouteTube::Inside)
        std::vector<RouteTube::Frame> frames;    // önerilen yolun dönmesi en az çerçeveleri (u: radyal, v: yanal)
        double tubeHalfWidth = 0.0;              // m (plan anında: başlangıç–varış uzaklığından, RouteTube::Settings)
        RouteTube::Offset vehicleOffset;         // aracın tünel eksenine göre sapması
        double idealEpoch = 0.0;
        double idealR[3] = { 0, 0, 0 }, idealV[3] = { 0, 0, 0 };   // merkez cisme göre eylemsiz (m, m/s)
        Geometry::DVec3 arrivalPoint{ 0, 0, 0 };
    };

    struct AttitudeControlInput
    {
        double bodyToWorld[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };   // satır düzeni
        double omega[3] = { 0, 0, 0 };        // gövde ekseninde (rad/s)
        double inertia[3] = { 1, 1, 1 };      // asal eylemsizlik momentleri (kg m²)
        double maxTorque[3] = { 1, 1, 1 };    // N m
        double axis[3] = { 0, 1, 0 };         // gövdede çevrilecek eksen (itki yönü)
        double direction[3] = { 0, 1, 0 };    // dünyada istenen yön
        bool hasDirection = false;            // false: yalnız dönmeyi sönümle
        double maxRate = 0.35;                // rad/s
    };
    // u: eksen başına tork komutu [−1, 1].
    void AttitudeControl(const AttitudeControlInput& in, double u[3]);

    class PilotAssist
    {
    public:
        static constexpr double SurfaceFrameAltitude = 25000.0;   // m: bunun altında ileri/geri yüzeye göre hız
        static constexpr double ApproachDistance = 2000.0;        // m

        EntityId vehicle = InvalidEntity;
        EntityId target = InvalidEntity;
        AttitudeMode mode = AttitudeMode::Hold;

        void Reset();
        // Klavye: Tab / Shift+Tab hedef; T SAS (Hold ↔ Manual); 1–0 yönelim modları (aynı tuşa yeniden basınca Hold);
        // P plan kur / yenile, Shift+P planı sil.
        void HandleInput(const Scene& scene, const ScriptInputState& keys, double time);
        void CycleTarget(const Scene& scene, int direction);
        void SetMode(AttitudeMode m);
        // Elle dönme girdisi: otomatik yön modundan Hold'a geçer.
        void ManualOverride();

        // Her kare (fizikten sonra): göreli durum, yörünge özeti, plan güdümü.
        void Update(const Scene& scene, double time);

        const RelativeState& Relative() const { return m_relative; }
        const RendezvousGeometry& Geometry() const { return m_geometry; }
        const OrbitSummary& Orbit() const { return m_orbit; }
        const TransferPlan& Plan() const { return m_plan; }
        const std::string& Notice() const { return m_notice; }
        // Modun istediği dünya yönü (yoksa false: dönme sönümlenir).
        bool ReferenceDirection(const Scene& scene, double time, double dir[3]) const;
        // Pro/retro işaretleri için aracın seçili çerçevedeki hız yönü.
        bool VelocityDirection(double dir[3]) const;
        // Baskın cisme göre konum ve eylemsiz hız (sahne eksenleri): seyir küresinde normal/radyal işaretleri.
        bool OrbitVectors(double r[3], double v[3]) const
        {
            for (int k = 0; k < 3; ++k) { r[k] = m_rOrbit[k]; v[k] = m_vInertialLocal[k]; }
            return m_orbit.valid;
        }

        bool MakePlan(const Scene& scene, double time);
        void ClearPlan();

        // Otonom yaklaşma (hedef gerekir). Başlatınca yönelim "hedefe" kipine geçer.
        bool StartRendezvous(double time);
        void StopRendezvous();
        const RendezvousStatus& Rendezvous() const { return m_guidance.Status(); }
        RendezvousSettings& RendezvousConfig() { return m_guidance.settings; }
        const RendezvousSettings& RendezvousConfig() const { return m_guidance.settings; }
        RouteTube::Settings tube;            // rota tüneli genişliği ve kesit aralığı
        // Kazanılacak hız (sahne eksenleri, m/s); otonom yaklaşma kapalıysa ya da itme gerekmiyorsa false.
        bool RendezvousCommand(double velocityToGain[3]) const;

    private:
        bool VehicleState(const Scene& scene, double jd, double r[3], double v[3]) const;
        void UpdatePlan(const Scene& scene, double time);

        RelativeState m_relative;
        OrbitSummary m_orbit;
        TransferPlan m_plan;
        std::string m_notice;
        double m_r[3] = { 0, 0, 0 }, m_vSurface[3] = { 0, 0, 0 };
        // Etkin cisme (etki alanı) göreli konum ve eylemsiz hız (sahne eksenlerinde): yörünge özeti ve yönelim kipleri.
        double m_rOrbit[3] = { 0, 0, 0 }, m_vInertialLocal[3] = { 0, 0, 0 };
        bool m_stateValid = false;
        RendezvousGuidance m_guidance;
        RendezvousGeometry m_geometry;
    };
}
