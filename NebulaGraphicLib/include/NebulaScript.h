#pragma once

// =====================================================================================================================
// Nebula betik SDK'sı (C++). Oyun kodu bu başlıkla yazılır; düzenleyici "Derle" ile Visual Studio derleyicisi (MSVC)
// betikleri bir DLL'e çevirir ve oyun oynarken yeniden yükler (sıcak yükleme).
//
// Yöntem: yerel (native) betik bileşeni (Hazel "NativeScriptComponent"; Gregory, "Game Engine Architecture", 3. bs.,
// §16.9 "Scripting"). Motor ile betik DLL'i arasındaki sınır C ABI'li bir fonksiyon tablosudur (NebulaHost): betik
// DLL'i motorun hiçbir sembolüne bağlanmaz, yalnızca bu başlığa bağlıdır. Sınırdan yalnızca düz veri geçer
// (std::string, kap veya istisna geçmez); bu yüzden betik ile motorun C++ çalışma zamanı kitaplıkları farklı olabilir.
//
// Kullanım:
//     #include "NebulaScript.h"
//     using namespace Nebula::Scripting;
//
//     class Zipla : public Script
//     {
//     public:
//         void OnUpdate(float dt) override
//         {
//             if (IsKeyPressed(Key::Space)) AddImpulse({ 0.0f, 5.0f, 0.0f }); // N·s
//         }
//     };
//     NEBULA_SCRIPT(Zipla)
//
// Bir nesneye "Betik" bileşeni eklenip sınıf adı seçilince, Oynat sırasında OnCreate (ilk kare), OnUpdate (her kare,
// fizikten önce) ve OnDestroy (Durdur, nesne silinmesi veya yeniden derleme) çağrılır.
// Birimler SI'dır: m, kg, s, N, N·s. Açılar derecedir.
// =====================================================================================================================

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>

#define NEBULA_SCRIPT_API_VERSION 5u   // 2: gamepad, HUD, ses, ışın, görev sonu, olay geri çağrıları; 3: serbest kamera; 4: geliştirici modu; 5: pilot yardımcısı (hedef, otomatik yönelim, yörünge, plan), çift duyarlık konum

