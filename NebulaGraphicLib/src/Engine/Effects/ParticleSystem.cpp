#include "ParticleSystem.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    void ParticleSystem::Emit(const Particle& p)
    {
        if (m_items.size() >= capacity)
        {
            // En eski dumanı at (doğum sırası korunur: vektör doğum sırasındadır).
            m_items.erase(m_items.begin(), m_items.begin() + std::max<size_t>(1, capacity / 64));
        }
        m_items.push_back(p);
    }

    void ParticleSystem::Update(double time)
    {
        m_now = time;
        m_items.erase(std::remove_if(m_items.begin(), m_items.end(),
            [time](const Particle& p) { return time - p.birth > p.life || time < p.birth - 1.0; }), m_items.end());
    }

    void ParticleSystem::PositionAt(const Particle& p, double time, double out[3])
    {
        const double t = std::max(0.0, time - p.birth);
        const double k = p.tau > 0.0f ? p.tau * (1.0 - std::exp(-t / p.tau)) : 0.0;
        for (int i = 0; i < 3; ++i) out[i] = p.position[i] + p.air[i] * t + p.velocity[i] * k + 0.5 * p.accel[i] * t * t;
    }

    double ParticleSystem::RadiusAt(const Particle& p, double time)
    {
        const double t = std::max(0.0, time - p.birth);
        return std::sqrt(double(p.radius) * p.radius + 4.0 * p.diffusion * t);
    }

    double ParticleSystem::OpticalDepthAt(const Particle& p, double time)
    {
        const double r = RadiusAt(p, time);
        return p.opticalDepth * (p.radius * p.radius) / (r * r);
    }

    double ParticleSystem::Random()
    {
        m_state ^= m_state >> 12; m_state ^= m_state << 25; m_state ^= m_state >> 27;
        return double((m_state * 0x2545F4914F6CDD1Dull) >> 11) * (1.0 / 9007199254740992.0);
    }
}
