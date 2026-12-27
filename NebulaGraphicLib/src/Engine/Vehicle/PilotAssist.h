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
#include "../Orbital/OrbitTunnel.h"
#include "../Orbital/RelativeMotion.h"

#include <string>
#include <vector>

namespace Nebula
{
    enum class AttitudeMode : uint8_t
    {
        Manual,            // otomatik yönelim kapalı
        Hold,              // SAS: dönmeyi sönümle, yavaşlayınca o anki yönelimi tut
        Prograde, Retrograde, Normal, AntiNormal, RadialOut, RadialIn,
        Target, AntiTarget,
        KillRelative,      // göreli hızı sıfırlama yönü (hedefin hızı − aracın hızı)
        Maneuver,          // plan Δv yönü
        Direction,         // komut yönü (VehicleCommand::direction: güdüm, betik, yapay zekâ)
        // Süzülüş (yanmalar arası) yönelimi: aracın tanımına göre (VehicleSpec::coastSunTail). Kuyruk (−Y) Güneş'e dönük
        // eylemsiz tutuş; yuvarlanma serbest (en kısa dönmeyle korunur). Tanımsız araçta ya da kat bağlıyken Hold gibi.
        Coast,
        Count
    };
    const char* AttitudeModeName(AttitudeMode mode);
    // Göstergede kipin altında yazılan kısa açıklama (ne yapar, neye göre tutar).
    const char* AttitudeModeDescription(AttitudeMode mode);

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
        double altitude = 0.0;               // m: atmosferli (basık) cisimde jeodezik yükseklik, diğerlerinde ortalama yarıçapın üstünde
        // m; kaçış yörüngesinde yeröte HUGE_VAL. Basık cisimde ekvator yarıçapına göre (NASA/NORAD alışkanlığı: r − a).
        double periapsisAltitude = 0.0, apoapsisAltitude = 0.0;
        bool ellipsoid = false;              // basık cisim (referans elipsoidi): irtifa jeodezik, apsisler ekvator yarıçapına göre
        double up[3] = { 0, 1, 0 };          // yerel düşey (basık cisimde elipsoit normali, diğerlerinde radyal), yörünge eksenleri
        double eccentricity = 0.0, orbitalSpeed = 0.0, surfaceSpeed = 0.0;
        bool surfaceFrame = false;           // ileri/geri yönleri yüzeye göre hızdan
        std::string body;                    // yörüngesi hesaplanan cisim (etki alanının sahibi)
        double inclinationDeg = 0.0;         // cismin ekvatoruna göre eğim (IAU kutbu; gök çerçevesi yoksa sahne +Y'ye göre)
        EntityId bodyEntity = InvalidEntity;
        double bodyCenter[3] = { 0, 0, 0 }; // cismin sahnedeki merkezi (ufuk çizgisi, irtifa)
        double bodyRadius = 0.0;             // m: ortalama yarıçap
        // Koni geometrisi (Curtis §2.5–3.4, sahne eksenlerinde, cisim merkezine göre): μ, yarı büyük eksen (açık yörüngede < 0),
        // apsis yarıçapları, yerberi yönü (eksantrisite vektörü; dairede konum yönü), yörünge normali (ĥ) ve apsislere kalan
        // süre (Kepler denklemi; açık yörüngede yeröte HUGE_VAL, geçilmiş yerberi HUGE_VAL).
        double gm = 0.0, semiMajorAxis = 0.0, periapsisRadius = 0.0, apoapsisRadius = 0.0;
        double periapsisDir[3] = { 1, 0, 0 }, normal[3] = { 0, 1, 0 };
        double timeToPeriapsis = 0.0, timeToApoapsis = 0.0, period = 0.0;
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

