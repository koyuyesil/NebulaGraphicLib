#pragma once

// Savaş sistemi: silahlar, mermi/önleyici/ağ/enkaz yayılımı, isabet, hasar ve parçalanma. Bileşen + sistem ayrımı: veri
// CombatComponent'te (Engine/Combat/CombatTypes.h), davranış burada. Bütün araçlar silahlarını VehicleCommand ile kullanır
// (insan, betik, otonomi, dış yapay zekâ aynı yol; Engine/Control/VehicleControl.h).
//
// Zamanlama (PhysicsWorld kancaları, sabit adım h; zaman hızlandırmada da her adım):
//   preStep  — ağ kitinin yörüngeden çıkarma itkisi (dış kuvvet).
//   postStep — adım sonundaki durumla: silahlar ateşlenir (mermi namlu ağzında, aracın hızı + namlu hızı; geri tepme momentumu
//              araca), mermi ve enkaz bir adım ilerler, isabetler denetlenir.
//
// Mermi ve enkaz yayılımı: kütlesiz deneme parçacığı, araçlarla aynı çekim alanında (PhysicsWorld::TestParticleAcceleration),
// hız-Verlet (Swope ve ark. 1982) ile aynı h. Önleyicinin güdüm ivmesi adım içinde sabittir: x ← x + v h + ½ (a_g + a_c) h²,
// v ← v + ½ (a_g + a_g′) h + a_c h.
//
// İsabet: mermi bir adımda p0 → p1; hedefin adım başı ve sonu konum ve yönelimiyle kutu çerçevesine çevrilir, kesit–kutu
// kesişimi (Ballistics::SegmentBox). Kinetik isabet: E = ½ m |v_göreli|², hedefe momentum m v_göreli (tam esnek olmayan; mermi
// gömülür). Lazer: ışın–kutu (ilk isabet), soğurulan güç α P (1 − e^{−2a²/w²}), a = vurulan yüzün eşdeğer daire yarıçapı.
// Ağ: hedef merkezi ağ ağzının yarıçapı içinden geçer ve göreli hız ağın dayanımının altındaysa yakalar.
//
// Dayanım sıfıra inince: kinetik/çarpma → parçalanma (NASA standart parçalanma modeli, Engine/Combat/Fragmentation; kopan kütle
// aracın kütlesi), lazer → işlevsiz gövde (parçalanmaz). Korunan cisim (takım 0) parçalanmaz, yalnız "yok edildi" olur.

#include "Fragmentation.h"
#include "../Control/VehicleControl.h"
#include "../Scene/Scene.h"

#include <unordered_map>
#include <vector>

namespace Nebula
{
    class PhysicsWorld;

    class CombatSystem
    {
    public:
        struct Projectile
        {
            WeaponKind kind = WeaponKind::Kinetic;
            bool debris = false;
            EntityId owner = InvalidEntity;
            int team = 0;
            double x[3] = { 0, 0, 0 }, v[3] = { 0, 0, 0 }, a[3] = { 0, 0, 0 };
            double px[3] = { 0, 0, 0 };         // adım başındaki konum (isabet kesiti)
            double mass = 0.0;
            double born = 0.0, life = 0.0;
            // Önleyici
            EntityId target = InvalidEntity;
            double deltaV = 0.0, accelMax = 0.0, gain = 4.0, closingSpeed = 300.0;
            double guidance[3] = { 0, 0, 0 };   // son adımın güdüm ivmesi (görsel: alev)
            // Kurgu silahlar: isabet / alan zararı (0: kinetik enerji), sersemletme
            double blastRadius = 0.0, blastEnergy = 0.0, stunTime = 0.0;
            bool enemyDecoyed = false;          // flare'e yöneldi
            double decoy[3] = { 0, 0, 0 }, decoyV[3] = { 0, 0, 0 };
            double damageScale = 1.0;
            // Ağ
            double netRadius = 0.0, deployTime = 1.0, netMaxSpeed = 50.0, kitThrust = 0.0, kitDeltaV = 0.0;
            // Enkaz
            double lc = 0.0;
            EntityId visual = InvalidEntity;    // büyük enkaz parçasının çizim varlığı
            bool wantsVisual = false;
            float size[3] = { 1, 1, 1 };        // çizim ölçeği (m)
            // Serbest takla (torksuz katı cisim; Euler denklemleri): yönelim dördeyi (x, y, z, w), gövde açısal hızı (rad/s) ve
            // ana eylemsizlik momentleri / kütle (m²). Kopma darbesinin rastgele momentiyle başlar.
            double q[4] = { 0, 0, 0, 1 }, omega[3] = { 0, 0, 0 }, inertia[3] = { 1, 1, 1 };
            bool alive = true;
        };

