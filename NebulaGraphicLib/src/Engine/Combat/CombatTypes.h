#pragma once

// Savaş bileşeni ve silah tanımları (veri; davranış Engine/Combat/CombatSystem). Bütün büyüklükler SI'dır.
//
// Dayanım (hull): aracın işlevini yitirmeden soğurabileceği enerji (J). Kinetik isabet ½ m v_göreli², lazer soğurulan ışınım
// enerjisi ∫ α P dt, çarpışan enkaz ½ m v² kadar azaltır. Bu bir OYUN KURALIDIR (hasarın enerjiyle ölçeklenmesi); kopma anındaki
// parçalanma NASA standart parçalanma modeliyle (Engine/Combat/Fragmentation) hesaplanır.
//
// İsabet hacmi: gövde ekseninde yönlü kutular (OBB). Ölçüler modelin kendi biriminde verilir, varlığın ölçeğiyle büyütülür.

#include <cstdint>
#include <string>
#include <vector>

namespace Nebula
{
    // Railgun ve sonrası KURGU silahlardır (oyun kuralı): enerji havuzu harcar, etkileri aşağıdaki alanlarla tanımlanır; gerçek bir
    // silahın çalışma ilkesini modellemezler. Mermileri yine aynı çekim alanında yayılır.
    //  Railgun: çok hızlı tek mermi, kalkanın bir bölümünü deler. Plasma: yavaş, kalkana etkili, küçük alan hasarı.
    //  Swarm: bir atımda art arda çıkan güdümlü enerji roketleri, hedeflere paylaştırılır. Emp: araçtan yayılan dalga; kalkanı
    //  boşaltır, sistemleri geçici kapatır. Nova: patladığı yerde genişleyen enerji dalgası (alan hasarı).
    enum class WeaponKind : int { Kinetic = 0, Laser, Interceptor, Net, Railgun, Plasma, Swarm, Emp, Nova, Count };
    const char* WeaponKindName(WeaponKind kind);       // dosyadaki anahtar: kinetic, laser, interceptor, net, railgun…
    const char* WeaponKindLabel(WeaponKind kind);      // arayüz: "Kinetik top", "Lazer"…
    bool ParseWeaponKind(const std::string& text, WeaponKind& out);
    void WeaponColor(WeaponKind kind, float rgb[3]);   // efekt ve arayüz rengi (doğrusal)
    double ShieldMultiplier(WeaponKind kind);          // kalkana verilen zararın çarpanı (oyun kuralı)
    double ShieldPierce(WeaponKind kind);              // kalkanı atlayıp gövdeye geçen oran (oyun kuralı)

