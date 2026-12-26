#pragma once

// Raketli top oyunu (iki raket, bir top): araç içindeki ekranda oynanan küçük oyun. Çizimden ve girdiden bağımsızdır; durumu düz veridir.
//
//  - Belirlenimci: sabit 1/240 s adım, tohumlu rastgelelik (SplitMix64: Steele, Lea & Flood, "Fast Splittable Pseudorandom Number
//    Generators", OOPSLA 2014). Aynı girdi dizisi aynı oyunu verir.
//  - Top: duvardan tam yansır. Rakete süpürülmüş sınama: topun adım içindeki yolunun raket düzlemini kestiği nokta (Ericson 2005,
//    §5.3.1, doğru parçası–düzlem kesişimi); hızlı top raketin içinden geçmez. Çıkış açısı vuruşun raketteki yerine bağlıdır (en çok 50°).
//  - Rakip: topun raket düzlemine varacağı yeri doğrusal yoldan, duvar yansımalarını katlayarak (üçgen dalga) öngörür; her vuruşta
//    düzeye bağlı bir nişan hatası ekler ve raket hızı sınırlıdır. Topu kandırmaz, oyuncuyla aynı kurallara uyar.
//  - Oyuncu yokken iki tarafı da rakip oynar (gösteri). Birim: alan yüksekliği 1, genişliği Width; y aşağı.

#include <cstdint>

namespace Nebula
{
    struct PaddleGame
    {
        static constexpr double Step = 1.0 / 240.0;
        static constexpr float Width = 1.75f, PaddleHalf = 0.115f, PaddleX = 0.055f, BallRadius = 0.021f;
        static constexpr float PlayerSpeed = 1.45f, StartSpeed = 0.85f, MaxSpeed = 2.3f, SmashFactor = 1.6f, SmashRecharge = 5.0f;
        static constexpr int WinScore = 5;

        enum class Phase : int { Demo = 0, Ready, Serve, Play, Paused, Won, Lost };
        enum Event : uint32_t { EventBounce = 1, EventHit = 2, EventSmash = 4, EventPoint = 8, EventLoss = 16, EventWin = 32, EventGameOver = 64 };
        struct Input { bool present = false; float move = 0.0f; bool button = false; };   // move: + yukarı, [−1, 1]; button: basılı

        Phase phase = Phase::Demo;
        float ball[2] = { Width * 0.5f, 0.5f }, velocity[2] = { 0.0f, 0.0f };
        float paddle[2] = { 0.5f, 0.5f };        // 0 oyuncu (sol), 1 rakip
        float paddleSpeed[2] = { 0.0f, 0.0f };
        int score[2] = { 0, 0 };
        int level = 1, rally = 0, bestRally = 0;
        float smash = 1.0f;                      // güçlü vuruş dolumu 0…1
        bool smashing = false;                   // top güçlü vuruşla gidiyor
        float wait = 0.0f;                       // s: servise kalan
        double clock = 0.0;                      // s: oyun saati (çizim için)
        uint32_t events = 0;                     // son Update'te olanlar (Event)

        void Update(const Input& input, double dt);
        // Topun x düzlemine vardığındaki y'si (duvar yansımalarıyla); top o yöne gitmiyorsa topun şimdiki y'si.
        float Intercept(float x) const;

    private:
        void Tick(const Input& input, bool pressed);
        void Serve(int toward);
        void NewMatch();
        void MovePaddle(int side, float wish, float limit);
        float RivalWish(int side, float skill) const;
        bool Bounce(int side, float x0, float y0);
        float Random();                          // [0, 1)
        uint64_t m_seed = 0x4D55484146495AULL;
        double m_rest = 0.0;
        float m_aim[2] = { 0.0f, 0.0f };         // rakibin bu vuruştaki nişan hatası
        bool m_button = false, m_wasPresent = false;
        Phase m_resume = Phase::Serve;
    };
}
