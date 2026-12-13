#include "NebulaScript.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

using namespace Nebula::Scripting;

// =====================================================================================================================
// Ay Görevi: iniş modülünü pistin üzerine dik ve yumuşakça indir.
//
// Öteleme (motorun fizik modu, kesin): Ay'ın radyal kütleçekimi (GM☾ = 4,9028·10¹² m³/s²) sahnededir; betik itki
// kuvvetlerini verir. Değişken kütle: ṁ = F / (Isp g0), m = m_kuru + m_yakıt her karede güncellenir; toplam hız
// değişimi Tsiolkovsky denklemine uyar: Δv = Isp g0 ln(m0/m1) (Sutton & Biblarz, "Rocket Propulsion Elements" §2.3, §4.1).
//
// Yönelim (bu betikte): katı cisim dönme dinamiği, gövde ekseninde Euler denklemleri
//   I ω̇ + ω × (I ω) = τ      (Goldstein, "Classical Mechanics" §5.5)
// ve birim kuaterniyonla yönelim q̇ = ½ q ⊗ (0, ω), adım başına üstel harita q ← q ⊗ exp(½ ω h) ile ilerletilir
// (Baraff, "Physically Based Modeling: Rigid Body Simulation", SIGGRAPH 2001 notları). Eylemsizlik momenti dolu
// silindir modeli (r = 1,5 m, h = 3 m): Ixx = Izz = m(3r² + h²)/12, Iyy = m r²/2. Motorun çarpışma çözücüsü küre
// kullandığından yönelim çarpışmayı etkilemez (devrilme benzetilmez; iniş anında eğim ve dönme hızı ölçülür).
//
// Gövde eksenleri: +Y burun (ana motorun itki yönü), −Z ön, +X sağ.
// Kontroller (uzay aracı benzetimlerinde yaygın düzen; burun yukarıyken):
//   Shift / Ctrl  gaz artır / azalt      Z tam gaz, X motoru kes      Boşluk (basılı) tam itki
//   W S A D       öteleme iticileri (ileri, geri, sol, sağ)
//   ↑ ↓           yunuslama (pitch): ↑ burun öne, ↓ burun arkaya
//   ← →           yuvarlanma (roll): burun sola / sağa
//   Q E           sapma (yaw): gövde ekseni etrafında sola / sağa
//   T             SAS (dönme sönümleme) aç/kapat      C  takip kamerası aç/kapat
//   Gamepad: sağ tetik gaz, A tam itki, sol çubuk öteleme, sağ çubuk pitch/roll, LB/RB yaw, Y SAS
// Kural: dikey ≤ 2,0 m/s, yatay ≤ 1,2 m/s, eğim ≤ 12°, dönme ≤ 8 °/s ile pistin 6 m yarıçapı içinde değmek.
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
}

class AyModulu : public Script
{
public:
    void OnCreate() override
    {
        m_pad = Find("İniş pisti");
        m_flame = Find("Ay modülü/alev");
        m_moon = Find("Ay");
        if (m_flame) m_flame.SetActive(false);
        SetMass(DryMass + m_fuel);
        SetCameraTarget(Self());
        SetCameraFree(false);
        SetCameraView(18.0f, 0.0f, 4.0f);
        Log("Ay Görevi: Shift/Ctrl gaz, Boşluk tam itki, WASD öteleme, ok tuşları pitch/roll, Q E yaw, T SAS.");
        Log("Kamera: fareyle sürükleyince serbest kamera; C takip kamerasına döner (ya da serbest kameraya geçer).");
    }

