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
    enum class WeaponKind : int { Kinetic = 0, Laser, Interceptor, Net, Count };
    const char* WeaponKindName(WeaponKind kind);       // dosyadaki anahtar: kinetic, laser, interceptor, net
    const char* WeaponKindLabel(WeaponKind kind);      // arayüz: "Kinetik top", "Lazer"…
    bool ParseWeaponKind(const std::string& text, WeaponKind& out);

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
    };

    struct WeaponState
    {
        int ammo = -1;
        double ready = 0.0;              // s: yeniden atışa kalan süre
        double temperature = 290.0;      // K (lazer)
        bool overheated = false;
        bool firing = false;             // lazer şu an yanıyor
        bool latch = false;              // tek atımlı silahlar: tetik bırakılana dek yeniden atmaz
    };

    struct HitBox
    {
        float center[3] = { 0, 0, 0 };   // gövde ekseninde (model ölçeksiz)
        float half[3] = { 1, 1, 1 };     // yarı boyutlar
    };

    enum class CombatAutonomy : int { None = 0, Hunter, Drone, Count };
    const char* CombatAutonomyName(CombatAutonomy mode);   // dosyada: none, hunter, drone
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
        double standoff = 600.0;         // m: avcının saldırı uzaklığı

        // Çalışma durumu (dosyaya yazılmaz)
        bool initialized = false;
        double hull = 0.0;
        std::vector<WeaponState> states;
        int selected = 0;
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