    // Plan türü (aracın ve hedefin baskın çekicisine göre MakePlan seçer; yamalı konikler, Orbital/PatchedConic.h):
    //   Rendezvous  araç ve hedef aynı cismin etrafında: Lambert aktarımı, hedefin bekleme uzaklığı gerisine
    //   ToBody      hedef, aracın etrafında döndüğü cismin uydusu (Dünya → Ay): Lambert ile yakın geçiş noktasına (B-düzlemi
    //               nişanı), varışta yakalama Δv'si; etki alanına girince Capture'a geçer
    //   Capture     araç hedef cismin etki alanında: yakın geçişte daire yörüngeye giriş (gerekirse önce taban düzeltmesi)
    //   Escape      araç bir uydunun etrafında, hedef ana cismin etrafında (Ay → Dünya'daki ISS): kaçış hiperbolü v∞'si
    //               ana cisim merkezli Lambert'ten; etki alanından çıkınca Rendezvous'a geçer
    enum class PlanKind : uint8_t { Rendezvous, ToBody, Capture, Escape };
    const char* PlanKindName(PlanKind kind);

    struct TransferPlan
    {
        PlanPhase phase = PlanPhase::None;
        PlanKind kind = PlanKind::Rendezvous;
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
        double idealEpoch = 0.0;                 // = kalkış (birinci itki) anı
        double planEpoch = 0.0;                  // planın kurulduğu an (kalkışa dek itkisiz yol)
        double departureTime = 0.0;              // birinci itkinin ortası (fizik saati); öncesi dönme ve hazırlık
        double coastR[3] = { 0, 0, 0 }, coastV[3] = { 0, 0, 0 };   // plan anındaki eylemsiz durum
        double trailSeconds = 0.0;               // giriş noktası hedefin bu kadar saniye gerisi (aynı yörüngede)
        double burnSeconds = 0.0;                // birinci itkinin süresi (sınırlardaki ivmeyle)
        bool mainEngine = false;                 // birinci itki ana motorla mı (değilse RCS ötelemesi)
        double idealR[3] = { 0, 0, 0 }, idealV[3] = { 0, 0, 0 };   // merkez cisme göre eylemsiz (m, m/s)
        Geometry::DVec3 arrivalPoint{ 0, 0, 0 };
        // Yamalı konik planlar (kind ≠ Rendezvous): çekici cisimler CelestialFrame::Attractors dizinleriyle değil, varlık
        // kimliğiyle tutulur (liste kare kare yeniden kurulur). Durumlar sahne merkezine göre eylemsiz eksenlerde.
        EntityId centerBody = InvalidEntity;     // planın merkez cismi (ToBody: araçın çekicisi, Capture: hedef, Escape: aracın)
        EntityId otherBody = InvalidEntity;      // ToBody: hedef cisim, Escape: ana cisim
        double aimR[3] = { 0, 0, 0 };            // ToBody: merkez cisme göre sabit nişan noktası (varışta), Capture: taban noktası
        double vinf[3] = { 0, 0, 0 };            // Escape: istenen kaçış v∞ (ana cisme göre eylemsiz)
        double captureRadius = 0.0;              // m: yakalama yörüngesinin yarıçapı
        bool singleBurn = false;                 // Capture: yalnız tabanda daire yörüngeye giriş
        // ToBody, itki bölme: aktarım itkisi yerberide ~30°'lik yaydan uzun sürecekse (kütleçekim kaybı) önce yalnız yeröte
        // yükseltilir (hız yönünde, enerji raiseEnergy'ye); itki bitince plan yeni yörüngeden yeniden kurulur.
        bool raise = false;
        double raiseEnergy = 0.0;                // J/kg: hedef özgül yörünge enerjisi
    };

    // Aracın manevra sınırları (betik her karede verir; 0: sınırsız / bilinmiyor). Plan bu sınırların dışındaki manevrayı
    // önermez: toplam Δv ≤ deltaV, itki süresi = Δv / ivme, ana motor itkisinden önce itki ekseni Δv yönüne döndürülür.
    struct VehicleLimits
    {
        double rcsAccel = 0.0;      // m/s²: öteleme iticileriyle (her yönde)
        double mainAccel = 0.0;     // m/s²: ana motorla (gövde +Y)
        double deltaV = 0.0;        // m/s: kalan yakıtın Δv'si
        double maxRate = 0.0;       // rad/s: en büyük dönme hızı
        double rcsBurnLimit = 60.0; // s: RCS ile bundan uzun itki yapılmaz (ana motora geçilir)
    };

