#pragma once

// Uzay aracı dinamiği (motor; Ay modülü betiğindeki yasaların çok kademeli genellemesi). Sahneden bağımsızdır: girdi
// etkin VehicleCommand, çıkış gövde yönelimi ve dünya eksenindeki itki kuvveti; öteleme hareketini fizik (PhysicsWorld)
// yürütür.
//
//  - Dönme: Euler'in rijit cisim denklemi I ω̇ = τ − ω × (I ω) (Wie, "Space Vehicle Dynamics and Control" 2. bs., §5.1),
//    asal eksenlerde; yönelim kuaterniyonu q̇ = ½ q ⊗ (0, ω) her alt adımda sabit ω ile tam üstel güncellenir.
//    Tork: eksen başına u ∈ [−1, 1] × maxTorque (RCS çiftleri).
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
#include "Pwpf.h"

#include <string>
#include <vector>

namespace Nebula
{
    struct StageSpec
    {
        std::string entity;        // sahnedeki kat varlığının adı (bağlıyken araca göre konumlanır)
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
    };

    struct VehicleSpec
    {
        double dryMass = 1000.0;   // kg
        double fuel = 0.0;         // kg (başlangıç)
        double thrust = 0.0;       // N: aracın kendi ana motoru
        double isp = 300.0;        // s
        double radius = 1.0;       // m: eylemsizlik silindiri
        double height = 2.0;       // m
        double translateThrust = 1600.0;   // N: öteleme (eksen başına)
        double maxTorque = 1424.0;         // N·m: eksen başına
        double maxRate = 0.35;             // rad/s: otomatik yönelimin en büyük dönme hızı
        double rcsThruster = 445.0;        // N: tek dönme iticisi (yakıt hesabı; eksen başına bir çift)
        double rcsIsp = 290.0;             // s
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
        Pwpf::State pwpf[3];
        // Kenetlenmiş araçlar (yığın): eklenen kütle ve yığın kütle merkezine göre eylemsizliğe katkı (paralel eksen
        // teoremi, gövde asal eksenlerinde). TotalMass ve Inertia bunları içerir.
        double attachedMass = 0.0;
        double attachedInertia[3] = { 0, 0, 0 };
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
    }
}