    struct WeaponSpec
    {
        WeaponKind kind = WeaponKind::Kinetic;
        std::string name;
        float mount[3] = { 0, 0, 0 };    // gövde ekseninde namlu ağzı / ayna (m, model ölçeksiz)
        float axis[3] = { 0, 1, 0 };     // gövde ekseninde atış yönü (birim)
        int ammo = -1;                   // başlangıç atımı; −1 sınırsız
        double interval = 0.1;           // s: iki atış arası (lazer: kullanılmaz)
        double range = 2000.0;           // m: etkili menzil (lazer ışın boyu; diğerleri gösterge)
        // Taret yalpası (°): namlu gövde ekseni çevresinde bu koni içinde kendisi döner (atış denetimi: ateşte namlu hedefin
        // nişan yönüne çevrilir). 0: sabit namlu. Kinetik top, ağ ve lazer için; önleyici kendisi güdümlüdür.
        double gimbalDeg = 0.0;
        // Mermi, önleyici, ağ
        double projectileMass = 0.1;     // kg
        double muzzleSpeed = 1000.0;     // m/s, araca göre
        double projectileLife = 20.0;    // s
        // Lazer: Gauss ışını (Siegman, "Lasers", 1986, §17.1): w(z) = w₀ √(1 + (z/z_R)²), z_R = π w₀² / (M² λ).
        double laserPower = 0.0;         // W: çıkış
        double wavelength = 1.07e-6;     // m
        double beamWaist = 0.1;          // m: w₀ (çıkış aynasında)
        double beamQuality = 1.5;        // M²
        double efficiency = 0.35;        // elektrik → ışık
        // Isıl model (toplu kapasite + ışınımlı radyatör): C dT/dt = P_atık − ε σ A (T⁴ − T_çevre⁴).
        double heatCapacity = 6.0e4;     // J/K
        double radiatorArea = 20.0;      // m²
        double emissivity = 0.85;
        double temperatureLimit = 400.0; // K: aşılınca lazer kesilir, soğuyunca (sınırın 20 K altı) yeniden açılır
        // Önleyici: orantılı seyir (Zarchan, "Tactical and Strategic Missile Guidance", 6. bs., böl. 2): a = N V_c (Ω × r̂).
        double thrust = 0.0;             // N: en büyük itki (ivme sınırı thrust / kütle)
        double deltaV = 0.0;             // m/s: güdüm bütçesi
        double navigationGain = 4.0;     // N
        double closingSpeed = 300.0;     // m/s: istenen yaklaşma hızı (ekseni boyunca hızlanma)
        // Ağ (RemoveDEBRIS, Aglietti ve ark. 2020): ağzı açılan ağ, yakalanan cisme yörüngeden çıkarma kiti bağlar.
        double netRadius = 0.0;          // m: tam açık ağ yarıçapı
        double netDeployTime = 1.0;      // s
        double netMaxSpeed = 50.0;       // m/s: bu göreli hızın üstünde ağ yırtılır (yakalayamaz)
        double deorbitThrust = 0.0;      // N
        double deorbitDeltaV = 0.0;      // m/s
        // Kurgu silahlar (dosyada "weaponfx" satırı). Enerji birimi EN, CombatComponent::energyMax havuzundan.
        double energyCost = 0.0;         // EN: atış başına (lazer: saniyede)
        double blastRadius = 0.0;        // m: alan etkisi (0: yok)
        double blastEnergy = 0.0;        // J: isabet / alan merkezindeki zarar
        double stunTime = 0.0;           // s: vurulan düşmanın sistemleri kapalı kalır
        int salvo = 1;                   // bir atımda çıkan mermi
        double salvoDelay = 0.12;        // s: salvo mermileri arası
    };

    struct WeaponState
    {
        int ammo = -1;
        double ready = 0.0;              // s: yeniden atışa kalan süre
        double temperature = 290.0;      // K (lazer)
        bool overheated = false;
        bool firing = false;             // lazer şu an yanıyor
        bool latch = false;              // tek atımlı silahlar: tetik bırakılana dek yeniden atmaz
        int salvoLeft = 0;               // sırada bekleyen salvo mermisi
        double salvoTimer = 0.0;         // s
        int salvoIndex = 0;
    };

    // Savunma yetenekleri (KURGU, oyun kuralı): enerji harcar, süresi ve bekleme süresi vardır.
    //  Absorber: yarıçap içindeki dostların aldığı zararı strength oranında emer. Flare: araca güdümlü mermileri kendine çeker.
    //  Smoke: yanıltma bulutu; içindeki dosta düşman nişan çözümü bulamaz. Jammer: yarıçaptaki düşmanların nişanını bozar.
    enum class AbilityKind : int { Absorber = 0, Flare, Smoke, Jammer, Count };
    constexpr int AbilityCount = static_cast<int>(AbilityKind::Count);
    const char* AbilityKindName(AbilityKind kind);     // dosyada: absorber, flare, smoke, jammer
    const char* AbilityKindLabel(AbilityKind kind);
    bool ParseAbilityKind(const std::string& text, AbilityKind& out);
    struct AbilitySpec
    {
        bool available = false;
        double energyCost = 20.0;        // EN
        double cooldown = 15.0;          // s
        double duration = 5.0;           // s
        double radius = 100.0;           // m
        double strength = 0.7;           // Absorber: emilen oran; Jammer: nişan sapması (°)
    };
    struct AbilityState
    {
        double ready = 0.0;              // s: yeniden kullanıma kalan
        double left = 0.0;               // s: etkin kalan
        double position[3] = { 0, 0, 0 }, velocity[3] = { 0, 0, 0 };   // bırakılan bulut / flare
    };