    // Tünel geçiş puanı (eğitim ve ödül için; arayüzde gösterilmez). Her güncellemede araç giriş rotası tünelinin ya da
    // hedef yörünge tünelinin içindeyse puan dt·(1 − (d/w)²) artar (d: tünel eksenine uzaklık, w: yarı genişlik).
    struct TunnelScore
    {
        double seconds = 0.0;        // ölçülen süre (hedef ve tünel varken)
        double insideSeconds = 0.0;
        double points = 0.0;
        double sumSquares = 0.0;     // Σ dt·(d/w)² (içerideyken)
        bool inside = false;
        double offset = 0.0;         // m: son ölçülen uzaklık (en yakın tünele)
        int tunnel = 0;              // 0: yok, 1: giriş rotası, 2: hedef yörüngesi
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
        // Üç eksenli hedef yönelim (gövde → dünya, satır düzeni). Verilirse direction yerine bu tutulur: açı hatası
        // dönme vektörü φ (Rᵀ R_ref'in logaritması) ile, yuvarlanma dahil.
        bool hasReference = false;
        double reference[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
        // Faz düzlemi ölü bandı (yalnız hasReference; gövde X, Y, Z ekseni başına, rad): hata bandın içindeyse o eksen
        // sürüklenir, dışına çıkınca yalnız aşan kısım düzeltilir. rateDeadband: bant içinde bu hızın altında itici ateşlenmez.
        double deadband[3] = { 0, 0, 0 };
        double rateDeadband = 0.0;            // rad/s
    };
    // Hız döngüsünün zaman sabiti (s): 0,25; güçlü iticili araçta (T/I > 0,4 rad/s²) kısalır. PWPF modülatörü |u| < U_on/K = 0,1
    // komutunu ateşlemez (Pwpf.h), yani 0,1 τ T/I'nin altındaki dönme hızı söndürülemez; τ bu hızı 0,01 rad/s'de tutar.
    double RateLoopTime(double inertia, double torque);
    // u: eksen başına tork komutu [−1, 1].
    void AttitudeControl(const AttitudeControlInput& in, double u[3]);

    class PilotAssist
    {
    public:
        static constexpr double SurfaceFrameAltitude = 25000.0;   // m: bunun altında ileri/geri yüzeye göre hız
        static constexpr double ApproachDistance = 2000.0;        // m

        EntityId vehicle = InvalidEntity;
        EntityId target = InvalidEntity;
        // Tab adaylarının gösterim uzaklığı (m; Orbital/OrbitSelection RangeSteps, yüzeye ölçülür). 0: sınırsız.
        double selectionRange = 0.0;
        AttitudeMode mode = AttitudeMode::Hold;
        double commandDirection[3] = { 0, 1, 0 };   // Direction kipinin yönü (sahne ekseni; VehicleController yazar)

        void Reset();
        // Klavye: Tab / Shift+Tab hedef; T SAS (Hold ↔ Manual); 1–0 yönelim modları (aynı tuşa yeniden basınca Hold);
        // P plan kur / yenile, Shift+P planı sil.
        void HandleInput(const Scene& scene, const ScriptInputState& keys, double time);
        void CycleTarget(const Scene& scene, int direction);
        void SetMode(AttitudeMode m);
        // Elle dönme girdisi: otomatik yön modundan Hold'a geçer, tutulan yönelim bırakılır.
        void ManualOverride();
        // Seçili modun tork komutu (u ∈ [−1, 1]). Tutulan yönelimi yönetir: Hold'da dönme HoldCaptureRate'in altına inince
        // o anki yönelim yakalanır; yön modlarında yakalanan yönelim her kare en kısa dönmeyle istenen yöne çevrilir
        // (yuvarlanma kaymaz). Açı tutma, açık/kapalı RCS'nin (darbe modülasyonu, ölü bölge) dönmeyi sürekli bırakmasını
        // önler: araç tutulan yönelimin çevresinde sınır döngüsünde kalır (Wie, "Space Vehicle Dynamics and Control" §7.3).
        // false: mod elle.
        bool AttitudeCommand(const Scene& scene, double time, AttitudeControlInput in, double u[3]);
        static constexpr double HoldCaptureRate = 0.02;   // rad/s
        // Coast kipinde kuyruk Güneş'e tutuş etkin mi (araç tanımlı, kat bağlı değil, Güneş yönü var). Değilse Coast = Hold.
        bool CoastSunTail(const Scene& scene) const;
        // Göstergede yazılan kip (Coast etkin değilse Hold).
        AttitudeMode DisplayMode(const Scene& scene) const;
        // Tutulan yönelime göre hata dönme vektörü (gövde eksenlerinde, rad): φ = log(Rᵀ R_ref). Tutulan yönelim yoksa false.
        bool AttitudeError(const double bodyToWorld[9], double phi[3]) const;