        enum class EventType { Fired, Hit, Destroyed, Disabled, Captured, NetTorn, Deorbited, Expired, ShieldHit, ShieldDown, Stunned, Ability, Blast, SparkHit };
        struct Event
        {
            EventType type = EventType::Hit;
            EntityId target = InvalidEntity, source = InvalidEntity;
            WeaponKind kind = WeaponKind::Kinetic;
            bool debris = false;
            int ability = -1;                   // Ability: AbilityKind
            double energy = 0.0;                // J
            double position[3] = { 0, 0, 0 };
            double time = 0.0;
        };

        // Lazer ışını (bu karenin son adımı; arayüz çizer — boşlukta ışın görünmez).
        struct Beam
        {
            EntityId owner = InvalidEntity, hit = InvalidEntity;
            double from[3] = { 0, 0, 0 }, to[3] = { 0, 0, 0 };
            double power = 0.0;                 // W: hedefte soğurulan
        };

        // Genişleyen enerji dalgası (EMP, Nova; kurgu): cephe düşman takımın aracına bir kez değer.
        struct Wave
        {
            WeaponKind kind = WeaponKind::Emp;
            EntityId owner = InvalidEntity;
            int team = 0;
            double x[3] = { 0, 0, 0 }, v[3] = { 0, 0, 0 };
            double born = 0.0, radius = 0.0, speed = 400.0, maxRadius = 100.0;
            double energy = 0.0, stun = 0.0;
            std::vector<EntityId> hit;
        };

        // Benzetim alanı: korunan cismin (ya da oyuncunun) bu uzaklığından öteye giden mermi ve enkaz izlenmez (m).
        double domainRadius = 60000.0;
        Nebula::EntityId domainCenter = InvalidEntity;
        // Parçalanma ayarı (izlenen en küçük parça ve sayı sınırı).
        Fragmentation::Settings fragmentation;
        size_t maxDebris = 4000;
        // Enkazın sahnede kalma süresi (s, eşit dağılımlı): oyun kuralı — gerçek enkaz yörüngede kalır. Üst uç <= 0: süresiz.
        double smallDebrisLife[2] = { 12.0, 25.0 }, largeDebrisLife[2] = { 45.0, 90.0 };

        void Reset();
        static bool HasCombat(const Scene& scene);
        // Kare başı: bileşenleri kurar, geçen karenin olaylarını ve ışınlarını temizler.
        void BeginFrame(Scene& scene, double time);
        // Aracın bu karedeki komutu: silah seçimi, nişan yardımı, tetik.
        void ApplyCommand(Scene& scene, Entity& vehicle, const VehicleCommand& command);
        // Güdümlü silahların hedefi (oyuncuda pilot yardımcısının hedefi, otonomide saldırı hedefi).
        void SetTarget(EntityId shooter, EntityId target) { m_targets[shooter] = target; }
        EntityId TargetOf(EntityId shooter) const;
        void PreStep(Scene& scene, const PhysicsWorld& physics, double t, double h);
        void PostStep(Scene& scene, const PhysicsWorld& physics, double t, double h);
        // Fizikten sonra (kare sonu): büyük enkaz parçalarının çizim varlıkları ve ışıklı parçacıklar. Yeni varlık oluşturabilir:
        // çağıran, önceden aldığı Entity işaretçilerini yeniden bulmalıdır.
        void EndFrame(Scene& scene, double time, float dt);

        // Seçili silahın nişan yönü: mermi hedefi vursun diye namlunun çevrileceği yön (sahne ekseni, birim) ve uçuş süresi.
        // İkisi de çekim alanında yayılarak çözülür (sabit nokta yinelemesi). Lazer: doğrudan hedefe.
        bool Lead(const Scene& scene, const PhysicsWorld& physics, const Entity& shooter, const Entity& target, double dir[3], double& tof) const;
        // Silahın dünyadaki ağzı ve atış ekseni.
        static bool Muzzle(const Entity& e, const WeaponSpec& w, double pos[3], double axis[3]);
        // Taret: nişan yönü (Lead) namlu ekseninin yalpa konisi içindeyse axis'i ona çevirir ve true döner.
        bool Turret(const Scene& scene, const PhysicsWorld& physics, const Entity& e, const WeaponSpec& w, double axis[3]) const;
        void Observe(const Scene& scene, const Entity& vehicle, VehicleObservation& out) const;