extern "C"
{
    typedef uint32_t NebulaEntity;   // 0 = geçersiz

    struct NebulaVec3
    {
        float x, y, z;
    };

    // ---- Sürüm 5 ----
    struct NebulaDVec3
    {
        double x, y, z;
    };

    // Hedefe göre durum (motor çift duyarlıkla hesaplar; sahne eksenleri). r: hedef − araç, v: hedefin hızı − aracın hızı.
    struct NebulaTargetState
    {
        int valid;
        NebulaEntity target;
        double r[3], v[3];
        double distance, speed, closingSpeed;     // m, m/s; closingSpeed > 0: yaklaşıyor
        double closestTime, closestDistance;       // doğrusal en yakın geçiş (s, m)
    };

    // Merkez cisim (gravityFrame) etrafında yörünge özeti.
    struct NebulaOrbitState
    {
        int valid;
        double altitude, periapsisAltitude, apoapsisAltitude;   // m (ortalama yarıçapın üstünde); kaçışta yeröte HUGE_VAL
        double eccentricity, orbitalSpeed, surfaceSpeed;
        int surfaceFrame;                                         // ileri/geri yönleri yüzeye göre hızdan
        NebulaEntity body;                                        // yörüngesi hesaplanan cisim (etki alanının sahibi)
        double inclinationDeg;                                    // cismin ekvatoruna göre eğim (IAU kutbu)
    };

    // Yakın geçiş öngörüsü: aracın itkisiz yolu (bütün çekici cisimlerle, N-cisim) bir gök cisminin yanından geçiyorsa.
    struct NebulaFlybyState
    {
        int valid;
        NebulaEntity body;                                        // yanından geçilen cisim
        double closestAltitude;                                   // m (cismin ortalama yarıçapının üstünde)
        double timeToClosest;                                     // s; geçiş geride kaldıysa ≤ 0
        int returns;                                              // geçişten sonra merkez cisme dönüyor (yanından geçer ya da yüzeyine iner)
        double returnPeriapsisAltitude;                           // m: dönüş yerberisi (atmosfersiz; negatif: yüzeyin altında, dik giriş)
        double timeToReturn;                                      // s
    };

    // Transfer planı: phase 0 yok, 1 aktarım (Lambert güdümü), 2 yanaşma (göreli hızı sıfırla).
    struct NebulaPlanState
    {
        int phase;
        double timeToArrival;                      // s
        double dv[3], dvMagnitude;                 // şimdi gereken Δv (m/s)
        double arrivalDvMagnitude;                 // varışta hız eşleme Δv'si
    };

    // Otonom yaklaşma (Engine/Vehicle/RendezvousGuidance): phase 0 kapalı, 1 aktarım (CW), 2 kayma eğimi, 3 son yaklaşma,
    // 4 kenetlendi, 5 başarısız. Konum ve hızlar hedefin LVLH çerçevesinde (x radyal +dışa, y V-bar +ileri, z H-bar).
    struct NebulaRendezvousState
    {
        int phase;
        double velocityToGain[3];                  // dünya (sahne) eksenlerinde kazanılacak hız (m/s); öteleme iticileriyle
        double relative[3], relativeVelocity[3];   // takipçinin hedefe göre LVLH konumu (m) ve hızı (m/s)
        double waypoint[3];                        // etkin ara nokta (LVLH)
        double timeToWaypoint, range, rangeRate;   // s, m, m/s (rangeRate < 0: yaklaşıyor)
        char message[96];                          // UTF-8
    };

    // Tünel geçiş puanı (PilotAssist::TunnelScore; eğitim/ödül, arayüzde gösterilmez).
    struct NebulaTunnelScore
    {
        double seconds, insideSeconds, points;   // ölçülen süre, tünel içinde geçen süre, puan (içeride dt·(1 − (d/w)²))
        double rmsRatio;                         // içerideyken √(Σ dt (d/w)² / içeride süre)
        double offset;                           // m: en yakın tünelin eksenine uzaklık
        int inside, tunnel;                      // tunnel: 0 yok, 1 giriş rotası, 2 hedef yörüngesi
    };

    // RCS darbe modülatörü durumu (Engine/Vehicle/Pwpf.h, PWPF; eksen başına). Sıfırla başlatılır, betikte saklanır.
    struct NebulaPwpfState
    {
        double filter[3];
        int output[3];
    };

    // Otomatik yönelim girdisi: gövde → dünya dönüşü (satır düzeni), gövde açısal hızı, asal eylemsizlik, eksen başına en
    // büyük tork, gövdede itki ekseni. Çıkış: eksen başına tork komutu [−1, 1].
    struct NebulaAttitudeInput
    {
        double bodyToWorld[9];
        double omega[3], inertia[3], maxTorque[3], axis[3];
        double maxRate;                            // rad/s
    };

    // Motorun betiğe sunduğu işlevler. context her çağrıda ilk argüman olarak geri verilir.
    struct NebulaHost
    {
        uint32_t apiVersion;
        void* context;

        // Nesneler
        NebulaEntity (*findEntity)(void* context, const char* name);                 // ada göre ilk etkin nesne
        NebulaEntity (*createEntity)(void* context, const char* name, const char* mesh);
        void (*destroyEntity)(void* context, NebulaEntity entity);                   // kare sonunda silinir
        int (*isValid)(void* context, NebulaEntity entity);
        const char* (*getName)(void* context, NebulaEntity entity);                  // bir sonraki çağrıya kadar geçerli
        int (*isActive)(void* context, NebulaEntity entity);
        void (*setActive)(void* context, NebulaEntity entity, int active);

        // Dönüşüm
        NebulaVec3 (*getPosition)(void* context, NebulaEntity entity);               // m
        void (*setPosition)(void* context, NebulaEntity entity, NebulaVec3 value);
        NebulaVec3 (*getRotation)(void* context, NebulaEntity entity);               // derece (Z·Y·X)
        void (*setRotation)(void* context, NebulaEntity entity, NebulaVec3 value);
        NebulaVec3 (*getScale)(void* context, NebulaEntity entity);
        void (*setScale)(void* context, NebulaEntity entity, NebulaVec3 value);

        // Fizik (rijit cisim gerekir; yoksa çağrı etkisizdir)
        int (*hasRigidBody)(void* context, NebulaEntity entity);
        double (*getMass)(void* context, NebulaEntity entity);                       // kg
        NebulaVec3 (*getVelocity)(void* context, NebulaEntity entity);               // m/s
        void (*setVelocity)(void* context, NebulaEntity entity, NebulaVec3 value);
        void (*addForce)(void* context, NebulaEntity entity, NebulaVec3 newtons);   // bu karenin fizik adımlarında sabit
        void (*addImpulse)(void* context, NebulaEntity entity, NebulaVec3 newtonSeconds); // Δv = J / m
        void (*addRigidBody)(void* context, NebulaEntity entity, double mass);       // yoksa ekler (sahne yerçekimiyle)
        void (*addCollider)(void* context, NebulaEntity entity, int shape, float radius); // shape 0: küre, 1: düzlem

        // Görünüm
        void (*setColor)(void* context, NebulaEntity entity, float r, float g, float b);
        void (*setMesh)(void* context, NebulaEntity entity, const char* mesh);

        // Girdi (Windows sanal tuş kodları; bkz. Key)
        int (*isKeyDown)(void* context, int key);
        int (*isKeyPressed)(void* context, int key);                                // bu karede basıldı

        // Zaman, günlük, oyun
        double (*time)(void* context);                                               // Oynat'tan beri geçen süre (s)
        void (*log)(void* context, const char* message);                            // Konsol penceresine yazar
        void (*addScore)(void* context, int points);
        int (*score)(void* context);

        // ---- Sürüm 2 ----
        // Fizik
        void (*setMass)(void* context, NebulaEntity entity, double kilograms);
        NebulaVec3 (*getGravity)(void* context);                                    // m/s² (sahnenin düzgün alanı)
        void (*setGravity)(void* context, NebulaVec3 value);
        // Işın: dir birim vektöre çevrilir; isabet yoksa -1. hit: isabet eden nesne (nullptr olabilir). ignore: atlanacak nesne.
        float (*raycast)(void* context, NebulaVec3 origin, NebulaVec3 dir, float maxDistance, NebulaEntity ignore, NebulaEntity* hit);
        // Gamepad (XInput, ilk denetleyici). Eksen: bkz. Pad; değer [-1, 1] (tetikler [0, 1]), ölü bölge uygulanmış.
        float (*gamepadAxis)(void* context, int axis);
        int (*gamepadDown)(void* context, int button);
        int (*gamepadPressed)(void* context, int button);
        int (*gamepadConnected)(void* context);
        // HUD (her karede yeniden yazılır; aynı etiket güncellenir). bar: [0, 1], < 0 ise çubuk yok.
        void (*hudText)(void* context, const char* label, const char* value);
        void (*hudBar)(void* context, const char* label, float fraction);
        // Görev sonu: success 1 kazanma, 0 kaybetme. İlk çağrı geçerlidir.
        void (*finishLevel)(void* context, int success, const char* message);
        void (*setCameraTarget)(void* context, NebulaEntity entity);
        // Ses (şimdilik General MIDI; instrument 0-127 GM program, note 0-127, velocity 1-127)
        void (*playNote)(void* context, int instrument, int note, int velocity, float seconds);
        void (*startTone)(void* context, int voice, int instrument, int note, int velocity);   // voice 0-3, Stop'a kadar çalar
        void (*stopTone)(void* context, int voice);
        void (*playSound)(void* context, const char* name);   // hazır sesler: click, select, back, pickup, success, fail, alarm, crash
        // Görünüm: yayılan ışık (sRGB renk × şiddet; 1 üstü bloom'a katılır). Kamera: uzaklık (m), yön ve eğim (derece);
        // 0 veya negatif uzaklık, NaN yön/eğim değiştirmez (fareyle verilen değer korunur).
        void (*setEmissive)(void* context, NebulaEntity entity, float r, float g, float b, float strength);
        void (*setCameraView)(void* context, float distance, float yawDeg, float pitchDeg);
        // Serbest kamera: oyuncu fareyle kamerayı döndürünce açılır; açıkken setCameraView yön/eğim istekleri yok sayılır
        // (hedef izlenmeye devam eder). Betik kapatarak takip kamerasına döner.
        int (*getCameraFree)(void* context);
        void (*setCameraFree)(void* context, int free);
        // Geliştirici modu (oyuncu Ayarlar > Geliştirici, düzenleyici Oyun menüsü): betik hile/hata ayıklama
        // kolaylıklarını açabilir (ör. sonsuz yakıt, sınırsız oyun alanı).
        int (*isDeveloperMode)(void* context);

        // ---- Sürüm 5: pilot yardımcısı (Engine/Vehicle/PilotAssist) ve çift duyarlık konum ----
        // Oyuncu tuşları motorda, sabit tuş düzeninde (Engine/Control/KeyLayout; F1 paneli): F / R hedef, G SAS, 1–0 yönelim
        // modları, P plan (End sil). Betik tuş kodu yazmaz.
        void (*setPilotVehicle)(void* context, NebulaEntity entity);   // yardımcının denetlediği araç
        NebulaEntity (*getTarget)(void* context);
        void (*setTarget)(void* context, NebulaEntity entity);
        int (*getAttitudeMode)(void* context);                          // Nebula::AttitudeMode (bkz. AttitudeModeId)
        void (*setAttitudeMode)(void* context, int mode);
        void (*attitudeOverride)(void* context);                        // elle dönme girdisi: yön modundan SAS'a
        // Modun gerektirdiği tork komutu. Mod "elle" ise 0 döner (u değişmez), değilse 1.
        int (*attitudeControl)(void* context, const NebulaAttitudeInput* input, double u[3]);
        int (*targetState)(void* context, NebulaTargetState* out);
        int (*orbitState)(void* context, NebulaOrbitState* out);
        int (*planState)(void* context, NebulaPlanState* out);
        int (*makePlan)(void* context);
        void (*clearPlan)(void* context);
        NebulaDVec3 (*getPositionD)(void* context, NebulaEntity entity);
        void (*setPositionD)(void* context, NebulaEntity entity, NebulaDVec3 value);
        // Otonom yaklaşma (sürüm 5 eki; tablonun sonunda, eski betikler etkilenmez). Oyuncu tuşu: O.
        int (*rendezvousStart)(void* context);
        void (*rendezvousStop)(void* context);
        int (*rendezvousState)(void* context, NebulaRendezvousState* out);   // 0: kapalı
        // Araç içi görünüm (sürüm 5 eki): kamera hedefinin kokpitine geç (CockpitComponent). Oyuncu tuşu: V.
        int (*getCockpitView)(void* context);
        void (*setCockpitView)(void* context, int on);
        // İtici alevleri (sürüm 5 eki; Engine/Vehicle/Thrusters.h): RCS seçimi gövde eksenindeki öteleme ve dönme
        // komutundan (−1…1); grup düzeyi doğrudan (ör. 1: ana motor = gaz). Yalnız görsel.
        void (*selectThrusters)(void* context, NebulaEntity vehicle, NebulaVec3 translate, NebulaVec3 rotate);
        void (*setThrusterGroup)(void* context, NebulaEntity vehicle, int group, float level);
        // Manevra yardımı (sürüm 5 eki): araç sınırları (0: sınırsız), dinamik manevra yardımı (oyuncu tuşu P), tünel puanı.
        void (*setVehicleLimits)(void* context, double rcsAccel, double mainAccel, double deltaV, double maxRate);
        void (*setManeuverAssist)(void* context, int on);
        int (*getManeuverAssist)(void* context);
        void (*tunnelScore)(void* context, NebulaTunnelScore* out);
        // RCS darbe modülasyonu (sürüm 5 eki; PWPF, Wie §7.3): sürekli komut u (−1…1) → itici açık/kapalı (−1, 0, +1).
        void (*pwpfModulate)(void* context, NebulaPwpfState* state, const double u[3], double dt, int out[3]);
        // Yakın geçiş öngörüsü (sürüm 5 eki; Engine/Physics/TrajectoryForecast). 0: araç bir cismin yanından geçmiyor.
        int (*flybyState)(void* context, NebulaFlybyState* out);
    };
}

