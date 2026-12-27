#pragma once

// Uzay aracı dinamiği (motor; Ay modülü betiğindeki yasaların çok kademeli genellemesi). Sahneden bağımsızdır: girdi
// etkin VehicleCommand, çıkış gövde yönelimi ve dünya eksenindeki itki kuvveti; öteleme hareketini fizik (PhysicsWorld)
// yürütür.
//
//  - Dönme: Euler'in rijit cisim denklemi I ω̇ = τ − ω × (I ω) (Wie, "Space Vehicle Dynamics and Control" 2. bs., §5.1),
//    asal eksenlerde; yönelim kuaterniyonu q̇ = ½ q ⊗ (0, ω) her alt adımda sabit ω ile tam üstel güncellenir.
//    Tork: araç RCS iticileri tanımlıysa (spec.rcs, Physics/Actuators) komut [öteleme, dönme] eyleyicilere dağıtılır ve
//    kuvvet ile tork yanan iticilerin toplamıdır (eğik nozulların yan etkileri dahil); yoksa eksen başına
//    u ∈ [−1, 1] × maxTorque. Bağlı katların itki yönlendirmesi eksen başına u × controlTorque eklenir.
//  - Eylemsizlik: araç ve bağlı katlar tek türdeş silindir (r, toplam boy h, toplam kütle m): I_x = I_z = m(3r² + h²)/12,
//    I_y = m r²/2 (gövde +Y ekseni). Kütle merkezinin kayması ihmal edilir.
//  - İtki ve yakıt: F = gaz × itki (en alttaki bağlı katın motoru; kat yoksa aracın motoru), ṁ = F / (Isp g0)
//    (Sutton & Biblarz, "Rocket Propulsion Elements" 9. bs., §2.3). Öteleme ve dönme iticileri ayrı Isp ile aracın
//    kendi yakıtından harcar. Kalan Δv ardışık katlar için Ciolkovski toplamıdır (Sutton & Biblarz §4.7).
//  - Kat ayırma: en alttaki bağlı kat bırakılır (Separated olayı); boş kat kendiliğinden ayrılmaz (autoStage hariç).
//    withNext işaretli kat bir üstündekiyle aynı anda ayrılır (ör. iki yan itici).
//  - Paralel katlar (yan iticiler, SLS'in SRB'leri): parallel işaretli kat bir üstündeki katla birlikte yanar; etkin motorlar
//    en alttaki bağlı kattan başlayıp ilk paralel olmayan kata dek (o dahil) olanlardır. Her motor kendi yakıtını harcar.
//  - Dış basınç: F = F_vak − p_a A_e (Sutton & Biblarz §3.4, Denk. 3-21); çıkış alanı deniz seviyesi itkisinden
//    A_e = (F_vak − F_dz) / p₀. Kütle akışı basınçtan bağımsızdır: ṁ = F_vak / (Isp_vak g₀).