        const std::vector<Event>& Events() const { return m_events; }
        const std::vector<Projectile>& Projectiles() const { return m_projectiles; }
        const std::vector<Beam>& Beams() const { return m_beams; }
        const std::vector<Wave>& Waves() const { return m_waves; }
        // Araç bir dost sis perdesinin içinde mi (düşman nişan çözümü bulamaz).
        static bool Hidden(const Scene& scene, const Entity& e);
        // İkmal (istasyon hizmetleri): kalan oranları artırır; bir şey verildiyse true.
        static bool Repair(Entity& e, double joules);
        static bool Rearm(Entity& e, double fraction);
        // Varlığın isabet kutularını kapsayan kürenin yarıçapı (ölçekli, m).
        static double BoundingRadius(const Entity& e);
        // Dayanımı azaltır; sıfıra inerse yok eder ya da işlevsiz bırakır.
        void Damage(Scene& scene, Entity& target, double energy, EntityId source, WeaponKind kind, bool debris, const double at[3], double time);
        void Destroy(Scene& scene, Entity& target, EntityId source, double time, double extraMass = 0.0, WeaponKind kind = WeaponKind::Kinetic);
        uint64_t seed = 0x5EED5EED12345ull;

    private:
        struct Pose { double x[3] = { 0, 0, 0 }, R[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 }; bool valid = false; };
        void Initialize(Entity& e);
        void Fire(Scene& scene, const PhysicsWorld& physics, Entity& e, double t, double h);
        void FireLaser(Scene& scene, const PhysicsWorld& physics, Entity& shooter, const WeaponSpec& w, double t, double h);
        void Propagate(Scene& scene, const PhysicsWorld& physics, double t, double h);
        void Collide(Scene& scene, double t);
        void RamCheck(Scene& scene, double t);
        void UpdateDefense(Scene& scene, Entity& e, double t, double h);
        void UseAbility(Scene& scene, Entity& e, AbilityKind kind, double t);
        void HullContacts(Scene& scene, double t);
        // Enkaz parçası gövdeden seker (darbe, sürtünme, yeni takla). n: dış yüz normali (dünya).
        void Bounce(Scene& scene, Projectile& p, Entity& e, const double at[3], const double n[3], const double hull[3], double t);
        // Patlama kıvılcımları oyuncunun gövdesinden seker ve söner.
        void SparkContacts(Scene& scene, double t, double h);
        void Tumble(Projectile& p, const double impulse[3], const double arm[3]) const;
        // Verilen noktadaki kütleçekimi ivmesi (efektler araçlarla birlikte düşer); fizik henüz yoksa 0.
        void Gravity(const Scene& scene, const double x[3], const double v[3], double a[3]) const;
        void EmitEffect(Scene& scene, EnergyEffect fx) const;
        void UpdateWaves(Scene& scene, double t, double h);
        void Detonate(Scene& scene, const Projectile& p, const double at[3], const double v[3], EntityId direct, double t);
        void Stun(Entity& e, double seconds, EntityId source, double t);
        void Fireball(Scene& scene, const double at[3], const double v[3], double radius, double life, const float color[3], double luminance, double t);
        void Launch(Scene& scene, const PhysicsWorld& physics, Entity& e, size_t slot, EntityId target, double t);
        void Emit(Scene& scene, const double at[3], const double v[3], double radius, double luminance, const float color[3], double life, double t, int count, double spread);
        void Spawn(const Projectile& p);

        std::vector<Projectile> m_projectiles, m_spawned;
        std::vector<Event> m_events;
        std::vector<Beam> m_beams;
        std::vector<Wave> m_waves;
        std::unordered_map<EntityId, uint32_t> m_abilities;
        std::unordered_map<EntityId, bool> m_fire;
        std::unordered_map<EntityId, EntityId> m_targets;
        std::unordered_map<EntityId, Pose> m_prev;
        std::unordered_map<EntityId, int> m_lead;
        const PhysicsWorld* m_physics = nullptr;
        double m_fragmentMass = -1.0;   // ≥ 0: sıradaki Destroy'un kopan kütlesi (çarpışmanın NASA modeli değeri)   // son adımın fizik dünyası (nişan çözümü ve parçalanma için)
        Fragmentation::Rng m_rng;
        uint32_t m_visualCounter = 0;
        std::vector<EntityId> m_deadVisuals;   // süresi dolan enkazın çizim varlıkları (EndFrame siler)
    };
}