namespace Nebula::Scripting
{
    // Windows sanal tuş kodları (WinUser.h VK_*). Harfler 'A'..'Z', rakamlar '0'..'9' doğrudan kullanılabilir.
    namespace Key
    {
        constexpr int Space = 0x20, Enter = 0x0D, Escape = 0x1B, Tab = 0x09, Backspace = 0x08;
        constexpr int Left = 0x25, Up = 0x26, Right = 0x27, Down = 0x28;
        constexpr int Shift = 0x10, Control = 0x11, Alt = 0x12;
        constexpr int A = 'A', B = 'B', C = 'C', D = 'D', E = 'E', F = 'F', G = 'G', H = 'H', I = 'I', J = 'J', K = 'K', L = 'L', M = 'M',
            N = 'N', O = 'O', P = 'P', Q = 'Q', R = 'R', S = 'S', T = 'T', U = 'U', V = 'V', W = 'W', X = 'X', Y = 'Y', Z = 'Z';
    }

    // Gamepad (XInput düzeni).
    namespace Pad
    {
        // Eksenler
        constexpr int LeftX = 0, LeftY = 1, RightX = 2, RightY = 3, LeftTrigger = 4, RightTrigger = 5;
        // Düğmeler
        constexpr int A = 0, B = 1, X = 2, Y = 3, LeftShoulder = 4, RightShoulder = 5, Back = 6, Start = 7,
            LeftThumb = 8, RightThumb = 9, DpadUp = 10, DpadDown = 11, DpadLeft = 12, DpadRight = 13;
    }