#include "../Control/VehicleControl.h"
#include "../Physics/Actuators.h"
#include "Pwpf.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Nebula
{
    // Çarpışma gövdesi parçası: gövde Y ekseni boyunca kapsül (y0..y1 toplam boy, uçlar yarıküre), merkez X/Z kayması.
    // Katta katın merkezine, araçta aracın kökenine göredir. Çarpışma: Physics/CapsuleContact.h.
    struct HullCapsule
    {
        double y0 = 0.0, y1 = 0.0, radius = 0.0, x = 0.0, z = 0.0;
    };

    // Katın yönlendirilebilir motoru (itki yönlendirme, TVC): yalpa noktası katın merkezine göre (gövde ekseni), sıfır açıda
    // itki +Y. maxAngle: gövde X ve Z ekseni çevresinde (rad); maxRate: yalpa hızı (rad/s, 0: sınırsız). exitDistance: yalpa
    // noktasından lüle çıkışına (alevin yeri). Katın itkisi motorlarına eşit bölünür.
    struct EngineMount
    {
        double position[3] = { 0, 0, 0 };
        double maxAngle[2] = { 0, 0 };
        double maxRate = 0.0;
        double exitDistance = 0.0;
    };

    // Kat ayrıldıktan sonra aracın kalan değerleri (dosyada "stageafter"): fırlatma aracı yığını ile üstündeki uzay aracının
    // eylemsizlik silindiri, dönme sınırı, süzülüş tutuşu ve takip kamerası farklıdır. Ayrılma anında VehicleSpec ve
    // VehicleComponent'e yazılır (VehicleController); böylece kalkış ve yörünge tek sahnede, tek araçla sürer.
    struct VehicleConfiguration
    {
        double radius = 1.0, height = 2.0;      // m: eylemsizlik silindiri
        double maxRate = 0.35;                  // rad/s
        bool coastSunTail = false;              // AttitudeMode::Coast tanımı
        double holdDeadband[3] = { 0.0, 0.0, 0.0 }, holdRateDeadband = 0.0;
        double chaseForward[3] = { 0.0, 1.0, 0.0 }, chaseUp[3] = { 0.0, 0.0, -1.0 };   // takip kamerası (VehicleComponent::chaseAxes)
        double chasePitchDeg = 0.0, chaseSideDeg = 0.0;
    };

    struct StageSpec
    {
        std::string entity;        // sahnedeki kat varlığının adı (bağlıyken araca göre konumlanır)
        // Görünen adlar (dosyada "stagelabel", "stagestacklabel"): label katın kendi adı (ayrılma yazısı "LAS ayrıldı";
        // boşsa varlık adı); stackLabel bu kat zincirde bağlıyken aracın adı (ör. "Roket + kapsül"). Araç, bağlı katlar
        // içinde stackLabel'ı olan ilk katın adını taşır; hiçbiri yoksa kendi işaret adını (VehicleLabel).
        std::string label, stackLabel;
        double dryMass = 0.0;      // kg
        double fuel = 0.0;         // kg (başlangıç)
        double thrust = 0.0;       // N
        double isp = 0.0;          // s
        double offset = 0.0;       // m: katın merkezi gövde −Y yönünde bu uzaklıkta
        double length = 0.0;       // m: eylemsizlik modeline eklenen boy
        double seaLevelThrust = 0.0;   // N: deniz seviyesinde itki (0: dış basınç etkisi yok); thrust ve isp boşluk değerleri
        bool parallel = false;     // bir üstündeki katla birlikte yanar (yan itici)
        bool withNext = false;     // bir üstündeki katla aynı anda ayrılır
        double side[2] = { 0, 0 }; // m: katın merkezi gövde X ve Z yönünde (yan iticiler)
        double controlTorque = 0.0;    // N·m: bağlıyken eklediği eksen başına denetim torku (itki yönlendirme, TVC)
        // Azalan itki (katı yakıtlı motor): boşluk itkisi yanan kütle oranıyla thrust'tan thrustEnd'e doğrusal (0: sabit).
        // Kütle akışı ṁ = F / (Isp g₀) olduğundan toplam itki Isp g₀ m_p biçimden bağımsızdır; yanma süresi
        // t_b = Isp g₀ m_p ln(F₀/F₁) / (F₀ − F₁).
        double thrustEnd = 0.0;

        // Ayrıldıktan sonra serbest uçuş (FreeStageStep). Ayırma motorları: toplam itki sepThrust, sepDuration boyunca; yön
        // yan katta gövde X–Z'de dışa, araç üstündeki katta (offset < 0) +Y, altındakinde −Y; eksenel itki sepTilt kadar
        // gövde +X'e eğik (LAS atma motorunda bir lülenin küçük olması kuleyi yana iter). İki küme ağırlık merkezinden
        // sepPoint ± sepArm uzaklıkta, itki eşit bölünür. Aerodinamik gövde (bodyDiameter > 0): bodyLength boyunda silindir,
        // ucunda noseLength konisi. 0'lar: eski davranış (0,5 m/s ayrılma, yönelim sabit).
        double sepThrust = 0.0, sepDuration = 0.0, sepTilt = 0.0, sepPoint = 0.0, sepArm = 0.0;
        // Ayırma kuvveti motor değil yay / piroteknik itici (kaplama panelleri): dinamik aynı, egzoz alevi ve dumanı yok.
        bool sepSpring = false;
        double bodyLength = 0.0, bodyDiameter = 0.0, noseLength = 0.0;
        // Serbest kat eylemsizlik tensörü (kg·m², kütle merkezinde, gövde ekseninde): Ixx Iyy Izz Ixy Ixz Iyz (çarpımlar
        // tensör bileşenleridir: I_xy = −∫xy dm). Hepsi 0 ise bodyLength × bodyDiameter dolu silindir. Kavisli kabuk gibi
        // asal eksenleri gövde ekseniyle çakışmayan parçalar için (dosyada "stageinertia").
        double inertia[6] = { 0, 0, 0, 0, 0, 0 };
        // İtkisiz katın atılma anı (s, kalkıştan; AscentGuidance). 0: AscentProgram::jettisonTime (dosyada "stagejettison").
        double jettisonTime = 0.0;
        double axialCd = 0.75;     // eksenel sürükleme katsayısı (taban alanına göre, sabit)
        double crossflowCd = 1.2;  // çapraz akış sürükleme katsayısı (silindir, sabit)
        // Çarpışma gövdesi (dosyada "stagehull y0 y1 r [x z]"). Boşsa bodyLength × bodyDiameter tek kapsül; o da yoksa çarpışmaz.
        std::vector<HullCapsule> hull;
        // Yönlendirilebilir motorlar (dosyada "stageengine x y z a b hız çıkış"). Boşsa controlTorque soyut modeli.
        std::vector<EngineMount> engines;
        std::optional<VehicleConfiguration> after;   // bu kat ayrılınca geçerli olur
    };

    // Ayrılmış katın dönme durumu (öteleme rijit cisimde, PhysicsWorld). Gövde ekseni: ayrılma anındaki araç gövdesi.
    struct FreeStageState
    {
        int stage = -1;
        double q[4] = { 1, 0, 0, 0 };
        double omega[3] = { 0, 0, 0 };     // gövde (rad/s)
        double burnLeft = 0.0;             // s: ayırma motorlarının kalan yanma süresi
        double sepDir[3] = { 0, 0, 0 };    // gövde ekseninde birim itki yönü
        double applied[3] = { 0, 0, 0 };   // son adımda dış kuvvete eklenen (N, dünya)
        // Çarpışma: ayrılırken araçla iç içe (LAS kabuğu Orion'u sarar) olan çift, bir kez ayrılana dek denenmez.
        bool clearOfParent = false;
        int contacts = 0;                  // araçla ya da diğer katlarla temas sayısı (toplam, fizik adımı başına bir)
        double contactImpulse = 0.0;       // en büyük normal darbe (N·s)
    };

    struct VehicleSpec
    {
        double dryMass = 1000.0;   // kg
        double fuel = 0.0;         // kg (başlangıç)
        double thrust = 0.0;       // N: aracın kendi ana motoru
        double isp = 300.0;        // s
        double radius = 1.0;       // m: eylemsizlik silindiri
        std::vector<HullCapsule> hull;     // çarpışma gövdesi (dosyada "hull y0 y1 r [x z]"; boşsa araç kendisi çarpışmaz)
        double height = 2.0;       // m
        double translateThrust = 1600.0;   // N: öteleme (eksen başına)
        double maxTorque = 1424.0;         // N·m: eksen başına
        double maxRate = 0.35;             // rad/s: otomatik yönelimin en büyük dönme hızı
        double rcsThruster = 445.0;        // N: tek dönme iticisi (yakıt hesabı; eksen başına bir çift)
        double rcsIsp = 290.0;             // s
        // Süzülüş yönelimi (PilotAssist AttitudeMode::Coast, yanmalar arası): kuyruk (−Y) Güneş'e eylemsiz tutuş. Dosyada
        // "coast sunTail dbX dbY dbZ rateDb" (rad, rad/s).
        bool coastSunTail = false;
        // Yönelim tutma ölü bandı (SAS ve süzülüş; faz düzlemi, gövde X, Y, Z; rad) ve bant içi hız eşiği (rad/s). 0: kapalı.
        double holdDeadband[3] = { 0.0, 0.0, 0.0 };
        double holdRateDeadband = 0.0;
        // RCS dönme torkunun eksen başına üst sınırı (N·m, gövde X, Y, Z; dosyada "rcstorque x y z"; 0: sınır yok). Ötelemeye göre
        // boyutlanmış güçlü iticilerde dönme komutu kısılır; yoksa en kısa darbe bile aracı ince denetlenemeyecek kadar döndürür.
        double rcsTorqueLimit[3] = { 0.0, 0.0, 0.0 };
        // RCS eyleyicileri (çalışma anı, kaydedilmez): sahnedeki grup 0 iticilerinden VehicleController kurar. Boşsa
        // translateThrust / maxTorque / rcsThruster soyut modeli kullanılır.
        Actuators::Set rcs;
        double dragArea = 0.0;             // m²: C_D·A (sabit sürükleme katsayısı; StandardAtmosphere.h, Aerodynamics::Drag)
        std::vector<StageSpec> stages;     // alttan üste: stages[0] ilk yanan
        bool autoStage = false;            // boşalan kat kendiliğinden ayrılır
    };

    struct VehicleState
    {
        double q[4] = { 1, 0, 0, 0 };      // gövde → dünya (w, x, y, z)
        double omega[3] = { 0, 0, 0 };     // gövde (rad/s)
        double fuel = 0.0;                 // aracın kendi yakıtı (kg)
        std::vector<double> stageFuel;     // katların yakıtı
        int firstAttached = 0;             // stages[firstAttached..] bağlı
        float throttle = 0.0f;             // son uygulanan
        float rcsLoad = 0.0f;              // Σ|dönme komutu| (son)
        float translate[3] = { 0, 0, 0 }, rotate[3] = { 0, 0, 0 };   // son uygulanan
        std::vector<float> rcsLevels;      // son adımda RCS eyleyicilerinin düzeyleri (spec.rcs sırası)
        std::vector<std::vector<double>> gimbal;   // katların motor açıları (kat başına motor × 2, rad)
        Pwpf::State pwpf[3];
        // Kenetlenmiş araçlar (yığın): eklenen kütle ve yığın kütle merkezine göre eylemsizliğe katkı (paralel eksen
        // teoremi, gövde asal eksenlerinde). TotalMass ve Inertia bunları içerir.
        double attachedMass = 0.0;
        double attachedInertia[3] = { 0, 0, 0 };
        // Hareketli eklentiler (Vehicle/Appendages, güneş paneli kanatları): kütleleri aracın kütlesine dahildir; silindir
        // modelinden çıkarılıp gerçek konumlarıyla eklenir. Gövde ekseninde, aracın kökenine göre: eylemsizlik tensörü ve
        // zaman türevi (satır düzeni 3×3), göreli açısal momentum h_rel = Σ(I_c ω_rel + m c × ċ) ve türevi. Gövde denklemi
        // (önceden belirlenmiş hareketli eklentiler; Hughes, "Spacecraft Attitude Dynamics" §3.3):
        // I ω̇ = τ − İ ω − ḣ_rel − ω × (I ω + h_rel). Her fizik adımından önce VehicleController doldurur.
        double appendageMass = 0.0;
        double appendageInertia[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        double appendageInertiaRate[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        double appendageMomentum[3] = { 0, 0, 0 };
        double appendageMomentumRate[3] = { 0, 0, 0 };
    };

    struct VehicleStepResult
    {
        double force[3] = { 0, 0, 0 };     // dünya ekseninde (N), bu adım boyunca sabit
        int separated = -1;                // bu adımda ayrılan ilk katın dizini
        int separatedCount = 0;            // birlikte ayrılan kat sayısı (separated, separated + 1, …)
    };

    namespace VehicleDynamics
    {
        VehicleState Initial(const VehicleSpec& spec, const double bodyToWorld[9]);
        double TotalMass(const VehicleSpec& spec, const VehicleState& state);
        double TotalFuel(const VehicleSpec& spec, const VehicleState& state);
        double StartFuel(const VehicleSpec& spec);
        double DeltaV(const VehicleSpec& spec, const VehicleState& state);
        // Etkin motorlar (tam gaz, dış basınç p_a): bağlı katlardan paralel zincir ya da aracın kendi motoru; boş motor 0.
        double EngineThrust(const VehicleSpec& spec, const VehicleState& state, double ambientPressure = 0.0);
        // Etkin motorların tam gazdaki kütle akışı (kg/s).
        double EngineMassFlow(const VehicleSpec& spec, const VehicleState& state);
        // Etkin zincirdeki son (paralel olmayan) katın dizini; kat yoksa −1 (aracın kendi motoru).
        int SustainerStage(const VehicleSpec& spec, const VehicleState& state);
        // Tam gazda etkin ana motor ivmesi; bağlı kat boşsa ayrıldıktan sonraki motor (planlama için).
        double MainAccel(const VehicleSpec& spec, const VehicleState& state);
        // Eksen başına denetim torku: aracın kendi (RCS) + bağlı katların itki yönlendirmesi.
        double ControlTorque(const VehicleSpec& spec, const VehicleState& state);
        // Eyleyicili RCS'nin eksen başına kullanılabilir torku: kapasite ile rcsTorqueLimit'in küçüğü.
        double RcsTorque(const VehicleSpec& spec, int axis);
        // Eksen başına denetim torku (N·m): RCS eyleyicilerinin saf eksen kapasitesi ya da maxTorque, + katların torku.
        void ControlTorqueAxes(const VehicleSpec& spec, const VehicleState& state, double torque[3], double ambientPressure = 0.0);
        // Eksen başına öteleme itkisi (N): RCS eyleyicilerinin saf kuvvet kapasitesi ya da translateThrust.
        void TranslateThrustAxes(const VehicleSpec& spec, double thrust[3]);
        // Kütle merkezi (gövde, araç kökenine göre): araç kökende, bağlı katlar merkezlerinde (side, −offset).
        void CenterOfMass(const VehicleSpec& spec, const VehicleState& state, double c[3]);
        // Yanan bağlı katların yönlendirilebilir motorları (konum kütle merkezine göre, itki = gaz × kat itkisi / motor sayısı).
        // owner: her motorun (kat, motor) dizini. Gaz 0 iken tam gaz alınır (kapasite için).
        void GimbalEngines(const VehicleSpec& spec, const VehicleState& state, double ambientPressure, float throttle,
            std::vector<Actuators::GimbalEngine>& engines, std::vector<std::pair<int, int>>* owner = nullptr);
        void Inertia(const VehicleSpec& spec, const VehicleState& state, double inertia[3]);
        void BodyToWorld(const VehicleState& state, double m[9]);
        void SetBodyToWorld(VehicleState& state, const double m[9]);

        // Bir adım. command: elle ve denetleyiciden birleşmiş komut. autoTorque: otomatik yönelimin sürekli tork komutu
        // (nullptr: kapalı); elle dönme ekseni ölü bölgeyi aşmayan eksenlerde PWPF darbelerine çevrilip uygulanır.
        // infiniteFuel: geliştirici modu (aracın kendi yakıtı ve RCS harcanmaz; katların yakıtı her zaman harcanır).
        // ambientPressure: motorların dış basıncı (Pa).
        VehicleStepResult Step(const VehicleSpec& spec, VehicleState& state, const VehicleCommand& command,
            const double* autoTorque, double dt, bool infiniteFuel = false, double ambientPressure = 0.0);
        // Katı ayır (en alttaki bağlı, withNext zinciriyle birlikte); ilk ayrılan kat dizini ya da −1. count: ayrılan sayı.
        int Separate(const VehicleSpec& spec, VehicleState& state, int* count = nullptr);

        // Serbest uçuşu olan kat (ayırma motoru ya da aerodinamik gövde tanımlı).
        bool HasFreeFlight(const StageSpec& st);
        // Katın görünen adı (label, yoksa varlık adı) ve bağlı katlara göre aracın adı (yoksa base).
        inline const std::string& StageLabel(const StageSpec& st) { return st.label.empty() ? st.entity : st.label; }
        inline const std::string& StackLabel(const VehicleSpec& spec, const VehicleState& state, const std::string& base)
        {
            for (size_t i = static_cast<size_t>(std::max(state.firstAttached, 0)); i < spec.stages.size(); ++i)
                if (!spec.stages[i].stackLabel.empty()) return spec.stages[i].stackLabel;
            return base;
        }
        // Ayrılma anı: aracın yönelimi ve gövde açısal hızı kata geçer.
        FreeStageState ReleaseStage(const StageSpec& st, int index, const VehicleState& vehicle);
        // Bir adım (h): ayırma motorları + aerodinamik (şerit yöntemi) kuvvet ve torku; Euler denklemleri ile dönme.
        // airVelocity: katın havaya göre hızı (dünya, m/s), density: hava yoğunluğu (kg/m³; atmosfersiz 0).
        // force: adım boyunca sabit dünya kuvveti (N).
        void FreeStageStep(const StageSpec& st, FreeStageState& s, double mass, const double airVelocity[3], double density,
            double h, double force[3]);
        void FreeStageInertia(const StageSpec& st, double mass, double inertia[3]);
        // Tam eylemsizlik tensörü ve tersi (satır düzeni 3×3, gövde ekseni): StageSpec::inertia ya da dolu silindir.
        void FreeStageInertiaTensor(const StageSpec& st, double mass, double I[9], double inverse[9]);
    }
}
