#include "NebulaScript.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

using namespace Nebula::Scripting;

// =====================================================================================================================
// Ay görevleri: aynı araç (Ay modülü) dört senaryoda. Ortak araç kodu AyAraci'nda; görev kuralları alt sınıflarda.
//   AyModulu      150 m'den pistin üzerine iniş
//   AydanOrion    pistten kalkış, yörüngeye çıkış, Orion'la buluşma (LM kalkış katı)
//   OrionBulusma  100 km yörüngede Orion'un 5 km gerisinden buluşma
//   OriondanAy    Orion'un yanından yörüngeden çıkış ve pistin üzerine iniş (LM, iniş katı dolu)
//   IssdenAya     ISS'nin yanından Ay yörüngesine (Orion + ayrılabilir itki katı; Dünya merkezli sahne)
//   AydanIss      Ay yörüngesinden ISS'ye dönüş ve buluşma (aynı araç)
//
// Öteleme (motorun fizik modu, kesin): Ay'ın kütleçekimi, gelgit ve dönen çerçeve ivmeleri motordadır; betik itki
// kuvvetini verir. Değişken kütle: ṁ = F / (Isp g0), m = m_kuru + m_yakıt; Δv = Isp g0 ln(m0/m1) (Sutton & Biblarz,
// "Rocket Propulsion Elements" §2.3, §4.1).
//
// Yönelim: katı cisim dönme dinamiği, gövde ekseninde Euler denklemleri I ω̇ + ω × (I ω) = τ (Goldstein §5.5) ve birim
// kuaterniyon q̇ = ½ q ⊗ (0, ω), adım başına üstel harita (Baraff, SIGGRAPH 2001 notları). Eylemsizlik dolu silindir
// modeli: Ixx = Izz = m(3r² + h²)/12, Iyy = m r²/2. Otomatik yönelim (SAS, ileri/geri, hedef, manevra…) motorun pilot
// yardımcısındadır (Engine/Vehicle/PilotAssist, Wie §7.3); betik onun tork komutunu uygular. Elle dönme girdisi o eksende
// önceliklidir ve yön modunu SAS'a çevirir.
//
// Gövde eksenleri: +Y burun (ana motorun itki yönü), −Z ön, +X sağ.
// Kontroller:
//   Shift / Ctrl  gaz artır / azalt      Z tam gaz, X motoru kes      Boşluk (basılı) tam itki      G itki katını ayır
//   W S A D       öteleme iticileri (ileri, geri, sol, sağ)      R F  öteleme yukarı / aşağı (burun yönü)
//   ↑ ↓ pitch   ← → roll   Q E yaw         C  takip kamerası aç/kapat
//   Motor (pilot yardımcısı): Tab hedef, T SAS, 1–0 otomatik yönelim, P plan, ',' '.' zaman hızlandırma
//   Gamepad: sağ tetik gaz, A tam itki, sol çubuk öteleme, sağ çubuk pitch/roll, LB/RB yaw, Y SAS
// =====================================================================================================================

namespace
{
    struct Q { double w = 1, x = 0, y = 0, z = 0; };

    Q Mul(const Q& a, const Q& b)
    {
        return { a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w };
    }

    // Gövde → dünya döndürme matrisi (satır ana).
    void ToMatrix(const Q& q, double m[3][3])
    {
        const double w = q.w, x = q.x, y = q.y, z = q.z;
        m[0][0] = 1 - 2 * (y * y + z * z); m[0][1] = 2 * (x * y - w * z);     m[0][2] = 2 * (x * z + w * y);
        m[1][0] = 2 * (x * y + w * z);     m[1][1] = 1 - 2 * (x * x + z * z); m[1][2] = 2 * (y * z - w * x);
        m[2][0] = 2 * (x * z - w * y);     m[2][1] = 2 * (y * z + w * x);     m[2][2] = 1 - 2 * (x * x + y * y);
    }

    Vec3 Rotate(const double m[3][3], double x, double y, double z)
    {
        return { float(m[0][0] * x + m[0][1] * y + m[0][2] * z), float(m[1][0] * x + m[1][1] * y + m[1][2] * z),
            float(m[2][0] * x + m[2][1] * y + m[2][2] * z) };
    }

    // Motorun dönüş kuralı M = Rz(γ) Ry(β) Rx(α) için derece cinsinden (α, β, γ).
    Vec3 EulerZYX(const double m[3][3])
    {
        constexpr double Deg = 180.0 / 3.14159265358979323846;
        const double beta = std::asin(std::fmax(-1.0, std::fmin(1.0, -m[2][0])));
        const double alpha = std::atan2(m[2][1], m[2][2]);
        const double gamma = std::atan2(m[1][0], m[0][0]);
        return { float(alpha * Deg), float(beta * Deg), float(gamma * Deg) };
    }

    float Clamp1(float v) { return v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v); }

    std::string Km(double m)
    {
        char b[40];
        if (std::fabs(m) < 10000.0) std::snprintf(b, sizeof(b), "%.0f m", m);
        else std::snprintf(b, sizeof(b), "%.1f km", m / 1000.0);
        return b;
    }
}

// Aracın sabitleri (senaryoya göre).
struct AracAyarlari
{
    const char* ad;
    float dryMass;          // kg
    float fuelStart;        // kg
    float maxThrust;        // N
    float isp;              // s
    double cylinderRadius;  // m: eylemsizlik modeli
    double cylinderHeight;  // m
    float translateThrust = 1600.0f;               // N: öteleme (iki itici)
    float maxTorque = 2.0f * 445.0f * 1.6f;        // N·m: eksen başına bir RCS çifti (445 N, kol 1,6 m)
    double maxRate = 0.35;                         // rad/s: otomatik yönelimin en büyük dönme hızı
};

