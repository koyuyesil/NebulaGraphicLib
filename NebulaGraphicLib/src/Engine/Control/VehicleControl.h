#pragma once

// Araç denetiminin ortak dili (Aşama 5, Architecture.md §27): eylem VehicleCommand, gözlem VehicleObservation.
// İnsan girdisi, kontrol betiği, otonomi düğümleri ve dış yapay zekâ (TCP köprüsü) aracı yalnız bu yapılarla yönetir.
// Bütün vektörler gövde ekseninde (öteleme, dönme) ya da sahne ekseninde (konum, hız) ve SI birimindedir.
//
// Gövde eksenleri (Ay modülü kuralı): +X sağ, +Y burun (ana motorun itki yönü), +Z geri.
// Dönme komutu eksenleri: x pitch, y yaw, z roll (gövde x, y, z çevresinde sağ el kuralı).

#include <cstdint>

namespace Nebula
{
    // Komutun kaynağı. Öncelik ControlChannel'da: insan girdisi eksen başına her zaman öncelikli.
    enum class ControlSource : uint8_t { Human, Script, Autonomy, External, Count };
    const char* ControlSourceName(ControlSource source);

    struct VehicleCommand
    {
        // Sürekli girdiler (her adım yeniden yazılır)
        float throttle = 0.0f;                 // ana motor gaz düzeyi [0, 1]
        float translate[3] = { 0, 0, 0 };      // öteleme iticileri, gövde ekseni [−1, 1]
        // İtki süresi (s, komutun verildiği andan): gaz ve öteleme bu süre sonunda fizik adımının içinde kesilir (adımın kesirli
        // kısmı dahil), kare hızından bağımsız. −1: sınır yok. Her karede kalan süreyle yeniden verilir.
        double burnTime = -1.0;
        float rotate[3] = { 0, 0, 0 };         // elle dönme (tork) komutu, gövde ekseni [−1, 1]
        // Yön komutu (güdüm, betik, yapay zekâ): itki ekseni (gövde +Y) bu yöne çevrilir; sahne ekseninde birim vektör.
        // Verildiği karede pilot yardımcısı "komut yönü" kipine geçer.
        bool hasDirection = false;
        float direction[3] = { 0, 1, 0 };

        // Ayrık istekler (verildiği adımda bir kez uygulanır)
        int attitudeMode = -1;                 // Nebula::AttitudeMode; −1: değiştirme
        int cycleTarget = 0;                   // +1 sonraki, −1 önceki hedef
        bool separateStage = false;            // en alttaki bağlı katı ayır
        bool makePlan = false, clearPlan = false;
        bool startRendezvous = false, stopRendezvous = false;
        int timeWarpStep = 0;                  // +1 hızlandır, −1 yavaşlat
        int fineControl = -1;                  // elle kumanda ölçeği: 1 hassas, 0 kaba, −1 değiştirme
        // Silahlar (Engine/Combat; CombatComponent taşıyan araç). fire sürekli girdidir (basılı tutulduğu sürece ateş: top
        // atış hızıyla, lazer sürekli, önleyici ve ağ her basışta bir kez); diğerleri ayrık istek.
        bool fire = false;
        int selectWeapon = -1;                 // silah yuvası 0…; −1: değiştirme
        int cycleWeapon = 0;                   // +1 sonraki, −1 önceki silah
        int aimAssist = -1;                    // nişan yardımı (yönelimi silahın vuruş noktasına çevir): 1 aç, 0 kapat, 2 değiştir, −1 dokunma
        // Savunma yetenekleri (CombatTypes.h AbilityKind): bit i = AbilityKind(i) istendi (ayrık).
        uint32_t abilities = 0;
        int flightAssist = -1;                 // uçuş yardımı (hedefe / istasyona göre hızı sönümler): 1 aç, 0 kapat, 2 değiştir, −1 dokunma

        // Kabin (Vehicle/CabinWalk): ayaktayken yürüme (sağ, ileri; kabin ekseni, [−1, 1], sürekli), kalk / otur ve ışık kipi (ayrık).
        float cabinMove[2] = { 0, 0 };
        bool cabinUse = false;
        float cabinPad = 0.0f;                 // koltuktaki oyunun çubuğu: + yukarı, [−1, 1], sürekli
        bool cabinButton = false;              // oyunun düğmesi (basılı): başlat, güçlü vuruş
        int cabinLights = -1;                  // 2: sonraki kip, 10 + CabinLightMode: o kip, −1: dokunma