    // Sık kullanılan General MIDI çalgıları (0 tabanlı program numaraları).
    namespace Instrument
    {
        constexpr int Piano = 0, Celesta = 8, Glockenspiel = 9, Marimba = 12, Organ = 19, Strings = 48, Choir = 52,
            Trumpet = 56, SquareLead = 80, SawLead = 81, WarmPad = 89, Sweep = 95, Crystal = 98, Atmosphere = 99,
            Seashore = 122, Helicopter = 125, Applause = 126, Gunshot = 127;
    }

    struct Vec3
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        Vec3() = default;
        Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
        Vec3(NebulaVec3 v) : x(v.x), y(v.y), z(v.z) {}
        operator NebulaVec3() const { return { x, y, z }; }
        Vec3 operator+(const Vec3& o) const { return { x + o.x, y + o.y, z + o.z }; }
        Vec3 operator-(const Vec3& o) const { return { x - o.x, y - o.y, z - o.z }; }
        Vec3 operator*(float s) const { return { x * s, y * s, z * s }; }
        Vec3 operator/(float s) const { return { x / s, y / s, z / s }; }
        Vec3 operator-() const { return { -x, -y, -z }; }
        Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
        Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
        Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
        float Dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
        Vec3 Cross(const Vec3& o) const { return { y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x }; }
        float Length() const { return std::sqrt(x * x + y * y + z * z); }
        Vec3 Normalized() const { const float l = Length(); return l > 0.0f ? *this / l : Vec3{}; }
    };

    // Bir nesneye kolay erişim (betik başka nesneleri de yönetebilir).
    class EntityRef
    {
    public:
        EntityRef() = default;
        EntityRef(const NebulaHost* host, NebulaEntity id) : m_host(host), m_id(id) {}

        bool Valid() const { return m_host && m_id && m_host->isValid(m_host->context, m_id); }
        explicit operator bool() const { return Valid(); }
        NebulaEntity Id() const { return m_id; }
        const char* Name() const { return m_host->getName(m_host->context, m_id); }
        bool Active() const { return m_host->isActive(m_host->context, m_id) != 0; }
        void SetActive(bool active) const { m_host->setActive(m_host->context, m_id, active ? 1 : 0); }
        void Destroy() const { m_host->destroyEntity(m_host->context, m_id); }
        // Çift duyarlık konum (Ay yörüngesi gibi büyük koordinatlarda float yetmez).
        NebulaDVec3 PositionD() const { return m_host->getPositionD(m_host->context, m_id); }
        void SetPositionD(const NebulaDVec3& p) const { m_host->setPositionD(m_host->context, m_id, p); }

        Vec3 Position() const { return m_host->getPosition(m_host->context, m_id); }
        void SetPosition(const Vec3& p) const { m_host->setPosition(m_host->context, m_id, p); }
        Vec3 Rotation() const { return m_host->getRotation(m_host->context, m_id); }
        void SetRotation(const Vec3& r) const { m_host->setRotation(m_host->context, m_id, r); }
        Vec3 Scale() const { return m_host->getScale(m_host->context, m_id); }
        void SetScale(const Vec3& s) const { m_host->setScale(m_host->context, m_id, s); }

        bool HasRigidBody() const { return m_host->hasRigidBody(m_host->context, m_id) != 0; }
        double Mass() const { return m_host->getMass(m_host->context, m_id); }
        Vec3 Velocity() const { return m_host->getVelocity(m_host->context, m_id); }
        void SetVelocity(const Vec3& v) const { m_host->setVelocity(m_host->context, m_id, v); }
        void AddForce(const Vec3& f) const { m_host->addForce(m_host->context, m_id, f); }
        void AddImpulse(const Vec3& j) const { m_host->addImpulse(m_host->context, m_id, j); }
        void AddRigidBody(double mass) const { m_host->addRigidBody(m_host->context, m_id, mass); }
        // Küre çarpıştırıcı; yerel yarıçap (Ico Sphere mesh'i için 1). Dünya yarıçapı = radius × ölçek.
        void AddSphereCollider(float radius = 1.0f) const { m_host->addCollider(m_host->context, m_id, 0, radius); }

        void SetColor(float r, float g, float b) const { m_host->setColor(m_host->context, m_id, r, g, b); }
        void SetMesh(const char* mesh) const { m_host->setMesh(m_host->context, m_id, mesh); }
        void SetMass(double kilograms) const { m_host->setMass(m_host->context, m_id, kilograms); }
        void SetEmissive(float r, float g, float b, float strength) const { m_host->setEmissive(m_host->context, m_id, r, g, b, strength); }

    private:
        const NebulaHost* m_host = nullptr;
        NebulaEntity m_id = 0;
    };

    // Tüm betiklerin taban sınıfı. Kendi nesnesine kısa yollar (Position, AddForce...) ve motor işlevleri sunar.
    class Script
    {
    public:
        virtual ~Script() = default;
        virtual void OnCreate() {}
        virtual void OnUpdate(float deltaSeconds) { (void)deltaSeconds; }
        virtual void OnDestroy() {}
        // Her karede, fizikten SONRA (nesneyi izleyen parçaları, kamerayı, görsel efektleri güncellemek için).
        virtual void OnLateUpdate(float deltaSeconds) { (void)deltaSeconds; }
        // Bu nesnenin çarpıştırıcısı other'a çarptı (fizikten sonra). impactSpeed: çarpma anındaki bağıl normal hız (m/s).
        virtual void OnCollision(EntityRef other, float impactSpeed) { (void)other; (void)impactSpeed; }
        // Tetik olayı: bu nesne bir tetiğe girdi ya da bu nesnenin tetiğine other girdi.
        virtual void OnTriggerEnter(EntityRef other) { (void)other; }

        // ---- Kendi nesnesi ----
        EntityRef Self() const { return { m_host, m_self }; }
        Vec3 Position() const { return Self().Position(); }
        void SetPosition(const Vec3& p) const { Self().SetPosition(p); }
        Vec3 Rotation() const { return Self().Rotation(); }
        void SetRotation(const Vec3& r) const { Self().SetRotation(r); }
        Vec3 Scale() const { return Self().Scale(); }
        void SetScale(const Vec3& s) const { Self().SetScale(s); }
        Vec3 Velocity() const { return Self().Velocity(); }
        void SetVelocity(const Vec3& v) const { Self().SetVelocity(v); }
        void AddForce(const Vec3& f) const { Self().AddForce(f); }
        void AddImpulse(const Vec3& j) const { Self().AddImpulse(j); }
        double Mass() const { return Self().Mass(); }
        void SetMass(double kilograms) const { Self().SetMass(kilograms); }
        void SetColor(float r, float g, float b) const { Self().SetColor(r, g, b); }

        // ---- Sahne ----
        EntityRef Find(const char* name) const { return { m_host, m_host->findEntity(m_host->context, name) }; }
        EntityRef Create(const char* name, const char* mesh = "Ico Sphere") const
        {
            return { m_host, m_host->createEntity(m_host->context, name, mesh) };
        }

        // ---- Girdi, zaman, günlük, oyun ----
        bool IsKeyDown(int key) const { return m_host->isKeyDown(m_host->context, key) != 0; }
        bool IsKeyPressed(int key) const { return m_host->isKeyPressed(m_host->context, key) != 0; }
        double Time() const { return m_host->time(m_host->context); }
        void AddScore(int points) const { m_host->addScore(m_host->context, points); }
        int Score() const { return m_host->score(m_host->context); }

        // ---- Fizik ve sahne (sürüm 2) ----
        Vec3 Gravity() const { return m_host->getGravity(m_host->context); }
        void SetGravity(const Vec3& g) const { m_host->setGravity(m_host->context, g); }
        // Işın atar; isabet yoksa -1. Kendi nesnesi atlanır.
        float Raycast(const Vec3& origin, const Vec3& direction, float maxDistance, EntityRef* hit = nullptr) const
        {
            NebulaEntity id = 0;
            const float d = m_host->raycast(m_host->context, origin, direction, maxDistance, m_self, &id);
            if (hit) *hit = EntityRef(m_host, id);
            return d;
        }
        void SetCameraTarget(EntityRef target) const { m_host->setCameraTarget(m_host->context, target.Id()); }
        void SetCameraView(float distance, float yawDeg, float pitchDeg) const { m_host->setCameraView(m_host->context, distance, yawDeg, pitchDeg); }
        bool CameraFree() const { return m_host->getCameraFree(m_host->context) != 0; }
        bool DeveloperMode() const { return m_host->isDeveloperMode(m_host->context) != 0; }
        void SetCameraFree(bool free) const { m_host->setCameraFree(m_host->context, free ? 1 : 0); }

        // ---- Pilot yardımcısı (sürüm 5) ----
        void SetPilotVehicle(EntityRef vehicle) const { m_host->setPilotVehicle(m_host->context, vehicle.Id()); }
        EntityRef Target() const { return { m_host, m_host->getTarget(m_host->context) }; }
        void SetTarget(EntityRef target) const { m_host->setTarget(m_host->context, target.Id()); }
        int AttitudeModeId() const { return m_host->getAttitudeMode(m_host->context); }
        void SetAttitudeMode(int mode) const { m_host->setAttitudeMode(m_host->context, mode); }
        void AttitudeOverride() const { m_host->attitudeOverride(m_host->context); }
        bool AttitudeControl(const NebulaAttitudeInput& input, double u[3]) const { return m_host->attitudeControl(m_host->context, &input, u) != 0; }
        NebulaTargetState TargetState() const { NebulaTargetState s{}; m_host->targetState(m_host->context, &s); return s; }
        NebulaOrbitState OrbitState() const { NebulaOrbitState s{}; m_host->orbitState(m_host->context, &s); return s; }
        NebulaFlybyState FlybyState() const { NebulaFlybyState s{}; m_host->flybyState(m_host->context, &s); return s; }
        NebulaPlanState PlanState() const { NebulaPlanState s{}; m_host->planState(m_host->context, &s); return s; }
        bool StartRendezvous() const { return m_host->rendezvousStart(m_host->context) != 0; }
        void StopRendezvous() const { m_host->rendezvousStop(m_host->context); }
        NebulaRendezvousState RendezvousState() const { NebulaRendezvousState s{}; m_host->rendezvousState(m_host->context, &s); return s; }
        bool CockpitView() const { return m_host->getCockpitView(m_host->context) != 0; }
        void SetCockpitView(bool on) const { m_host->setCockpitView(m_host->context, on ? 1 : 0); }
        void SelectThrusters(const Vec3& translate, const Vec3& rotate) const { m_host->selectThrusters(m_host->context, Self().Id(), translate, rotate); }
        void SetThrusterGroup(int group, float level) const { m_host->setThrusterGroup(m_host->context, Self().Id(), group, level); }
        void SetVehicleLimits(double rcsAccel, double mainAccel, double deltaV, double maxRate) const
        {
            m_host->setVehicleLimits(m_host->context, rcsAccel, mainAccel, deltaV, maxRate);
        }
        void SetManeuverAssist(bool on) const { m_host->setManeuverAssist(m_host->context, on ? 1 : 0); }
        bool ManeuverAssist() const { return m_host->getManeuverAssist(m_host->context) != 0; }
        NebulaTunnelScore TunnelScore() const { NebulaTunnelScore s{}; m_host->tunnelScore(m_host->context, &s); return s; }
        void PwpfModulate(NebulaPwpfState& state, const double u[3], double dt, int out[3]) const { m_host->pwpfModulate(m_host->context, &state, u, dt, out); }
        bool MakePlan() const { return m_host->makePlan(m_host->context) != 0; }
        void ClearPlan() const { m_host->clearPlan(m_host->context); }
        NebulaDVec3 PositionD() const { return Self().PositionD(); }
        void SetPositionD(const NebulaDVec3& p) const { Self().SetPositionD(p); }

        // ---- Gamepad ----
        bool GamepadConnected() const { return m_host->gamepadConnected(m_host->context) != 0; }
        float GamepadAxis(int axis) const { return m_host->gamepadAxis(m_host->context, axis); }
        bool IsPadDown(int button) const { return m_host->gamepadDown(m_host->context, button) != 0; }
        bool IsPadPressed(int button) const { return m_host->gamepadPressed(m_host->context, button) != 0; }

        // ---- HUD ve görev ----
        void Hud(const char* label, const char* format, ...) const
        {
            char buffer[256];
            va_list args;
            va_start(args, format);
            std::vsnprintf(buffer, sizeof(buffer), format, args);
            va_end(args);
            m_host->hudText(m_host->context, label, buffer);
        }
        void HudBar(const char* label, float fraction) const { m_host->hudBar(m_host->context, label, fraction); }
        void Win(const char* message = "") const { m_host->finishLevel(m_host->context, 1, message); }
        void Lose(const char* message = "") const { m_host->finishLevel(m_host->context, 0, message); }

        // ---- Ses ----
        void PlayNote(int instrument, int note, int velocity = 100, float seconds = 0.3f) const
        {
            m_host->playNote(m_host->context, instrument, note, velocity, seconds);
        }
        void StartTone(int voice, int instrument, int note, int velocity = 100) const
        {
            m_host->startTone(m_host->context, voice, instrument, note, velocity);
        }
        void StopTone(int voice) const { m_host->stopTone(m_host->context, voice); }
        void PlaySound(const char* name) const { m_host->playSound(m_host->context, name); }
        void Log(const char* format, ...) const
        {
            char buffer[512];
            va_list args;
            va_start(args, format);
            std::vsnprintf(buffer, sizeof(buffer), format, args);
            va_end(args);
            m_host->log(m_host->context, buffer);
        }

        // Motor tarafından OnCreate'ten önce yazılır.
        const NebulaHost* m_host = nullptr;
        NebulaEntity m_self = 0;
    };

    // DLL içindeki sınıf kaydı (her betik dosyası NEBULA_SCRIPT ile ekler).
    struct ScriptClass
    {
        const char* name;
        Script* (*create)();
    };

    struct ScriptRegistry
    {
        static constexpr int Capacity = 256;
        ScriptClass classes[Capacity];
        int count = 0;
        bool Add(const char* name, Script* (*create)())
        {
            if (count < Capacity) classes[count++] = { name, create };
            return true;
        }
        static ScriptRegistry& Get()
        {
            static ScriptRegistry registry;
            return registry;
        }
    };
}