// Ayrılabilir alt itki katı (isteğe bağlı): bağlıyken ana motor katın motorudur; yakıtı bitince G ile ayrılır, ana motor
// aracın kendi motoru olur. Kat ayrı bir varlıktır (sahnede); bağlıyken betik onu araca göre konumlar.
struct KatAyarlari
{
    const char* entity;     // sahnedeki varlığın adı
    float dryMass;          // kg
    float fuel;             // kg
    float thrust;           // N
    float isp;              // s
    double offset;          // m: katın merkezi gövde −Y yönünde bu uzaklıkta
    double length;          // m: eylemsizlik modeline eklenen boy
};

class AyAraci : public Script
{
public:
    explicit AyAraci(const AracAyarlari& a, const KatAyarlari* stage = nullptr) : m_a(a), m_fuel(a.fuelStart)
    {
        if (stage) { m_stage = *stage; m_stageFuel = stage->fuel; m_stageAttached = true; }
    }

    void OnCreate() override
    {
        m_moon = Find("Ay");
        m_pad = Find("İniş pisti");
        if (m_stageAttached) m_stageRef = Find(m_stage.entity);
        // Başlangıç yönelimi sahnedeki dönüşten: M = Rz(γ) Ry(β) Rx(α) → q = q_z(γ) q_y(β) q_x(α).
        {
            constexpr double Rad = 3.14159265358979323846 / 360.0;   // yarım açı
            const Vec3 e = Rotation();
            const Q qx{ std::cos(e.x * Rad), std::sin(e.x * Rad), 0, 0 }, qy{ std::cos(e.y * Rad), 0, std::sin(e.y * Rad), 0 },
                qz{ std::cos(e.z * Rad), 0, 0, std::sin(e.z * Rad) };
            m_q = Mul(Mul(qz, qy), qx);
        }
        SetMass(TotalMass());
        SetPilotVehicle(Self());
        SetCameraTarget(Self());
        SetCameraFree(false);
        SetCameraView(18.0f, 0.0f, 4.0f);
        Begin();
    }

