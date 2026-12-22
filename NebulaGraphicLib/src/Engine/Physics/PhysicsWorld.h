#pragma once

// Oyun nesneleri için öteleme dinamiği ve çarpışma. İki çözücü vardır (SceneEnvironment::mode):
//
// ORTAK KUVVETLER
//  - Düzgün yerçekimi alanı: F = m g (SceneEnvironment::gravity).
//  - Newton'un evrensel çekim yasası: F_ij = G m_i m_j (x_j - x_i) / |x_j - x_i|³ (Newton 1687, Principia, III. kitap).
//    Cisimler nokta kütledir; yumuşatma (softening) yoktur.
// Zaman adımı sabittir ve kare süresinden bağımsızdır: biriktirici (accumulator) ile kare başına tam sayıda adım
// atılır (Fiedler 2004, "Fix Your Timestep!").
//
// FİZİK MODU (kesin; yaklaşık yöntem yoktur)
//  - İntegrasyon: hız-Verlet (Verlet 1967; Swope ve ark. 1982, J. Chem. Phys. 76, 637). Simplektik: enerji hatası
//    sınırlı kalır, sürüklenmez (Hairer, Lubich & Wanner 2003).
//  - Çarpışma: olay güdümlü (event-driven) yöntem (Alder & Wainwright 1959, J. Chem. Phys. 31, 459; Rapaport,
//    "The Art of Molecular Dynamics Simulation", 2. bs., böl. 14). Adım içinde ivme sabit alındığında (Verlet'in konum
//    güncellemesiyle aynı varsayım) bağıl hareket t'nin polinomudur; temas anı bu polinomun en küçük kökü olarak
//    makine duyarlığında bulunur, adım o ana bölünür, cisimler hiçbir zaman iç içe geçmez.
//  - Çarpma: Newton'un çarpma yasası v_n' = -e v_n ve momentum korunumu (dürtü J = -(1+e) v_n / (1/m_A + 1/m_B);
//    Goldsmith, "Impact", 1960). Kayıp enerji ΔK = ½ μ (1 - e²) v_n² (μ indirgenmiş kütle) hesapta tutulur.
//    Küreler sürtünmesizdir (pürüzsüz): temas kuvveti merkezden geçer, tork yoktur; dönme dinamiği gerekmez.
//  - Kalıcı temas (dinlenen cisim): tek yönlü kısıt, Signorini koşulu: λ ≥ 0, a_n ≥ 0, λ a_n = 0. Temas kuvvetleri
//    bu doğrusal tamamlayıcılık probleminin (LCP) çözümüdür (Baraff 1994, "Fast contact force computation for
//    nonpenetrating rigid bodies", SIGGRAPH); çözüm yinelemeli (projected Gauss-Seidel) yakınsamaya kadar bulunur.
//  - Kraterli küre (gök cismi arazisi, CraterTerrain.h): boşluk g(t) = D(d(t)) − r, D yüzeye işaretli uzaklık.
//    Polinom değildir; temas anı korunumlu ilerlemeyle bulunur (conservative advancement; Mirtich 1996, "Impulse-based
//    dynamic simulation of rigid body systems", doktora tezi, UC Berkeley, §2.3): D 1-Lipschitz olduğundan
//    t ← t + g / v_max adımı teması atlamaz (v_max adım içindeki bağıl hız üst sınırı). Sıyırarak yaklaşmada yavaş
//    yakınsarsa örnekleme + ikiye bölme ile bitirilir. Kalıcı temasın eğrilik terimi Δvᵀ H Δv, uzaklık alanının
//    Hessiyeni H'nin Δv yönündeki merkezi farkıyla hesaplanır (normal alanının türevi; küre için (|Δv|² − v_n²)/|d|).
//  - e < 1 ile zıplayan cisim sonsuz sayıda, giderek kısalan zıplamayla sonlu sürede durur (Zeno davranışı).
//    Bir sonraki uçuş süresi 2 v_n / |a_n| ZenoTime'ın altına inince serinin limitine geçilir: kalan zıplamaların
//    toplam süresi ≤ ZenoTime / (1 - e), enerjisi ½ μ v_n² olup tamamı dağılmış sayılır (bu dizinin kesin limitidir).
//
// OYUN MODU (yaklaşık yöntem — oyun motorlarındaki gibi hız ve kararlılık için)
//  - İntegrasyon: yarı örtük (simplektik) Euler.
//  - Ayrık çarpışma tespiti (adım sonunda iç içe geçme), ardışık dürtüler (sequential impulses), Baumgarte konum
//    düzeltmesi, izin verilen iç içe geçme payı (slop), Coulomb sürtünmesi, sekme eşiği
//    (Catto 2006, GDC "Fast and Simple Physics using Sequential Impulses"; Box2D'nin karışım kuralları).
//  - Enerji korunmaz ve küçük iç içe geçmeler görülebilir; sürtünme dönmesiz cisme uygulanır.
//
// Az sayıda nesne için CPU'da çalışır (GPU'ya gönderme ve geri okuma maliyeti hesaptan büyüktür). Çok sayıda
// parçacık için GPU'daki NBodySimulation kullanılır.