#define NEBULA_SCRIPT_CONCAT_(a, b) a##b
#define NEBULA_SCRIPT_CONCAT(a, b) NEBULA_SCRIPT_CONCAT_(a, b)
// Sınıfı düzenleyiciye tanıtır (dosya kapsamında, sınıf tanımından sonra).
#define NEBULA_SCRIPT(ClassName)                                                                                       \
    static const bool NEBULA_SCRIPT_CONCAT(nebulaScriptRegistered_, ClassName) =                                       \
        ::Nebula::Scripting::ScriptRegistry::Get().Add(#ClassName, []() -> ::Nebula::Scripting::Script* { return new ClassName(); });

// DLL'in dışa aktardığı işlevler: derleyici bunları üretilen tek bir kaynak dosyasında tanımlar
// (NEBULA_SCRIPT_MODULE_IMPLEMENTATION). Motor yalnızca bu adlarla DLL'e erişir.
#if defined(NEBULA_SCRIPT_MODULE_IMPLEMENTATION)
extern "C"
{
    __declspec(dllexport) uint32_t NebulaScript_ApiVersion() { return NEBULA_SCRIPT_API_VERSION; }
    __declspec(dllexport) int NebulaScript_ClassCount() { return ::Nebula::Scripting::ScriptRegistry::Get().count; }
    __declspec(dllexport) const char* NebulaScript_ClassName(int index)
    {
        auto& r = ::Nebula::Scripting::ScriptRegistry::Get();
        return index >= 0 && index < r.count ? r.classes[index].name : nullptr;
    }
    __declspec(dllexport) ::Nebula::Scripting::Script* NebulaScript_Create(int index)
    {
        auto& r = ::Nebula::Scripting::ScriptRegistry::Get();
        return index >= 0 && index < r.count ? r.classes[index].create() : nullptr;
    }
    __declspec(dllexport) void NebulaScript_Destroy(::Nebula::Scripting::Script* script) { delete script; }
}
#endif