    void OnUpdate(float dt) override
    {
        if (dt <= 0.0f) return;
        if (m_done) { m_throttle = 0.0f; m_translate = Vec3{}; m_rcsLoad = 0.0f; UpdateSound(); return; }

        // ---- Girdi ----
        const bool pad = GamepadConnected();
        if (pad && IsPadPressed(Pad::Y)) SetAttitudeMode(AttitudeModeId() == 0 ? 1 : 0);   // SAS (motorda T)
        if (IsKeyPressed(Key::C)) SetCameraFree(!CameraFree());
        if (IsKeyPressed(Key::G)) SeparateStage();
        if (IsKeyDown(Key::Shift)) m_throttleSetting += ThrottleRate * dt;
        if (IsKeyDown(Key::Control)) m_throttleSetting -= ThrottleRate * dt;
        if (IsKeyPressed(Key::Z)) m_throttleSetting = 1.0f;
        if (IsKeyPressed(Key::X)) m_throttleSetting = 0.0f;
        m_throttleSetting = std::fmax(0.0f, std::fmin(1.0f, m_throttleSetting));
        float throttle = m_throttleSetting;
        if (IsKeyDown(Key::Space) || (pad && IsPadDown(Pad::A))) throttle = 1.0f;
        if (pad) throttle = std::fmax(throttle, GamepadAxis(Pad::RightTrigger));

        // Öteleme (gövde ekseni): x sağ, y burun, z geri
        Vec3 translate;
        translate.x = (IsKeyDown(Key::D) ? 1.0f : 0.0f) - (IsKeyDown(Key::A) ? 1.0f : 0.0f);
        translate.y = (IsKeyDown(Key::R) ? 1.0f : 0.0f) - (IsKeyDown(Key::F) ? 1.0f : 0.0f);
        translate.z = (IsKeyDown(Key::S) ? 1.0f : 0.0f) - (IsKeyDown(Key::W) ? 1.0f : 0.0f);
        if (pad) { translate.x += GamepadAxis(Pad::LeftX); translate.z -= GamepadAxis(Pad::LeftY); }
        if (translate.Length() > 1.0f) translate = translate.Normalized();
        // Otonom yaklaşma (motor, O tuşu): kazanılacak hız v_g gövde eksenine çevrilir; elle öteleme girdisi önceliklidir.
        // Komut = m v_g / (τ T_öteleme), τ = 1 s (hız hatasını ~1 s'de kapatan oransal denetim), [−1, 1]'e kırpılır.
        if (translate.Length() < 0.05f && m_fuel > 0.0f)
        {
            const NebulaRendezvousState rv = RendezvousState();
            if (rv.phase >= 1 && rv.phase <= 3)
            {
                double Rb[3][3];
                ToMatrix(m_q, Rb);
                const double* g = rv.velocityToGain;
                const double scale = TotalMass() / (1.0 * m_a.translateThrust);
                // gövde = Rᵀ dünya (R: gövde → dünya)
                const double bx = Rb[0][0] * g[0] + Rb[1][0] * g[1] + Rb[2][0] * g[2];
                const double by = Rb[0][1] * g[0] + Rb[1][1] * g[1] + Rb[2][1] * g[2];
                const double bz = Rb[0][2] * g[0] + Rb[1][2] * g[1] + Rb[2][2] * g[2];
                translate = Vec3{ float(Clamp1(float(bx * scale))), float(Clamp1(float(by * scale))), float(Clamp1(float(bz * scale))) };
            }
        }

        // Elle dönme komutu (gövde ekseni, [-1, 1]): x pitch, y yaw, z roll
        float u[3] = { 0.0f, 0.0f, 0.0f };
        u[0] = (IsKeyDown(Key::Down) ? 1.0f : 0.0f) - (IsKeyDown(Key::Up) ? 1.0f : 0.0f);      // ↑: burun öne (−Z'ye)
        u[1] = (IsKeyDown(Key::Q) ? 1.0f : 0.0f) - (IsKeyDown(Key::E) ? 1.0f : 0.0f);          // Q: sola
        u[2] = (IsKeyDown(Key::Left) ? 1.0f : 0.0f) - (IsKeyDown(Key::Right) ? 1.0f : 0.0f);   // ←: burun sola
        if (pad)
        {
            u[0] -= GamepadAxis(Pad::RightY);
            u[2] -= GamepadAxis(Pad::RightX);
            u[1] += (IsPadDown(Pad::LeftShoulder) ? 1.0f : 0.0f) - (IsPadDown(Pad::RightShoulder) ? 1.0f : 0.0f);
        }
        if (m_fuel <= 0.0f) { throttle = 0.0f; translate = Vec3{}; u[0] = u[1] = u[2] = 0.0f; }

        // ---- Yönelim: elle girdi o eksende öncelikli; diğer eksenler motorun otomatik yönelim komutu ----
        const double mass = TotalMass();
        const double r = m_a.cylinderRadius, hgt = m_a.cylinderHeight + (m_stageAttached ? m_stage.length : 0.0);
        const double inertia[3] = { mass * (3.0 * r * r + hgt * hgt) / 12.0, mass * r * r / 2.0, mass * (3.0 * r * r + hgt * hgt) / 12.0 };
        bool manual = false;
        for (float& k : u) { k = Clamp1(k); if (std::fabs(k) > 0.05f) manual = true; }
        if (manual) AttitudeOverride();
        if (m_fuel > 0.0f)
        {
            double R[3][3];
            ToMatrix(m_q, R);
            NebulaAttitudeInput in{};
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) in.bodyToWorld[i * 3 + j] = R[i][j];
            for (int k = 0; k < 3; ++k) { in.omega[k] = m_omega[k]; in.inertia[k] = inertia[k]; in.maxTorque[k] = m_a.maxTorque; }
            in.axis[1] = 1.0;
            in.maxRate = m_a.maxRate;
            double autoU[3];
            if (AttitudeControl(in, autoU))
            {
                // Otomatik yönelim komutu sürekli (−1…1); RCS iticileri ise açık/kapalı çalışır. Darbe modülatörü (PWPF)
                // komutun zaman ortalamasını darbelerle verir, küçük komutlarda ateşlemez (ölü bölge, sınır döngüsü).
                int pulse[3];
                PwpfModulate(m_pwpf, autoU, dt, pulse);
                for (int k = 0; k < 3; ++k)
                    if (std::fabs(u[k]) < 0.05f) u[k] = float(pulse[k]);
            }
        }
        float rcsLoad = 0.0f;
        for (float k : u) rcsLoad += std::fabs(k);

        const int sub = 4;
        const double h = double(dt) / sub;
        for (int s = 0; s < sub; ++s)
        {
            const double* w = m_omega;
            const double L[3] = { inertia[0] * w[0], inertia[1] * w[1], inertia[2] * w[2] };
            const double gyro[3] = { w[1] * L[2] - w[2] * L[1], w[2] * L[0] - w[0] * L[2], w[0] * L[1] - w[1] * L[0] };
            for (int k = 0; k < 3; ++k) m_omega[k] += h * (u[k] * m_a.maxTorque - gyro[k]) / inertia[k];
            const double wx = m_omega[0], wy = m_omega[1], wz = m_omega[2];
            const double angle = std::sqrt(wx * wx + wy * wy + wz * wz) * h;
            if (angle > 0.0)
            {
                const double sn = std::sin(angle * 0.5) / (angle / h);
                m_q = Mul(m_q, Q{ std::cos(angle * 0.5), wx * sn, wy * sn, wz * sn });
                const double n = std::sqrt(m_q.w * m_q.w + m_q.x * m_q.x + m_q.y * m_q.y + m_q.z * m_q.z);
                m_q = { m_q.w / n, m_q.x / n, m_q.y / n, m_q.z / n };
            }
        }
        double R[3][3];
        ToMatrix(m_q, R);
        SetRotation(EulerZYX(R));

