// Örnek betikler. Düzenleyicide: Kod penceresi → Derle (Ctrl+B). Bir nesneye "Betik" bileşeni ekleyip sınıf adını
// seçin; Oynat'a basınca çalışır. Oynarken yeniden derlerseniz betikler yeni kodla yeniden başlar (sıcak yükleme).
#include "NebulaScript.h"

using namespace Nebula::Scripting;

// Nesneyi başlangıç konumu etrafında düşeyde sinüs biçiminde salındırır (animasyon: konumu doğrudan yazar).
// y(t) = y0 + A sin(2π f t)
class Salinim : public Script
{
public:
    float amplitude = 0.6f;   // m
    float frequency = 0.4f;   // Hz

    void OnCreate() override { m_start = Position(); }

    void OnUpdate(float dt) override
    {
        m_t += dt;
        const float y = m_start.y + amplitude * std::sin(2.0f * 3.14159265f * frequency * m_t);
        SetPosition({ m_start.x, y, m_start.z });
    }

private:
    Vec3 m_start;
    float m_t = 0.0f;
};
NEBULA_SCRIPT(Salinim)

// "Oyuncu" adlı nesneye doğru yatay kuvvet uygular (rijit cisim gerekir). Kuvvet fiziğe verilir: F = m a.
class Takipci : public Script
{
public:
    float force = 6.0f;       // N

    void OnUpdate(float) override
    {
        const EntityRef target = Find("Oyuncu");
        if (!target) return;
        Vec3 d = target.Position() - Position();
        d.y = 0.0f;
        if (d.Length() < 0.05f) return;
        AddForce(d.Normalized() * force);
    }
};
NEBULA_SCRIPT(Takipci)

// Rengi zamanla döndürür (HSV renk çemberi, doygunluk ve parlaklık 1).
class RenkDongusu : public Script
{
public:
    float speed = 0.2f;       // tur/s

    void OnUpdate(float dt) override
    {
        m_hue = std::fmod(m_hue + speed * dt, 1.0f);
        const float h = m_hue * 6.0f;
        const float x = 1.0f - std::fabs(std::fmod(h, 2.0f) - 1.0f);
        float r = 0, g = 0, b = 0;
        if (h < 1) { r = 1; g = x; } else if (h < 2) { r = x; g = 1; } else if (h < 3) { g = 1; b = x; }
        else if (h < 4) { g = x; b = 1; } else if (h < 5) { r = x; b = 1; } else { r = 1; b = x; }
        SetColor(r, g, b);
    }

private:
    float m_hue = 0.0f;
};
NEBULA_SCRIPT(RenkDongusu)

// Belirli aralıkla yukarı doğru top fırlatır; en fazla 'limit' top tutar, fazlasını siler.
// Top: 0,2 kg, küre çarpıştırıcı; ilk hız rastgele yatay sapmalı. Dürtü: J = m Δv.
class Fiskiye : public Script
{
public:
    float interval = 0.5f;    // s
    float speed = 6.0f;       // m/s
    int limit = 20;

    void OnUpdate(float dt) override
    {
        m_timer += dt;
        if (m_timer < interval) return;
        m_timer = 0.0f;
        const Vec3 p = Position();
        EntityRef ball = Create("Fıskiye topu", "Ico Sphere");
        ball.SetPosition({ p.x, p.y + 0.6f, p.z });
        ball.SetScale({ 0.15f, 0.15f, 0.15f });
        ball.AddRigidBody(0.2);
        ball.AddSphereCollider(1.0f);
        ball.SetColor(0.3f, 0.8f, 1.0f);
        const float angle = Random() * 6.2831853f;
        const Vec3 v{ 1.2f * std::cos(angle), speed, 1.2f * std::sin(angle) };
        ball.AddImpulse(v * 0.2f);
        m_balls[m_count % kMax] = ball;
        ++m_count;
        if (m_count > limit && limit < kMax)
        {
            EntityRef oldest = m_balls[(m_count - limit - 1) % kMax];
            if (oldest) oldest.Destroy();
        }
    }

private:
    float Random() { m_seed = m_seed * 1664525u + 1013904223u; return static_cast<float>(m_seed >> 8) / 16777216.0f; }
    static constexpr int kMax = 256;
    EntityRef m_balls[kMax];
    int m_count = 0;
    float m_timer = 0.0f;
    unsigned m_seed = 12345u;
};
NEBULA_SCRIPT(Fiskiye)

// Toplanınca puan veren dönen nesne: "Oyuncu" 0,6 m'ye yaklaşınca puan ekler ve kendini gizler.
class PuanKristali : public Script
{
public:
    int points = 5;

    void OnUpdate(float dt) override
    {
        Vec3 r = Rotation();
        r.y += 90.0f * dt;
        SetRotation(r);
        const EntityRef player = Find("Oyuncu");
        if (player && (player.Position() - Position()).Length() < 0.6f)
        {
            AddScore(points);
            Log("Kristal toplandı: +%d puan (toplam %d)", points, Score());
            Self().SetActive(false);
        }
    }
};
NEBULA_SCRIPT(PuanKristali)
