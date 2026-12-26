#include "PaddleGame.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    float PaddleGame::Random()
    {
        uint64_t z = (m_seed += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        z ^= z >> 31;
        return static_cast<float>(z >> 40) / 16777216.0f;   // 24 bit
    }

    float PaddleGame::Intercept(float x) const
    {
        const float dx = x - ball[0];
        if (velocity[0] == 0.0f || dx * velocity[0] <= 0.0f) return ball[1];
        // Duvarlar arasında yansıyan doğru = katlanmamış doğrunun üçgen dalgası.
        const float span = 1.0f - 2.0f * BallRadius;
        const float free = ball[1] - BallRadius + velocity[1] * (dx / velocity[0]);
        const float m = free - 2.0f * span * std::floor(free / (2.0f * span));
        return BallRadius + (m <= span ? m : 2.0f * span - m);
    }

    void PaddleGame::Serve(int toward)
    {
        const float angle = (Random() - 0.5f) * 1.0f;   // ±0,5 rad
        const float speed = StartSpeed + 0.07f * static_cast<float>(std::min(level, 8) - 1);
        ball[0] = Width * 0.5f;
        ball[1] = 0.3f + 0.4f * Random();
        velocity[0] = (toward == 0 ? -1.0f : 1.0f) * speed * std::cos(angle);
        velocity[1] = speed * std::sin(angle);
        smashing = false;
        rally = 0;
        wait = 0.9f;
        for (float& a : m_aim) a = Random() - 0.5f;
    }

    void PaddleGame::NewMatch()
    {
        score[0] = score[1] = 0;
        smash = 1.0f;
        paddle[0] = paddle[1] = 0.5f;
        paddleSpeed[0] = paddleSpeed[1] = 0.0f;
        Serve(1);
    }

    void PaddleGame::MovePaddle(int side, float wish, float limit)
    {
        // Raket hızı istenen hıza üstel yaklaşır (zaman sabiti 1/25 s).
        const float h = static_cast<float>(Step);
        const float k = 1.0f - std::exp(-25.0f * h);
        paddleSpeed[side] += (std::clamp(wish, -1.0f, 1.0f) * limit - paddleSpeed[side]) * k;
        const float next = paddle[side] + paddleSpeed[side] * h;
        paddle[side] = std::clamp(next, PaddleHalf, 1.0f - PaddleHalf);
        if (paddle[side] != next) paddleSpeed[side] = 0.0f;
    }

    float PaddleGame::RivalWish(int side, float skill) const
    {
        const float x = side == 0 ? PaddleX : Width - PaddleX;
        const bool coming = side == 0 ? velocity[0] < 0.0f : velocity[0] > 0.0f;
        // Hata raketin yarı boyuna göre: düşük beceride zaman zaman ıskalar. Top uzaklaşırken ortaya döner.
        const float target = coming ? Intercept(x) + m_aim[side] * PaddleHalf * (3.6f - 2.0f * skill) : 0.5f;
        return (target - paddle[side]) * 14.0f;
    }

    bool PaddleGame::Bounce(int side, float x0, float y0)
    {
        const float plane = side == 0 ? PaddleX + BallRadius : Width - PaddleX - BallRadius;
        const bool crossed = side == 0 ? (x0 >= plane && ball[0] < plane) : (x0 <= plane && ball[0] > plane);
        if (!crossed) return false;
        const float t = (plane - x0) / (ball[0] - x0);
        const float y = y0 + (ball[1] - y0) * t;
        const float offset = (y - paddle[side]) / (PaddleHalf + BallRadius);
        if (std::fabs(offset) > 1.0f) return false;
        const float now = std::sqrt(velocity[0] * velocity[0] + velocity[1] * velocity[1]);
        float speed = std::min(MaxSpeed, (smashing ? now / SmashFactor : now) * 1.045f);
        smashing = false;
        events |= EventHit;
        if (side == 0 && phase == Phase::Play && m_button && smash >= 1.0f)
        {
            speed *= SmashFactor;
            smash = 0.0f;
            smashing = true;
            events |= EventSmash;
        }
        const float angle = offset * 0.8727f;   // 50°
        velocity[0] = (side == 0 ? 1.0f : -1.0f) * speed * std::cos(angle);
        velocity[1] = speed * std::sin(angle);
        ball[0] = plane;
        ball[1] = std::clamp(y, BallRadius, 1.0f - BallRadius);
        ++rally;
        if (phase == Phase::Play) bestRally = std::max(bestRally, rally);
        m_aim[1 - side] = Random() - 0.5f;
        return true;
    }

    void PaddleGame::Tick(const Input& in, bool pressed)
    {
        const float h = static_cast<float>(Step);
        clock += Step;
        const bool demo = phase == Phase::Demo;
        if (phase == Phase::Ready || phase == Phase::Won || phase == Phase::Lost)
        {
            if (!pressed) return;
            if (phase == Phase::Won) ++level;
            else level = 1;
            if (phase == Phase::Ready) bestRally = 0;
            NewMatch();
            phase = Phase::Serve;
            return;
        }
        if (phase == Phase::Paused) return;

        const float skill = demo ? 0.8f : std::min(1.0f, 0.12f * static_cast<float>(level));
        const float rivalSpeed = 0.62f + 0.75f * skill;
        MovePaddle(0, demo ? RivalWish(0, skill) : -in.move, demo ? rivalSpeed : PlayerSpeed);
        MovePaddle(1, RivalWish(1, skill), rivalSpeed);
        smash = std::min(1.0f, smash + h / SmashRecharge);
        if (wait > 0.0f)
        {
            wait -= h;
            if (wait <= 0.0f && phase == Phase::Serve) phase = Phase::Play;
            return;
        }
        const float x0 = ball[0], y0 = ball[1];
        for (int k = 0; k < 2; ++k) ball[k] += velocity[k] * h;
        if (ball[1] < BallRadius) { ball[1] = 2.0f * BallRadius - ball[1]; velocity[1] = std::fabs(velocity[1]); events |= EventBounce; }
        else if (ball[1] > 1.0f - BallRadius) { ball[1] = 2.0f * (1.0f - BallRadius) - ball[1]; velocity[1] = -std::fabs(velocity[1]); events |= EventBounce; }
        if (Bounce(velocity[0] < 0.0f ? 0 : 1, x0, y0)) return;

        const int scorer = ball[0] < -BallRadius ? 1 : ball[0] > Width + BallRadius ? 0 : -1;
        if (scorer < 0) return;
        if (demo) { score[0] = score[1] = 0; Serve(1 - scorer); return; }
        ++score[scorer];
        events |= scorer == 0 ? EventPoint : EventLoss;
        Serve(1 - scorer);   // servis sayıyı yiyene gider
        phase = Phase::Serve;
        if (score[scorer] >= WinScore)
        {
            phase = scorer == 0 ? Phase::Won : Phase::Lost;
            events |= scorer == 0 ? EventWin : EventGameOver;
        }
    }

    void PaddleGame::Update(const Input& in, double dt)
    {
        events = 0;
        if (velocity[0] == 0.0f) Serve(1);   // ilk kare
        if (in.present && !m_wasPresent) phase = phase == Phase::Paused ? m_resume : Phase::Ready;
        if (!in.present && m_wasPresent)
        {
            // Kalkınca süren maç duraklar; kalkan dönünce kaldığı yerden sürer. Maç yoksa gösteri.
            if (phase == Phase::Serve || phase == Phase::Play) { m_resume = Phase::Serve; phase = Phase::Paused; wait = std::max(wait, 0.9f); }
            else { phase = Phase::Demo; score[0] = score[1] = 0; Serve(1); }
        }
        // Oturulan karedeki basılı düğme başlatma sayılmaz.
        bool pressed = in.present && m_wasPresent && in.button && !m_button;
        m_wasPresent = in.present;
        m_button = in.present && in.button;
        m_rest += std::clamp(dt, 0.0, 0.25);
        while (m_rest >= Step)
        {
            m_rest -= Step;
            Tick(in, pressed);
            pressed = false;
        }
        if (pressed) m_button = false;   // adım atılmadı: basış sonraki karede sayılır
    }
}