        // ---- İtki ve yakıt (kat bağlıyken ana motor katın motorudur) ----
        PlaceStage(R);
        const float mainThrust = throttle * EngineThrust();
        const float tt = m_a.translateThrust;
        const Vec3 force = Rotate(R, translate.x * tt, mainThrust + translate.y * tt, translate.z * tt);
        AddForce(force);
        const float rcsThrust = translate.Length() * tt + rcsLoad * 2.0f * RcsThruster;
        // Geliştirici modu: sonsuz yakıt (yakıt harcanmaz, kütle sabit kalır).
        if (!DeveloperMode())
        {
            if (m_stageAttached) m_stageFuel -= mainThrust / (m_stage.isp * G0) * dt;
            else m_fuel -= mainThrust / (m_a.isp * G0) * dt;
            m_fuel -= rcsThrust / (RcsIsp * G0) * dt;
        }
        if (m_fuel < 0.0f) m_fuel = 0.0f;
        if (m_stageFuel < 0.0f) m_stageFuel = 0.0f;
        SetMass(TotalMass());
        m_throttle = throttle;
        m_translate = translate;
        m_rcsLoad = rcsLoad;
        // Manevra yardımına aracın sınırları: öteleme ve ana motor ivmesi, kalan Δv (Ciolkovski), en büyük dönme hızı.
        {
            const double total = TotalMass();
            // Ana motor ivmesi: bağlı kat boşsa ayrıldıktan sonraki aracın motoru.
            const double mainAccel = m_stageAttached && m_stageFuel <= 0.0f ? m_a.maxThrust / (m_a.dryMass + m_fuel)
                                                                           : (m_stageAttached ? m_stage.thrust : m_a.maxThrust) / total;
            SetVehicleLimits(m_a.translateThrust / total, mainAccel, DeveloperMode() ? 0.0 : std::max(DeltaVLeft(), 1e-3), m_a.maxRate);
        }
        // Alevler (motor modülü Engine/Vehicle/Thrusters): ana motor gazla (grup 1 aracın, grup 2 katın), RCS öteleme ve
        // dönme komutundan seçilir.
        SetThrusterGroup(1, m_done || m_stageAttached ? 0.0f : throttle);
        SetThrusterGroup(2, m_done || !m_stageAttached || m_stageFuel <= 0.0f ? 0.0f : throttle);
        SelectThrusters(m_done ? Vec3{ 0, 0, 0 } : translate, m_done ? Vec3{ 0, 0, 0 } : Vec3{ u[0], u[1], u[2] });
        m_lastVelocity = Velocity();

        const float fraction = m_fuel / m_a.fuelStart;
        if (fraction < 0.15f && m_fuel > 0.0f && Time() >= m_nextAlarm)
        {
            PlaySound("alarm");
            m_nextAlarm = Time() + 1.5;
        }
        Rules(dt);
        UpdateSound();

        // Takip kamerası: modülün ön yönüne (−Z) göre arkadan bakar (yerel düşeye göre yatay bileşen).
        if (!CameraFree())
        {
            const Vec3 up = LocalUp();
            const Vec3 forward = Rotate(R, 0.0, 0.0, -1.0);
            const Vec3 flat = forward - up * forward.Dot(up);
            if (flat.Length() > 1e-2f && std::fabs(up.y) > 0.99f)
            {
                const float yaw = std::atan2(-flat.x, -flat.z) * 57.2957795f;
                SetCameraView(0.0f, yaw, std::numeric_limits<float>::quiet_NaN());
            }
        }
    }

    void OnLateUpdate(float) override
    {
        double R[3][3];
        ToMatrix(m_q, R);
        // ---- HUD: araç ----
        const NebulaOrbitState orbit = OrbitState();
        const Vec3 up = LocalUp();
        const Vec3 v = Velocity();
        const float hit = orbit.valid && orbit.altitude > 4000.0 ? -1.0f : Raycast(Position(), -up, 5000.0f);
        if (hit >= 0.0f) Hud("İrtifa", "%.1f m", hit - BodyRadius);
        else if (orbit.valid) Hud("İrtifa", "%s", Km(orbit.altitude).c_str());
        else Hud("İrtifa", "-");
        const float vertical = v.Dot(up);
        const Vec3 lateral = v - up * vertical;
        Hud("Dikey hız", "%+.2f m/s", vertical);
        Hud("Yatay hız", "%.2f m/s", lateral.Length());
        Hud("Eğim", "%.1f°", TiltDegrees(R, up));
        Hud("Dönme hızı", "%.1f °/s", float(std::sqrt(m_omega[0] * m_omega[0] + m_omega[1] * m_omega[1] + m_omega[2] * m_omega[2]) * 57.2957795));
        Hud("Gaz", "%.0f %%", m_throttle * 100.0f);
        HudBar("Gaz", m_throttle);
        if (m_stageAttached)
        {
            Hud("İtki katı", "%.0f kg  %s", m_stageFuel, m_stageFuel <= 0.0f ? "(boş: G ile ayır)" : "(G: ayır)");
            HudBar("İtki katı", m_stageFuel / m_stage.fuel);
        }
        Hud("Yakıt", "%.0f kg  (toplam Δv %.0f m/s)", m_fuel, DeltaVLeft());
        HudBar("Yakıt", m_fuel / m_a.fuelStart);
        MissionHud();
        if (DeveloperMode()) Hud("Geliştirici modu", "sonsuz yakıt");
        Hud("Kamera", "%s", CockpitView() ? "kokpit (fare: baş, V: dış görünüm)" : (CameraFree() ? "serbest (C: takip, V: kokpit)" : "takip (fare: serbest, V: kokpit)"));
        Hud("Motor", "Shift/Ctrl gaz  Boşluk tam  Z/X tam/kes");
        Hud("Öteleme", "WASD  R/F yukarı/aşağı  ↑↓ pitch  ←→ roll  Q E yaw");
    }

    void OnDestroy() override { StopTone(0); }