    struct HitBox
    {
        float center[3] = { 0, 0, 0 };   // gövde ekseninde (model ölçeksiz)
        float half[3] = { 1, 1, 1 };     // yarı boyutlar
    };

    enum class CombatAutonomy : int { None = 0, Hunter, Drone, Escort, Count };
    const char* CombatAutonomyName(CombatAutonomy mode);   // dosyada: none, hunter, drone, escort
    bool ParseCombatAutonomy(const std::string& text, CombatAutonomy& out);

    struct CombatComponent
    {
        int team = 0;                    // 0 korunan/tarafsız, 1 oyuncu tarafı, 2 düşman
        double hullMax = 1.0e5;          // J
        double absorptivity = 0.5;       // lazer dalga boyunda yüzeyin soğurma oranı α
        std::vector<HitBox> hitboxes;
        std::vector<WeaponSpec> weapons;
        // Otonomi (düşman yapay zekâsı; Engine/Combat/CombatAutonomy): aracı ControlChannel'ın Autonomy kaynağıyla yönetir.
        CombatAutonomy autonomy = CombatAutonomy::None;
        std::string autonomyTarget;      // saldırılacak varlığın adı (ör. "ISS")
        double standoff = 600.0;         // m: avcının saldırı uzaklığı (refakatçi: düzen uzaklığı)
        double aiSpeed = 25.0;           // m/s: otonominin en büyük göreli hızı
        int rank = 0;                    // 0 sıradan, 1 seçkin, 2 komuta gemisi (puan ve gösterge)
        double jamRadius = 0.0;          // m: sürekli karıştırma yayan araç (0: yok)
        // Kalkan ve enerji (KURGU; "defense" satırı). shieldMax = 0: kalkansız (eski sahneler).
        double shieldMax = 0.0;          // J
        double shieldRegen = 0.0;        // J/s
        double shieldDelay = 4.0;        // s: son isabetten sonra yenilenme gecikmesi
        double energyMax = 0.0;          // EN (0: enerji sistemi yok, silahlar enerji istemez)
        double energyRegen = 0.0;        // EN/s
        AbilitySpec abilities[AbilityCount];

        // Çalışma durumu (dosyaya yazılmaz)
        bool initialized = false;
        double hull = 0.0;
        double shield = 0.0, energy = 0.0;
        double lastHitTime = -1e9;       // s: kalkan yenilenme gecikmesi ve HUD parlaması
        double stunnedFor = 0.0;         // s: EMP etkisi kalan
        double jammedFor = 0.0;          // s: karıştırma etkisi kalan
        double jamError = 0.0;           // °: karıştırmada nişan sapması
        double damageScale = 1.0;        // yükseltme: verdiği zarar çarpanı
        float shieldHit[3] = { 0, 1, 0 };   // sahne ekseni: kalkanın son vurulduğu yön
        double shieldFlash = 0.0;        // [0, 1]: kalkan görünürlüğü (sönümlenir)
        AbilityState abilityStates[AbilityCount];
        std::vector<WeaponState> states;
        int selected = 0;
        int formationSlot = 0;           // refakatçinin düzendeki yeri
        bool aimAssist = false;
        bool destroyed = false;          // parçalandı (varlık devre dışı)
        bool disabled = false;           // işlevsiz (lazerle yakıldı ya da ağla yakalandı): silah ve otonomi kapalı
        bool captured = false;
        double deorbitLeft = 0.0;        // m/s: ağ kitinin kalan Δv'si
        double deorbitThrust = 0.0;      // N
        double appliedForce[3] = { 0, 0, 0 };   // ağ kitinin dış kuvvete eklenen payı (N)
        uint64_t lastHitBy = 0;          // son isabet eden varlık (EntityId)
        double laserHeating = 0.0;       // W: son adımda soğurulan lazer gücü (görsel: ısınan nokta)
        float laserSpot[3] = { 0, 0, 0 };   // sahne ekseninde, varlık konumuna göre (m)
    };
}