    void OnUpdate(float dt) override
    {
        if (dt <= 0.0f) return;
        if (m_done) { m_throttle = 0.0f; m_translate = Vec3{}; m_rcsLoad = 0.0f; UpdateSound(); return; }

        // ---- Girdi ----
        const bool pad = GamepadConnected();
        if (IsKeyPressed(Key::T) || (pad && IsPadPressed(Pad::Y))) { m_sas = !m_sas; Log(m_sas ? "SAS açık" : "SAS kapalı"); }
        if (IsKeyPressed(Key::C)) SetCameraFree(!CameraFree());
        if (IsKeyDown(Key::Shift)) m_throttleSetting += ThrottleRate * dt;
        if (IsKeyDown(Key::Control)) m_throttleSetting -= ThrottleRate * dt;
        if (IsKeyPressed(Key::Z)) m_throttleSetting = 1.0f;
        if (IsKeyPressed(Key::X)) m_throttleSetting = 0.0f;
        m_throttleSetting = std::fmax(0.0f, std::fmin(1.0f, m_throttleSetting));
        float throttle = m_throttleSetting;
        if (IsKeyDown(Key::Space) || (pad && IsPadDown(Pad::A))) throttle = 1.0f;
        if (pad) throttle = std::fmax(throttle, GamepadAxis(Pad::RightTrigger));

        // Öteleme (gövde ekseni): x sağ, z geri
        Vec3 translate;
        translate.x = (IsKeyDown(Key::D) ? 1.0f : 0.0f) - (IsKeyDown(Key::A) ? 1.0f : 0.0f);
        translate.z = (IsKeyDown(Key::S) ? 1.0f : 0.0f) - (IsKeyDown(Key::W) ? 1.0f : 0.0f);
        if (pad) { translate.x += GamepadAxis(Pad::LeftX); translate.z -= GamepadAxis(Pad::LeftY); }
        if (translate.Length() > 1.0f) translate = translate.Normalized();

        // Dönme komutu (gövde ekseni, [-1, 1]): x pitch, y yaw, z roll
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

        // ---- Yönelim dinamiği ----
        const double mass = DryMass + m_fuel;
        const double inertia[3] = { mass * Kxx, mass * Kyy, mass * Kxx };
        float rcsLoad = 0.0f;
        for (int k = 0; k < 3; ++k)
        {
            u[k] = Clamp1(u[k]);
            // SAS: komut verilmeyen eksende açısal hızı sönümler (orantılı hız geri beslemesi, zaman sabiti SasTime).
            if (m_sas && std::fabs(u[k]) < 0.05f && m_fuel > 0.0f)
                u[k] = Clamp1(float(-m_omega[k] * inertia[k] / (MaxTorque * SasTime)));
            rcsLoad += std::fabs(u[k]);
        }
        const int sub = 4;
        const double h = double(dt) / sub;
        for (int s = 0; s < sub; ++s)
        {
            const double* w = m_omega;
            const double L[3] = { inertia[0] * w[0], inertia[1] * w[1], inertia[2] * w[2] };
            const double gyro[3] = { w[1] * L[2] - w[2] * L[1], w[2] * L[0] - w[0] * L[2], w[0] * L[1] - w[1] * L[0] };
            for (int k = 0; k < 3; ++k) m_omega[k] += h * (u[k] * MaxTorque - gyro[k]) / inertia[k];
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

        // ---- İtki ve yakıt ----
        const float mainThrust = throttle * MaxThrust;
        const Vec3 force = Rotate(R, translate.x * TranslateThrust, mainThrust, translate.z * TranslateThrust);
        AddForce(force);
        const float rcsThrust = translate.Length() * TranslateThrust + rcsLoad * 2.0f * RcsThruster;
        // Geliştirici modu: sonsuz yakıt (yakıt harcanmaz, kütle sabit kalır).
        if (!DeveloperMode()) m_fuel -= (mainThrust / (Isp * G0) + rcsThrust / (RcsIsp * G0)) * dt;
        if (m_fuel < 0.0f) m_fuel = 0.0f;
        SetMass(DryMass + m_fuel);
        m_throttle = throttle;
        m_translate = translate;
        m_rcsLoad = rcsLoad;
        m_lastVelocity = Velocity();

        // ---- Uyarılar ve sınırlar ----
        const float fraction = m_fuel / FuelStart;
        if (fraction < 0.15f && m_fuel > 0.0f && Time() >= m_nextAlarm)
        {
            PlaySound("alarm");
            m_nextAlarm = Time() + 1.5;
        }
        const Vec3 p = Position();
        // Görev alanı sınırı (geliştirici modunda yok).
        if (!DeveloperMode() && (p.y > 1500.0f || std::sqrt(p.x * p.x + p.z * p.z) > 2000.0f)) Finish(false, "Görev alanından çıkıldı.");
        UpdateSound();

        // Takip kamerası: modülün ön yönüne (−Z) göre arkadan bakar; uzaklık tekerlekle değişir. Oyuncu fareyle
        // döndürünce motor serbest kameraya geçer (yön/eğim istekleri yok sayılır); C ile takibe dönülür.
        if (!CameraFree())
        {
            const Vec3 forward = Rotate(R, 0.0, 0.0, -1.0);
            if (forward.x * forward.x + forward.z * forward.z > 1e-4f)
            {
                const float yaw = std::atan2(-forward.x, -forward.z) * 57.2957795f;
                SetCameraView(0.0f, yaw, std::numeric_limits<float>::quiet_NaN());
            }
        }
    }

    void OnLateUpdate(float) override
    {
        // Görsel parçalar gövdeyi izler (fizikten sonra: aynı karedeki konum).
        double R[3][3];
        ToMatrix(m_q, R);
        const Vec3 p = Position();
        if (m_flame)
        {
            const bool on = m_throttle > 0.02f && !m_done;
            m_flame.SetActive(on);
            if (on)
            {
                // Alev boyu itkiyle; hafif titreşim (görsel). Koni tepesi aşağıda: gövde dönüşü × Rx(180°).
                // Koni yüksekliği 2 × ölçek, merkezde: tabanı motor çanının ağzında (gövdede y = −1,22).
                const float flicker = 0.9f + 0.1f * std::sin(static_cast<float>(Time()) * 40.0f);
                const float length = (0.4f + 1.4f * m_throttle) * flicker;
                const double F[3][3] = { { R[0][0], -R[0][1], -R[0][2] }, { R[1][0], -R[1][1], -R[1][2] }, { R[2][0], -R[2][1], -R[2][2] } };
                m_flame.SetRotation(EulerZYX(F));
                m_flame.SetScale({ 0.42f, length, 0.42f });
                m_flame.SetPosition(p + Rotate(R, 0.0, -1.22 - length, 0.0));
                m_flame.SetEmissive(1.0f, 0.55f, 0.15f, 3.0f + 5.0f * m_throttle);
            }
        }

        // ---- HUD ----
        const Vec3 up = LocalUp(p);
        const Vec3 v = Velocity();
        const float hit = Raycast(p, -up, 5000.0f);
        if (hit >= 0.0f) Hud("İrtifa", "%.1f m", hit - BodyRadius);
        else Hud("İrtifa", "-");
        const float vertical = v.Dot(up);
        const Vec3 lateral = v - up * vertical;
        Hud("Dikey hız", "%+.2f m/s%s", vertical, -vertical > SafeVertical ? "  (fazla)" : "");
        Hud("Yatay hız", "%.2f m/s%s", lateral.Length(), lateral.Length() > SafeHorizontal ? "  (fazla)" : "");
        const float tilt = TiltDegrees(R, up);
        Hud("Eğim", "%.1f°%s", tilt, tilt > SafeTilt ? "  (fazla)" : "");
        const Vec3 forward = Rotate(R, 0.0, 0.0, -1.0);
        float heading = std::atan2(forward.x, -forward.z) * 57.2957795f;
        if (heading < 0.0f) heading += 360.0f;
        Hud("Yön", "%.0f°", heading);
        Hud("Dönme hızı", "%.1f °/s", float(std::sqrt(m_omega[0] * m_omega[0] + m_omega[1] * m_omega[1] + m_omega[2] * m_omega[2]) * 57.2957795));
        Hud("Gaz", "%.0f %%", m_throttle * 100.0f);
        HudBar("Gaz", m_throttle);
        Hud("Yakıt", "%.0f kg", m_fuel);
        HudBar("Yakıt", m_fuel / FuelStart);
        if (m_pad)
        {
            const Vec3 d = m_pad.Position() - p;
            const Vec3 h = d - up * d.Dot(up);
            Hud("Piste uzaklık", "%.1f m", h.Length());
        }
        if (DeveloperMode()) Hud("Geliştirici modu", "sonsuz yakıt, alan sınırı yok");
        Hud("SAS / kamera", "%s / %s", m_sas ? "açık" : "kapalı", CameraFree() ? "serbest (C: takip)" : "takip (fare: serbest)");
        Hud("Motor", "Shift/Ctrl gaz  Boşluk tam  Z/X tam/kes");
        Hud("Yönelim", "WASD öteleme  ↑↓ pitch  ←→ roll  Q E yaw");
    }

    void OnCollision(EntityRef other, float impactSpeed) override
    {
        if (m_done) return;
        const std::string name = other.Name();
        const Vec3 p = Position();
        const Vec3 up = LocalUp(p);
        const float vertical = -m_lastVelocity.Dot(up);
        const Vec3 lateralV = m_lastVelocity + up * vertical;
        const float horizontal = lateralV.Length();
        double R[3][3];
        ToMatrix(m_q, R);
        const float tilt = TiltDegrees(R, up);
        const float spin = float(std::sqrt(m_omega[0] * m_omega[0] + m_omega[1] * m_omega[1] + m_omega[2] * m_omega[2]) * 57.2957795);
        char message[220];
        if (name != "Ay")
        {
            std::snprintf(message, sizeof(message), "%s ile çarpıştı (%.1f m/s).", name.c_str(), impactSpeed);
            PlaySound("crash");
            Finish(false, message);
            return;
        }
        if (vertical > SafeVertical || horizontal > SafeHorizontal)
        {
            std::snprintf(message, sizeof(message), "Sert iniş: dikey %.1f m/s, yatay %.1f m/s (sınır %.1f / %.1f).", vertical, horizontal,
                SafeVertical, SafeHorizontal);
            PlaySound("crash");
            Finish(false, message);
            return;
        }
        if (tilt > SafeTilt || spin > SafeSpin)
        {
            std::snprintf(message, sizeof(message), "Modül devrildi: eğim %.0f°, dönme %.0f °/s (sınır %.0f° / %.0f °/s).", tilt, spin, SafeTilt, SafeSpin);
            PlaySound("crash");
            Finish(false, message);
            return;
        }
        float distance = 0.0f;
        if (m_pad)
        {
            const Vec3 d = m_pad.Position() - p;
            distance = (d - up * d.Dot(up)).Length();
        }
        if (distance > PadRadius)
        {
            std::snprintf(message, sizeof(message), "Güvenli indiniz ama pistin %.0f m dışında.", distance - PadRadius);
            Finish(false, message);
            return;
        }
        AddScore(1000 + static_cast<int>(m_fuel * 10.0f));
        std::snprintf(message, sizeof(message), "Yumuşak iniş! Dikey %.2f m/s, eğim %.1f°, kalan yakıt %.0f kg.", vertical, tilt, m_fuel);
        Finish(true, message);
    }

    void OnDestroy() override { StopTone(0); }

private:
    static constexpr float DryMass = 2150.0f;         // kg
    static constexpr float FuelStart = 450.0f;        // kg
    static constexpr float MaxThrust = 9000.0f;       // N: dolu kütlede itki/ağırlık = 9000 / (2600 · 1,62) ≈ 2,1
    static constexpr float Isp = 311.0f;              // s (Apollo iniş motoru)
    static constexpr float TranslateThrust = 1600.0f; // N: öteleme (iki itici); 2600 kg'da 0,6 m/s²
    static constexpr float RcsThruster = 445.0f;      // N: tek tepki denetim iticisi (Apollo LM RCS)
    static constexpr float RcsArm = 1.6f;             // m: iticilerin gövde eksenine uzaklığı
    static constexpr float MaxTorque = 2.0f * RcsThruster * RcsArm; // N·m: eksen başına bir itici çifti (kuvvet çifti)
    static constexpr float RcsIsp = 290.0f;           // s
    static constexpr float G0 = 9.80665f;             // m/s²: Isp tanımındaki standart yerçekimi
    static constexpr double Kxx = (3.0 * 1.5 * 1.5 + 3.0 * 3.0) / 12.0; // m²: I/m, dolu silindir (r 1,5 m, h 3 m)
    static constexpr double Kyy = 1.5 * 1.5 / 2.0;
    static constexpr double SasTime = 0.6;            // s: SAS sönümleme zaman sabiti
    static constexpr float ThrottleRate = 0.6f;       // 1/s: Shift/Ctrl ile gaz değişimi
    static constexpr float SafeVertical = 2.0f;       // m/s
    static constexpr float SafeHorizontal = 1.2f;     // m/s
    static constexpr float SafeTilt = 12.0f;          // °
    static constexpr float SafeSpin = 8.0f;           // °/s
    static constexpr float PadRadius = 6.0f;          // m
    static constexpr float BodyRadius = 1.5f;         // m: çarpıştırıcı küresinin dünya yarıçapı

    // Yerel düşey: Ay merkezinden modüle doğru birim vektör.
    Vec3 LocalUp(const Vec3& p) const
    {
        if (!m_moon) return { 0.0f, 1.0f, 0.0f };
        const Vec3 c = m_moon.Position();
        // Ay merkezi uzakta (1737 km): fark double ile alınır.
        const double dx = double(p.x) - c.x, dy = double(p.y) - c.y, dz = double(p.z) - c.z;
        const double n = std::sqrt(dx * dx + dy * dy + dz * dz);
        return { float(dx / n), float(dy / n), float(dz / n) };
    }

    static float TiltDegrees(const double R[3][3], const Vec3& up)
    {
        const Vec3 nose = Rotate(R, 0.0, 1.0, 0.0);
        const float c = nose.Dot(up);
        return std::acos(c < -1.0f ? -1.0f : (c > 1.0f ? 1.0f : c)) * 57.2957795f;
    }

    void Finish(bool success, const char* message)
    {
        m_done = true;
        m_throttle = 0.0f;
        StopTone(0);
        if (success) Win(message);
        else Lose(message);
    }

    void UpdateSound()
    {
        // Motor uğultusu: itki kademesi değişince ton yeniden başlar (MIDI'de şiddet nota başında verilir).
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

    EntityRef m_pad, m_flame, m_moon;
    float m_fuel = FuelStart;
    float m_throttle = 0.0f, m_throttleSetting = 0.0f;
    Vec3 m_translate;
    float m_rcsLoad = 0.0f;
    Vec3 m_lastVelocity;
    Q m_q;                              // gövde → dünya
    double m_omega[3] = { 0.0, 0.0, 0.0 }; // rad/s, gövde ekseninde
    bool m_sas = true;
    bool m_done = false;
    int m_toneLevel = -1;
    double m_nextAlarm = 0.0, m_nextRcs = 0.0;
};
NEBULA_SCRIPT(AyModulu)