#include "../Scene/Scene.h"
#include "CraterTerrain.h"
#include "NBodyGravity.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace Nebula
{
    // Çarpıştırıcı geometrisi (fizik ve oyun mantığı aynı tanımı kullanır).
    // Düzlemin birim normali: yerel +Y ekseninin Transform dönüşüyle (Rz·Ry·Rx) döndürülmüş hali.
    void ColliderPlaneNormal(const TransformComponent& transform, double n[3]);
    // Küre çarpıştırıcısının dünya yarıçapı: radius × en büyük mutlak ölçek (m).
    double ColliderWorldRadius(const Entity& entity);

    // Çarpışma olayı: iki çarpıştırıcı bir adımda birbirine çarptı. speed: çarpma anındaki bağıl normal yaklaşma
    // hızı |v_n| (m/s), dürtü uygulanmadan önce. Oyun mantığı (iniş hızı, hasar) ve sesler için.
    struct ContactEvent
    {
        EntityId a = InvalidEntity, b = InvalidEntity;
        double speed = 0.0;
    };

    // Işın atma: origin + t·dir (dir birim olmalı), 0 ≤ t ≤ maxDistance. Küre ve düzlem çarpıştırıcılarıyla kesişim;
    // başlangıç noktasını içeren küreler (ör. atan nesnenin kendisi) atlanır. Kesişim yoksa false.
    // Yöntem: ışın-küre ikinci dereceden denklemi ve ışın-düzlem kesişimi (Ericson, "Real-Time Collision Detection",
    // 2005, §5.3.2 ve §5.3.1).
    bool RaycastColliders(const Scene& scene, const double origin[3], const double dir[3], double maxDistance, double& hitDistance,
        EntityId& hitEntity, EntityId ignore = InvalidEntity);

    struct PhysicsDiagnostics
    {
        SimulationMode mode = SimulationMode::Physics;
        double time = 0.0;              // simüle edilen süre (s)
        uint64_t steps = 0;
        int bodyCount = 0;
        int colliderCount = 0;
        double kineticEnergy = 0.0;     // J
        double potentialEnergy = 0.0;   // J (düzgün alan + karşılıklı çekim)
        double dissipatedEnergy = 0.0;  // J: ölçüm başından beri esnek olmayan çarpışmalarda dağılan (fizik modu)
        double baselineEnergy = 0.0;    // ölçümün başladığı andaki toplam enerji
        double baselineTime = 0.0;
        bool energyValid = false;
        bool energyConserved = true;    // kinematik cisim dış iş yaparsa veya oyun modunda enerji hesabı tutmaz
        double momentum[3] = { 0, 0, 0 };  // kg m/s
        bool fellBehind = false;        // son karede adım sınırı aşıldı: simülasyon gerçek zamandan yavaş
        ComputeBackend gravityBackend = ComputeBackend::Cpu; // çekim ivmesini son hesaplayan yol
        bool gpuGravityAvailable = false;                    // fp64 compute bağlı (SetGpuGravity)

        uint64_t collisions = 0;        // toplam çarpışma sayısı
        int restingContacts = 0;        // fizik modu: kalıcı temas sayısı
        int overlappingPairs = 0;       // fizik modu: iç içe yerleştirilmiş çiftler (fiziksel değil, atlanır)
        double maxContactDrift = 0.0;   // m: kalıcı temaslarda mesafe hatası (Verlet'in h² hatası)
        bool eventLimitHit = false;     // bir adımda olay sınırı aşıldı, adımın kalanı atlandı
        int gameContacts = 0;           // oyun modu: son adımdaki temas sayısı
        double maxPenetration = 0.0;    // m: oyun modu: son adımdaki en büyük iç içe geçme
    };

    class PhysicsWorld
    {
    public:
        // Kare süresini biriktirir ve sabit adımlarla ilerler. Atılan adım sayısını döndürür.
        // rate: zaman hızlandırma çarpanı (TimeWarp; adım boyu değişmez, kare başına adım sayısı artar; adım sınırı
        // maxSubSteps × ⌈rate⌉). wallBudget > 0: bu kare için en çok bu kadar gerçek saniye adım atılır (uygulamanın yanıt
        // vermesi için; adımlar aynı h ile atıldığından yörünge değişmez, yalnız oynatma hızı düşer).
        int Update(Scene& scene, double frameSeconds, double rate = 1.0, double wallBudget = 0.0);
        // Ray kademesi (TimeWarp): cisimler dışarıdan analitik ilerletildikten sonra saat ilerler; biriktirici boşalır.
        void AdvanceClock(double seconds);
        // Son adımda kalıcı temasta (yüzeyde duran) mı?
        bool IsResting(EntityId id) const;
        // Tek bir sabit adım (duraklatılmış sahnede adım adım ilerletmek için).
        void Step(Scene& scene);
        // Her sabit adımdan önce (adım başı saati t, adım boyu h): dış kuvveti ve kütleyi adım adım değiştiren sistemler
        // (araç dinamiği, Engine/Vehicle/VehicleController) için. Zaman hızlandırmada da her adımda çağrılır.
        std::function<void(Scene& scene, double t, double h)> preStep;
        // Her sabit adımdan sonra (adım sonu saati t, adım boyu h; konumlar sahneye yazılmış): adımın sonucunu kullanan
        // sistemler (mermi ve enkaz yayılımı, isabet denetimi; Engine/Combat). Zaman hızlandırmada da her adımda çağrılır.
        std::function<void(Scene& scene, double t, double h)> postStep;
        // Kütlesiz deneme parçacığının ivmesi (kısıtlı N-cisim; NBodyGravity.h "GM = 0 olan cisim çekmez ama ivmelenir"):
        // dinamik cisimlerle aynı alan, son hesaplanan kütle konumlarında (adım sonu): düzgün alan + Σ GMⱼ(xⱼ − x)/|xⱼ − x|³,
        // serbest düşen çerçevenin ivmesi a_ref çıkarılır, dönen çerçevede −ω̇×r − ω×(ω×r) − 2ω×v eklenir. Parçacık sahneye
        // etki etmez (mermi, enkaz). Henüz hiç adım atılmadıysa yalnız düzgün alan döner.
        void TestParticleAcceleration(const SceneEnvironment& env, const double x[3], const double v[3], double a[3]) const;
        // Saat, biriktirici, temaslar ve enerji ölçümü sıfırlanır.
        void Reset();
        // Saati verilen ana kurar (bölüm devri: benzetim saati kesintisiz sürer, Runtime/Scene/SceneHandoff).
        void SetTime(double t) { m_diagnostics.time = t; }
        // Enerji ölçümünü şu anki duruma göre yeniden başlatır.
        void RestartMeasurement() { m_baselineDirty = true; }

        const PhysicsDiagnostics& GetDiagnostics() const { return m_diagnostics; }
        // Son Update/Step çağrısındaki çarpışma olayları (bir sonraki çağrıda temizlenir).
        const std::vector<ContactEvent>& Contacts() const { return m_contacts; }
        // Sahne GPU yolunu seçtiğinde kullanılacak hesaplayıcı (sahibi grafik katmanıdır; nullptr: yok, CPU kullanılır).
        // Grafik cihazı kapanmadan önce nullptr ile çözülmelidir.
        void SetGpuGravity(IGravityAccelerator* gravity) { m_gpuGravity = gravity; m_diagnostics.gpuGravityAvailable = gravity != nullptr; }
        // Oyun modunda kalıcı temasın her adımda olay üretmemesi için alt sınır (m/s).
        static constexpr double ContactEventMinSpeed = 0.05;

        // Bir adımdaki en fazla çarpışma olayı ve Zeno limitine geçiş süresi (fizik modu).
        static constexpr int MaxEventsPerStep = 20000;
        static constexpr double ZenoTime = 1e-9; // s

    private:
        struct Body
        {
            Entity* entity = nullptr;
            bool rigid = false;          // RigidBodyComponent var (konumu/hızı fizik yazar)
            double x[3]{}, v[3]{}, a[3]{}, a1[3]{}, vp[3]{};
            double m = 0.0;
            double w = 0.0;              // ters kütle (durağan/kinematik/düzlem: 0)
            bool dynamic = false;        // kuvvetlerle hareket eder
            bool moving = false;         // konumu değişir (dinamik veya kinematik)
            bool uniform = false;
            bool mutual = false;
            bool hasCollider = false;
            ColliderShape shape = ColliderShape::Sphere;
            double radius = 0.0;         // dünya yarıçapı (m)
            double n[3]{ 0, 1, 0 };      // düzlem normali
            bool terrain = false;        // kraterli küre (arazi)
            CraterTerrain::Shape relief; // terrain: kraterler + sınırlar
            double restitution = 0.0, friction = 0.0;
            double f[3]{};               // dış kuvvet (N), kare boyunca sabit
            double drag = 0.0;           // karesel sürükleme katsayısı k (kg/m), yalnız oyun modu
        };

        struct RestingContact
        {
            EntityId a = InvalidEntity, b = InvalidEntity;  // b küre; a küre veya düzlem
            int ia = -1, ib = -1;
            double lambda = 0.0;         // temas kuvveti (N)
        };

        struct Event
        {
            bool found = false;
            double t = 0.0;
            int a = -1, b = -1;
        };

        void Gather(Scene& scene);
        void WriteBack();
        void ComputeAccelerations(const SceneEnvironment& env, bool next);
        void Measure(const SceneEnvironment& env);
        static bool FrameRotates(const SceneEnvironment& env);
        int FrameCenter(const SceneEnvironment& env) const;

        // Fizik modu
        void StepPrecise(const SceneEnvironment& env, double h);
        void Advance(const SceneEnvironment& env, double dt);
        Event FindEarliestEvent(double horizon);
        void ResolveCollision(const SceneEnvironment& env, int a, int b);
        void SolveRestingContacts(bool next);
        bool ContactFrame(int a, int b, bool next, double n[3], double& gap, double& curvature) const;
        // Çift sırası: a düzlem veya arazi (kraterli küre) ya da ilk küre, b küre.
        void OrderPair(int i, int j, int& a, int& b) const;
        bool TerrainPair(int a, int b) const { return m_bodies[a].terrain && m_bodies[a].shape == ColliderShape::Sphere && !m_bodies[b].terrain; }
        // Arazi–küre çiftinde ilk temas anı (korunumlu ilerleme); yoksa < 0.
        double TerrainContactTime(int a, int b, const double d0[3], const double dv[3], const double da[3], double horizon) const;
        bool IsResting(int a, int b) const;

        // Oyun modu (yaklaşık yöntem)
        void StepGame(const SceneEnvironment& env, double h);

        std::vector<Body> m_bodies;
        CpuGravity m_cpuGravity;
        IGravityAccelerator* m_gpuGravity = nullptr;
        std::vector<PointMass> m_masses;   // karşılıklı çekime katılan cisimler (m_bodies sırasıyla)
        double m_frameRef[3] = { 0, 0, 0 };    // son hesaplanan serbest düşen çerçeve ivmesi a_ref
        bool m_hasFrameRef = false;
        double m_frameCenterPos[3] = { 0, 0, 0 };   // dönen çerçevenin merkezi (son hesap)
        std::vector<int> m_massIndex;      // m_masses[k] → m_bodies indisi
        std::vector<double> m_massAcc;
        // J2'li cisimler (env.oblateBodies'in son adımdaki konumlarıyla)
        struct OblateSource { int body = -1; double x[3]{}, gm = 0.0, j2 = 0.0, radius = 0.0, pole[3]{}; };
        std::vector<OblateSource> m_oblate;
        // x noktasındaki toplam J2 ivmesini a'ya ekler; skip: kendisi atlanacak cismin m_bodies dizini.
        void AddOblateness(const double x[3], int skip, double a[3]) const;
        std::vector<RestingContact> m_resting;
        std::vector<ContactEvent> m_contacts;
        PhysicsDiagnostics m_diagnostics;
        double m_accumulator = 0.0;
        bool m_baselineDirty = true;
        double m_lastGravity[3] = { 0, 0, 0 };
        bool m_lastMutual = true;
        double m_lastRestitution = -1.0;
        SimulationMode m_lastMode = SimulationMode::Count;
        int m_lastBodyCount = -1;
    };
}