protected:
    // Görev kuralları (her kare, itkiden sonra) ve görev HUD satırları.
    virtual void Begin() {}
    virtual void Rules(float) {}
    virtual void MissionHud() {}

    static constexpr float RcsThruster = 445.0f;      // N: tek tepki denetim iticisi (Apollo LM RCS; yakıt hesabı)
    static constexpr float RcsIsp = 290.0f;           // s
    static constexpr float G0 = 9.80665f;             // m/s²
    static constexpr float ThrottleRate = 0.6f;       // 1/s
    static constexpr float BodyRadius = 1.5f;         // m: çarpıştırıcı küresi
    static constexpr float SafeVertical = 2.0f;       // m/s
    static constexpr float SafeHorizontal = 1.2f;     // m/s
    static constexpr float SafeTilt = 12.0f;          // °
    static constexpr float SafeSpin = 8.0f;           // °/s
    static constexpr float PadRadius = 6.0f;          // m

    // Toplam kütle (bağlı kat dahil) ve kalan Δv: kat (bağlıysa, araç + kat kütlesiyle) + aracın kendi yakıtı (Ciolkovski,
    // ardışık katlar; Sutton & Biblarz §4.7).
    double TotalMass() const { return m_a.dryMass + m_fuel + (m_stageAttached ? m_stage.dryMass + m_stageFuel : 0.0f); }
    double DeltaVLeft() const
    {
        double dv = m_a.isp * G0 * std::log((m_a.dryMass + m_fuel) / m_a.dryMass);
        if (m_stageAttached && m_stageFuel > 0.0f) dv += m_stage.isp * G0 * std::log(TotalMass() / (TotalMass() - m_stageFuel));
        return dv;
    }
    float EngineThrust() const { return m_stageAttached ? (m_stageFuel > 0.0f ? m_stage.thrust : 0.0f) : m_a.maxThrust; }
    bool StageAttached() const { return m_stageAttached; }

    // Katı ayır: kat aracın hızından 0,5 m/s geri itilir (ayırma yayları), kendi kütlesiyle serbest uçar.
    void SeparateStage()
    {
        if (!m_stageAttached) return;
        m_stageAttached = false;
        if (m_stageRef)
        {
            double R[3][3];
            ToMatrix(m_q, R);
            m_stageRef.SetMass(m_stage.dryMass + m_stageFuel);
            m_stageRef.SetVelocity(Velocity() - Rotate(R, 0.0, 0.5, 0.0));
        }
        SetMass(TotalMass());
        PlayNote(Instrument::Seashore, 40, 100, 0.4f);
        Log("İtki katı ayrıldı: ana motor artık aracın kendi motoru.");
    }

    // Bağlı katı araca göre konumla (gövde −Y yönünde, aynı yönelim ve hız).
    void PlaceStage(const double R[3][3])
    {
        if (!m_stageAttached || !m_stageRef) return;
        const NebulaDVec3 p = PositionD();
        const double o = -m_stage.offset;
        m_stageRef.SetPositionD(NebulaDVec3{ p.x + R[0][1] * o, p.y + R[1][1] * o, p.z + R[2][1] * o });
        m_stageRef.SetRotation(EulerZYX(R));
        m_stageRef.SetVelocity(Velocity());
    }

    // Yerel düşey: etki alanındaki cismin (yoksa Ay'ın) merkezinden araca doğru birim vektör (çift duyarlık konumlarla).
    Vec3 LocalUp() const
    {
        const NebulaOrbitState o = OrbitState();
        const EntityRef body = o.valid && o.body ? EntityRef(m_host, o.body) : m_moon;
        if (!body) return { 0.0f, 1.0f, 0.0f };
        const NebulaDVec3 c = body.PositionD(), p = PositionD();
        const double dx = p.x - c.x, dy = p.y - c.y, dz = p.z - c.z;
        const double n = std::sqrt(dx * dx + dy * dy + dz * dz);
        return { float(dx / n), float(dy / n), float(dz / n) };
    }

    static float TiltDegrees(const double R[3][3], const Vec3& up)
    {
        const Vec3 nose = Rotate(R, 0.0, 1.0, 0.0);
        const float c = nose.Dot(up);
        return std::acos(c < -1.0f ? -1.0f : (c > 1.0f ? 1.0f : c)) * 57.2957795f;
    }

    float Spin() const { return float(std::sqrt(m_omega[0] * m_omega[0] + m_omega[1] * m_omega[1] + m_omega[2] * m_omega[2]) * 57.2957795); }

    // Pistin üzerine iniş değerlendirmesi (AyModulu ve OriondanAy).
    void JudgeLanding(EntityRef other, float impactSpeed)
    {
        const std::string name = other.Name();
        const Vec3 up = LocalUp();
        const float vertical = -m_lastVelocity.Dot(up);
        const float horizontal = (m_lastVelocity + up * vertical).Length();
        double R[3][3];
        ToMatrix(m_q, R);
        const float tilt = TiltDegrees(R, up);
        char message[220];
        if (name != "Ay" && name != "İniş pisti")
        {
            std::snprintf(message, sizeof(message), "%s ile çarpıştı (%.1f m/s).", name.c_str(), impactSpeed);
            Crash(message);
            return;
        }
        if (vertical > SafeVertical || horizontal > SafeHorizontal)
        {
            std::snprintf(message, sizeof(message), "Sert iniş: dikey %.1f m/s, yatay %.1f m/s (sınır %.1f / %.1f).", vertical, horizontal,
                SafeVertical, SafeHorizontal);
            Crash(message);
            return;
        }
        if (tilt > SafeTilt || Spin() > SafeSpin)
        {
            std::snprintf(message, sizeof(message), "Modül devrildi: eğim %.0f°, dönme %.0f °/s (sınır %.0f° / %.0f °/s).", tilt, Spin(), SafeTilt, SafeSpin);
            Crash(message);
            return;
        }
        const float distance = PadDistance();
        if (distance > PadRadius)
        {
            std::snprintf(message, sizeof(message), "Güvenli indiniz ama pistin %.0f m dışında.", distance - PadRadius);
            Finish(false, message);
            return;
        }
        AddScore(1000 + static_cast<int>(m_fuel * 10.0f / (m_a.fuelStart / 450.0f)));
        std::snprintf(message, sizeof(message), "Yumuşak iniş! Dikey %.2f m/s, eğim %.1f°, kalan yakıt %.0f kg.", vertical, tilt, m_fuel);
        Finish(true, message);
    }

    // Piste yatay uzaklık (yerel düşeye dik).
    float PadDistance() const
    {
        if (!m_pad) return 0.0f;
        const NebulaDVec3 a = m_pad.PositionD(), p = PositionD();
        const Vec3 up = LocalUp();
        const double d[3] = { a.x - p.x, a.y - p.y, a.z - p.z };
        const double along = d[0] * up.x + d[1] * up.y + d[2] * up.z;
        const double h[3] = { d[0] - up.x * along, d[1] - up.y * along, d[2] - up.z * along };
        return float(std::sqrt(h[0] * h[0] + h[1] * h[1] + h[2] * h[2]));
    }

    // Orion'la buluşma: 50 m içinde, göreli hız 0,5 m/s altında. Göreli değerler çift duyarlık konumlardan (hedef seçiminden
    // bağımsız).
    void JudgeRendezvous()
    {
        if (!m_orion || m_done) return;
        // Hedef seçiliyse motorun göreli durumu (yörüngedeki gök cismi hedefin hızı modelden); değilse varlık konum ve hızı.
        const NebulaTargetState ts = TargetState();
        if (ts.valid && ts.target == m_orion.Id())
        {
            m_orionDistance = ts.distance;
            m_orionSpeed = ts.speed;
        }
        else
        {
            const NebulaDVec3 a = m_orion.PositionD(), p = PositionD();
            const double d[3] = { a.x - p.x, a.y - p.y, a.z - p.z };
            m_orionDistance = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            m_orionSpeed = (m_orion.Velocity() - Velocity()).Length();
        }
        const char* name = m_orion.Name();
        char message[200];
        if (m_orionDistance < 6.0 && m_orionSpeed > 1.0)
        {
            std::snprintf(message, sizeof(message), "%s'a %.1f m/s ile çarptınız.", name, m_orionSpeed);
            Crash(message);
        }
        else if (m_orionDistance < RendezvousDistance && m_orionSpeed < RendezvousSpeed)
        {
            AddScore(1000 + static_cast<int>(m_fuel));
            std::snprintf(message, sizeof(message), "Buluşma tamam: %s'a %.0f m, göreli hız %.2f m/s; kalan yakıt %.0f kg.", name, m_orionDistance,
                m_orionSpeed, m_fuel);
            Finish(true, message);
        }
        else if (m_fuel <= 0.0f && !DeveloperMode())
        {
            std::snprintf(message, sizeof(message), "Yakıt bitti: %s'a ulaşılamadı.", name);
            Finish(false, message);
        }
    }

    void RendezvousHud()
    {
        if (!m_orion) return;
        Hud(m_orion.Name(), "%s, göreli hız %.2f m/s  (hedef: %.0f m, %.1f m/s)", Km(m_orionDistance).c_str(), m_orionSpeed, RendezvousDistance, RendezvousSpeed);
    }

    void Crash(const char* message)
    {
        PlaySound("crash");
        Finish(false, message);
    }

    void Finish(bool success, const char* message)
    {
        m_done = true;
        m_throttle = 0.0f;
        StopTone(0);
        if (success) Win(message);
        else Lose(message);
    }

    static constexpr double RendezvousDistance = 50.0;   // m
    static constexpr double RendezvousSpeed = 0.5;       // m/s

    AracAyarlari m_a;
    EntityRef m_moon, m_pad, m_orion;
    float m_fuel;
    KatAyarlari m_stage{};
    float m_stageFuel = 0.0f;
    bool m_stageAttached = false;
    EntityRef m_stageRef;
    bool m_done = false;
    Vec3 m_lastVelocity;
    double m_orionDistance = 0.0, m_orionSpeed = 0.0;