        int rescue = 0;                        // kurtarma manevrası (Orbital/RescuePlanner): 1 yakın geçişle dönüş, 2 doğrudan dönüş, 3 yalnız seçenekleri hesapla; 0: dokunma

        // Bu komut sürekli eksenlerde bir şey istiyor mu (eşik: ölü bölge)?
        bool HasTranslate(float deadzone = 0.05f) const;
        bool HasRotate(float deadzone = 0.05f) const;
        bool HasDiscrete() const;
    };

    // Komutun sürekli kısmı (gaz, öteleme, dönme, yön, itki süresi): ayrık istekler olmadan, bir sonraki komuta dek tutulur.
    inline VehicleCommand HeldCommand(const VehicleCommand& c)
    {
        VehicleCommand r;
        r.throttle = c.throttle;
        r.burnTime = c.burnTime;
        r.hasDirection = c.hasDirection;
        for (int k = 0; k < 3; ++k) { r.translate[k] = c.translate[k]; r.rotate[k] = c.rotate[k]; r.direction[k] = c.direction[k]; }
        return r;
    }

    struct VehicleObservation
    {
        double time = 0.0;                     // fizik saati (s)
        // Durum (sahne eksenleri, çift duyarlık)
        double position[3] = { 0, 0, 0 };      // m
        double velocity[3] = { 0, 0, 0 };      // m/s
        double bodyToWorld[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };   // satır düzeni
        double omega[3] = { 0, 0, 0 };         // gövde açısal hızı (rad/s)
        // İtki ve kütle
        double mass = 0.0, fuel = 0.0, fuelFraction = 0.0;   // kg, kg (bütün katlar), kalan/başlangıç
        double deltaV = 0.0;                   // m/s: kalan Δv (Ciolkovski, ardışık katlar)
        double mainAccel = 0.0;                // m/s²: etkin motorla tam gazda
        double rcsAccel = 0.0;                 // m/s²: öteleme iticileriyle
        float throttle = 0.0f;
        int stagesAttached = 0;
        bool fineControl = false;              // elle kumanda hassas kipte
        bool docked = false;                   // kenetli (VehicleComponent::matedTo)
        // Pilot yardımcısı
        int attitudeMode = 0;                  // Nebula::AttitudeMode
        bool hasTarget = false;
        double targetRelative[3] = { 0, 0, 0 };          // hedef − araç (m)
        double targetRelativeVelocity[3] = { 0, 0, 0 };  // hedefin hızı − aracın hızı (m/s)
        double targetDistance = 0.0, targetClosingSpeed = 0.0;
        bool hasOrbit = false;
        double localUp[3] = { 0, 1, 0 };       // yerel düşey (sahne ekseni): basık cisimde elipsoit normali (jeodezik), yoksa radyal
        double altitude = 0.0, periapsisAltitude = 0.0, apoapsisAltitude = 0.0, eccentricity = 0.0, inclinationDeg = 0.0;
        int planPhase = 0;                     // Nebula::PlanPhase
        double planDv[3] = { 0, 0, 0 };
        int rendezvousPhase = 0;               // Nebula::RendezvousPhase
        double velocityToGain[3] = { 0, 0, 0 };   // otonom yaklaşmanın kazanılacak hızı (sahne ekseni)
        // Merkez cisme göre eylemsiz durum (J2000 ekvatoral; Physics/CelestialFrame) ve eksen dönüşümü
        bool hasInertial = false;
        double inertialPosition[3] = { 0, 0, 0 }, inertialVelocity[3] = { 0, 0, 0 };   // m, m/s
        double sceneFromInertial[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };   // sahne yönü = M · eylemsiz yön (satır düzeni)
        double centerGm = 0.0;                 // m³/s²
        int centerBody = -1;                   // Ephemeris::Body sırası (gök çerçevesi yoksa −1)
        bool centerOblate = false;             // merkezin J2 çekimi etkin (SceneEnvironment::oblateness)
        bool hasRoute = false;                 // rota izleme (Physics/RouteMonitor): hedefli yakın geçiş izleniyor
        bool routePasses = false, routeReturns = false;
        double routeAltitude = 0.0, routeTargetAltitude = 0.0;   // m: öngörülen ve hedeflenen geçiş irtifası
        double julianDate = 0.0;               // gök çerçevesinin anı (TDB ≈ UTC); 0: tarih yok
        static constexpr int BodyCount = 10;   // Ephemeris::Body::Count
        double attractorGm[BodyCount] = {};    // m³/s²: sahnede çeken gök cisimleri (merkez dahil), Ephemeris::Body sırasıyla; 0: çekmiyor
        double centerPole[3] = { 0, 1, 0 };    // merkez cismin kuzey kutbu (sahne ekseni)
        // Hava (Physics/StandardAtmosphere): son fizik adımı
        bool hasAir = false;
        double airAltitude = 0.0, airPressure = 0.0, airDensity = 0.0, mach = 0.0, dynamicPressure = 0.0;   // m, Pa, kg/m³, –, Pa
        double airVelocity[3] = { 0, 0, 0 };   // havaya göre hız (sahne ekseni)
        // Motorlar ve katlar (VehicleDynamics)
        double engineThrust = 0.0;             // N: etkin motorlar, tam gaz, boşlukta
        double engineMassFlow = 0.0;           // kg/s
        double sustainerFuel = 0.0;            // kg: etkin zincirin ana katının (kat yoksa aracın) yakıtı
        bool boosterAttached = false;          // en alttaki bağlı kat itkili yan itici (parallel)
        double boosterFuel = 0.0;              // kg: bağlı yan iticilerin yakıtı
        bool inertStageNext = false;           // en alttaki bağlı kat itkisiz (kaçış kulesi, kaplama)
        double inertStageTime = 0.0;           // s (kalkıştan): o katın atılma anı (StageSpec::jettisonTime; 0: güdüm programı)
        double timeWarp = 1.0;                 // zaman hızlandırma oranı (çalışma zamanı doldurur)
        // Savaş (Engine/Combat; araçta CombatComponent varsa)
        bool hasCombat = false;
        int team = 0;
        double hull = 0.0, hullMax = 0.0;      // J: kalan ve en büyük dayanım enerjisi
        int weapon = -1, weaponCount = 0;      // seçili silah yuvası
        int weaponKind = -1;                   // Nebula::WeaponKind
        int ammo = 0;                          // seçili silahın kalan atımı (lazer: −1 sınırsız, ısıyla sınırlı)
        double weaponReady = 0.0;              // s: seçili silahın yeniden atışa kalan süresi
        double laserTemperature = 0.0, laserTemperatureLimit = 0.0;   // K: lazerin ısı deposu ve sınırı
        bool aimAssist = false;
        bool hasLead = false;
        double leadDirection[3] = { 0, 1, 0 }; // sahne ekseni: seçili silahın hedefi vuracağı nişan yönü (birim)
        double leadTime = 0.0;                 // s: merminin hedefe uçuş süresi
        double shield = 0.0, shieldMax = 0.0;  // J
        double energy = 0.0, energyMax = 0.0;  // EN
        double weaponEnergy = 0.0;             // EN: seçili silahın atış başına enerjisi
        double stunned = 0.0, jammed = 0.0;    // s: etkisi kalan
        double abilityReady[4] = { -1, -1, -1, -1 };   // s: yeteneğin yeniden kullanımına kalan (−1: araçta yok)
        double abilityActive[4] = { 0, 0, 0, 0 };      // s: etkin kalan
        bool hasCabin = false;                 // gezilebilir kabin (CabinComponent)
        int cabinSeat = 0;                     // oturulan koltuk (0 kaptan, −1 ayakta)
        double cabinPosition[2] = { 0, 0 };    // m: ayaktayken zemindeki yer (sağ, ileri)
        // Kabindeki oyun (Gameplay/PaddleGame): alan 0…1 (y aşağı), genişlik PaddleGame::Width.
        bool cabinConsole = false;             // oturulan koltuktan oynanıyor
        int gamePhase = 0, gameLevel = 0;      // Nebula::PaddleGame::Phase, düzey
        int gameScore[2] = { 0, 0 };           // oyuncu, rakip
        float gameBall[2] = { 0, 0 }, gameBallVelocity[2] = { 0, 0 }, gamePaddle[2] = { 0, 0 }, gameSmash = 0.0f;
        int incomingGuided = 0;                // araca güdümlü gelen düşman mermisi
    };
}