        // Her kare (fizikten sonra): göreli durum, yörünge özeti, plan güdümü.
        void Update(const Scene& scene, double time, bool plans = true);   // plans = false: yalnız durum (yörünge, göreli hareket, yaklaşma); her fizik adımında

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
        OrbitTunnel::Settings orbitTube;     // hedef yörünge tüneli
        VehicleLimits limits;
        // Dinamik manevra yardımı (P): plan yoksa ya da araç giriş tünelinden çıktıysa sınırlar içinde yeniden üretilir.
        bool assist = false;
        // Bir gök cismine (Ay) giderken kurulacak daire yörüngenin irtifası (m, ortalama yarıçapın üstünde).
        double captureAltitude = 100e3;
        const OrbitTunnel::Tunnel& TargetOrbit() const { return m_targetOrbit; }
        // Tünelin çekicisi (Ephemeris::Body sırası): hedefin baskın cismi; tünel bu cismin merkezine göredir.
        int TargetOrbitBody() const { return m_targetOrbitBody; }
        const TunnelScore& Score() const { return m_score; }
        void ResetScore() { m_score = TunnelScore{}; m_scoreTime = -1.0; }
        // Kazanılacak hız (sahne eksenleri, m/s); otonom yaklaşma kapalıysa ya da itme gerekmiyorsa false.
        bool RendezvousCommand(double velocityToGain[3]) const;

    private:
        bool VehicleState(const Scene& scene, double jd, double r[3], double v[3]) const;
        void UpdatePlan(const Scene& scene, double time);
        void UpdateTunnelsAndScore(const Scene& scene, double time);
        // Yamalı konik planlar (PilotAssistTransfer.cpp). MakeBodyPlan: −1 bu durum için değil (Rendezvous), 0 plan yok, 1 kuruldu.
        int MakeBodyPlan(const Scene& scene, double time);
        void UpdateBodyPlan(const Scene& scene, double time);
        // Birinci itkinin yürütülmesi aracın sınırlarıyla: hazırlık (itkinin ortasına dek: dönme + yarım itki), itki süresi,
        // ana motor mu. Olanaksızsa false. axis: itki ekseni (gövde +Y) eylemsiz eksenlerde.
        bool Execution(const double dv[3], const double axis[3], double& lead, double& burn, bool& main) const;
        void ThrustAxisInertial(const Scene& scene, const double toLocal[9], double axis[3]) const;
        OrbitTunnel::Tunnel m_targetOrbit;
        EntityId m_targetOrbitOf = InvalidEntity;
        int m_targetOrbitBody = -1;
        TunnelScore m_score;
        double m_scoreTime = -1.0;
        double m_nextAssist = 0.0;

        RelativeState m_relative;
        OrbitSummary m_orbit;
        TransferPlan m_plan;
        std::string m_notice;
        double m_r[3] = { 0, 0, 0 }, m_vSurface[3] = { 0, 0, 0 };
        // Etkin cisme (etki alanı) göreli konum ve eylemsiz hız (sahne eksenlerinde): yörünge özeti ve yönelim kipleri.
        double m_rOrbit[3] = { 0, 0, 0 }, m_vInertialLocal[3] = { 0, 0, 0 };
        bool m_stateValid = false;
        bool m_referenceValid = false;      // AttitudeCommand: tutulan yönelim
        double m_reference[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
        RendezvousGuidance m_guidance;
        RendezvousGeometry m_geometry;
    };
}