private:
    void UpdateSound()
    {
        const int level = m_throttle > 0.02f ? 1 + static_cast<int>(m_throttle * 2.99f) : 0;
        if (level != m_toneLevel)
        {
            if (level == 0) StopTone(0);
            else StartTone(0, Instrument::Seashore, 36, 50 + level * 25);
            m_toneLevel = level;
        }
        if ((m_translate.Length() > 0.1f || m_rcsLoad > 0.3f) && Time() >= m_nextRcs)
        {
            PlayNote(Instrument::Seashore, 76, 45, 0.1f);
            m_nextRcs = Time() + 0.2;
        }
    }

    float m_throttle = 0.0f, m_throttleSetting = 0.0f;
    Vec3 m_translate;
    float m_rcsLoad = 0.0f;
    Q m_q;                                 // gövde → dünya
    double m_omega[3] = { 0.0, 0.0, 0.0 }; // rad/s, gövde ekseninde
    NebulaPwpfState m_pwpf{};              // RCS darbe modülatörü (otomatik yönelim)
    int m_toneLevel = -1;
    double m_nextAlarm = 0.0, m_nextRcs = 0.0;
};

// ---- Araç sabitleri ----
// Ay modülü (bu oyunun iniş aracı): kuru 2150 kg, 450 kg yakıt, 9 kN; dolu kütlede itki/ağırlık ≈ 2,1. Isp 311 s (Apollo
// iniş motoru).
static const AracAyarlari InisAraci = { "Ay modülü", 2150.0f, 450.0f, 9000.0f, 311.0f, 1.5, 3.0 };
// Apollo LM kalkış katı (NASA Apollo 11 basın dosyası, 1969): kuru ~2150 kg, yakıt 2353 kg, APS itkisi 15,57 kN, Isp 311 s
// → Δv ≈ 2,2 km/s (yörüngeye çıkış ~1,9 km/s + buluşma).
static const AracAyarlari KalkisKati = { "LM kalkış katı", 2150.0f, 2353.0f, 15570.0f, 311.0f, 2.1, 2.8 };
// Apollo LM (iniş katı dolu): toplam ~15 100 kg, iniş yakıtı 8200 kg, DPS itkisi 45,04 kN, Isp 311 s → Δv ≈ 2,5 km/s
// (yörüngeden çıkış ~25 m/s + güçlü iniş ~2 km/s).
static const AracAyarlari TamLM = { "Apollo LM", 6900.0f, 8200.0f, 45040.0f, 311.0f, 2.1, 5.5 };

// ---- 1. Ay'a iniş ----
class AyModulu : public AyAraci
{
public:
    AyModulu() : AyAraci(InisAraci) {}
    void Begin() override
    {
        Log("Ay'a iniş: Shift/Ctrl gaz, Boşluk tam itki, WASD öteleme, ok tuşları pitch/roll, Q E yaw, T SAS, 2 geri (retro) yönelim.");
    }
    void Rules(float) override
    {
        const Vec3 p = Position();
        if (!DeveloperMode() && (p.y > 1500.0f || std::sqrt(p.x * p.x + p.z * p.z) > 2000.0f)) Finish(false, "Görev alanından çıkıldı.");
    }
    void MissionHud() override { Hud("Piste uzaklık", "%.1f m", PadDistance()); }
    void OnCollision(EntityRef other, float impactSpeed) override { if (!m_done) JudgeLanding(other, impactSpeed); }
};
NEBULA_SCRIPT(AyModulu)

// ---- 2. Ay'dan kalkış ve Orion'la buluşma ----
class AydanOrion : public AyAraci
{
public:
    AydanOrion() : AyAraci(KalkisKati) {}
    void Begin() override
    {
        m_orion = Find("Orion");
        SetTarget(m_orion);
        Log("Ay'dan Orion'a: dik kalk, burnu yörünge yönüne (kuzey, −Z) eğerek ~1,6 km/s yatay hıza ulaş; yeriberi 15 km'yi "
            "geçince P ile Orion'a aktarım planı kur, 0 ile manevra yönüne dön ve Δv'yi yak. Yakında 9 (göreli hızı sıfırla).");
    }
    void Rules(float) override
    {
        if (Time() > 2.0) m_launched = true;
        JudgeRendezvous();
    }
    void MissionHud() override { RendezvousHud(); }
    void OnCollision(EntityRef other, float impactSpeed) override
    {
        // Pistte dururken temas olayları olur; kalkıştan sonra hızlı çarpma kazadır.
        if (m_done || !m_launched || impactSpeed < 3.0f) return;
        char message[160];
        std::snprintf(message, sizeof(message), "%s ile çarpıştı (%.1f m/s).", other.Name(), impactSpeed);
        Crash(message);
    }

private:
    bool m_launched = false;
};
NEBULA_SCRIPT(AydanOrion)

// ---- 3. Yörüngede Orion'la buluşma ----
class OrionBulusma : public AyAraci
{
public:
    OrionBulusma() : AyAraci(KalkisKati) {}
    void Begin() override
    {
        m_orion = Find("Orion");
        SetTarget(m_orion);
        Log("Orion'la buluşma: Orion 5 km ileride. P ile aktarım planı kur, 0 manevra yönü, Δv'yi yak; ',' '.' ile zamanı "
            "hızlandır. Yakında 9 ile göreli hızı sıfırla, 7 ile hedefe dön, W/S ile yaklaş.");
    }
    void Rules(float) override { JudgeRendezvous(); }
    void MissionHud() override { RendezvousHud(); }
    void OnCollision(EntityRef other, float impactSpeed) override
    {
        if (m_done) return;
        char message[160];
        std::snprintf(message, sizeof(message), "%s ile çarpıştı (%.1f m/s).", other.Name(), impactSpeed);
        Crash(message);
    }
};
NEBULA_SCRIPT(OrionBulusma)

// ---- 4. Orion'dan Ay'a iniş ----
class OriondanAy : public AyAraci
{
public:
    OriondanAy() : AyAraci(TamLM) {}
    void Begin() override
    {
        SetTarget(m_pad);
        Log("Orion'dan Ay'a: pist 150° ileride. 2 (geri) yönelimiyle ~20 m/s yakarak yeriberiyi pistin önünde 15 km'ye indir; "
            "yaklaşınca geri yönelimle yavaşla, pistin üzerine 2 m/s'den yavaş in.");
    }
    void MissionHud() override
    {
        Hud("Piste uzaklık", "%s", Km(PadDistance()).c_str());
    }
    void OnCollision(EntityRef other, float impactSpeed) override { if (!m_done) JudgeLanding(other, impactSpeed); }
};
NEBULA_SCRIPT(OriondanAy)

// ---- 5–6. ISS ↔ Ay: Orion + ICPS benzeri, büyütülmüş itki katı (Dünya merkezli sahne, yamalı konik planlar motorda) ----
// Orion (NASA Orion Reference Guide): toplam 26,5 t, ESM yakıtı 8,6 t, OMS-E 26,7 kN, Isp 316 s; öteleme 4 × 490 N (ESM
// yardımcı iticileri). İtki katı (oyun varsayımı; ICPS'ten büyütülmüş, NASA SLS Reference Guide): kuru 5,5 t, 55 t yakıt,
// iki RL10B-2 (2 × 110 kN), Isp 465 s, boy 19 m. Δv: kat ≈ 4,56 km/s (Orion bağlı) + ESM ≈ 1,22 km/s. Gerçek ICPS
// sonlu itki kayıplarıyla Ay'dan ISS'ye dönüşe yetmez (tests/IssMissionTests.cpp). Dönme: eksen başına 4 kN·m, en çok 0,05 rad/s (oyun varsayımı:
// Orion ve katın tepki denetim sistemleri birlikte). Eylemsizlik modeli dolu silindir (r 2,5 m; Orion 8,7 m + kat 19 m).
static const AracAyarlari OrionArac = { "Orion", 17900.0f, 8600.0f, 26700.0f, 316.0f, 2.5, 8.7, 1960.0f, 4000.0f, 0.05 };
static const KatAyarlari IcpsKati = { "İtki katı", 5500.0f, 55000.0f, 220000.0f, 465.0f, 13.85, 19.0 };

// Dünya atmosferi modellenmez: alçak yörüngede 100 km altına inen araç kaybeder (görev kuralı).
class IssAraci : public AyAraci
{
public:
    IssAraci() : AyAraci(OrionArac, &IcpsKati) {}

protected:
    void Common()
    {
        m_earth = Find("Dünya");
        SetCameraView(60.0f, 0.0f, 8.0f);
    }
    bool Atmosphere()
    {
        const NebulaOrbitState o = OrbitState();
        if (!m_done && o.valid && m_earth && o.body == m_earth.Id() && o.altitude < 100e3)
        {
            Crash("Atmosfere girildi (100 km altı).");
            return true;
        }
        return false;
    }
    void OnCollision(EntityRef other, float impactSpeed) override
    {
        if (m_done || other.Name() == std::string(m_stage.entity)) return;
        char message[160];
        std::snprintf(message, sizeof(message), "%s ile çarpıştı (%.1f m/s).", other.Name(), impactSpeed);
        Crash(message);
    }
    EntityRef m_earth;
};

class IssdenAya : public IssAraci
{
public:
    void Begin() override
    {
        Common();
        SetTarget(m_moon);
        Log("ISS'den Ay'a: hedef Ay. P ile aktarım planı (yardım), 0 ile manevra yönüne dön, Boşluk ile yak; kat boşalınca G ile "
            "ayır. ',' '.' ile zamanı hızlandır. Ay'ın etki alanına girince plan yakalamaya geçer: 30–300 km, e < 0,1 yörünge.");
    }
    void Rules(float) override
    {
        if (Atmosphere()) return;
        const NebulaOrbitState o = OrbitState();
        if (o.valid && m_moon && o.body == m_moon.Id() && o.eccentricity < 0.1 && o.periapsisAltitude > 30e3 && o.apoapsisAltitude < 300e3)
        {
            AddScore(1000 + static_cast<int>(m_fuel / 10.0f));
            char message[200];
            std::snprintf(message, sizeof(message), "Ay yörüngesindesiniz: %s × %s, kalan ESM yakıtı %.0f kg.", Km(o.periapsisAltitude).c_str(),
                Km(o.apoapsisAltitude).c_str(), m_fuel);
            Finish(true, message);
        }
        else if (m_fuel <= 0.0f && !DeveloperMode())
            Finish(false, "Yakıt bitti: Ay yörüngesine girilemedi.");
    }
    void MissionHud() override
    {
        if (!m_moon) return;
        const NebulaDVec3 a = m_moon.PositionD(), p = PositionD();
        const double d = std::sqrt((a.x - p.x) * (a.x - p.x) + (a.y - p.y) * (a.y - p.y) + (a.z - p.z) * (a.z - p.z));
        Hud("Ay", "%s  (hedef: 30–300 km, e < 0,1 yörünge)", Km(d).c_str());
    }
};
NEBULA_SCRIPT(IssdenAya)

class AydanIss : public IssAraci
{
public:
    void Begin() override
    {
        Common();
        m_orion = Find("ISS");
        SetTarget(m_orion);
        Log("Ay'dan ISS'ye: hedef ISS. P ile dönüş planı (kaçış itkisi), 0 ile manevra yönü, Boşluk ile yak; kat boşalınca G ile "
            "ayır. Etki alanından çıkınca plan ISS buluşmasına geçer; yakında 9 ile göreli hızı sıfırla.");
    }
    void Rules(float) override
    {
        if (Atmosphere()) return;
        JudgeRendezvous();
    }
    void MissionHud() override { RendezvousHud(); }
};
NEBULA_SCRIPT(AydanIss)
