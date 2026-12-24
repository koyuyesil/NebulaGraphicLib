#pragma once

// Enerji efektleri (KURGU silah, kalkan ve patlama görselleri): çalışma durumu, dosyaya yazılmaz. CombatSystem yayar,
// Graphics/Pbr/EnergyEffectRenderer çizer. Fiziği etkilemez.
//  Beam      iki uç arası ışıyan şerit (Gauss kesitli); lazer, railgun izi.
//  Shield    kalkan küresi: Fresnel kenarı (Schlick 1994), altıgen döşeme, vuruş noktasından yayılan halka.
//  Shockwave genişleyen küresel enerji dalgası (EMP, Nova).
//  Fireball  patlama topu: gürültüyle biçimlenen ışıyan / soğuran ortam, ışın yürütmeyle (EnergyEffectRenderer).

#include <algorithm>
#include <cstdint>
#include <vector>

namespace Nebula
{
    enum class EnergyEffectKind : int { Beam = 0, Shield, Shockwave, Fireball };

    struct EnergyEffect
    {
        EnergyEffectKind kind = EnergyEffectKind::Beam;
        double position[3] = { 0, 0, 0 };    // doğumdaki yer (sahne)
        double end[3] = { 0, 0, 0 };         // Beam: diğer uç
        double velocity[3] = { 0, 0, 0 };    // m/s: efekt bu hızla sürüklenir (yörünge hızı)
        float acceleration[3] = { 0, 0, 0 }; // m/s²: doğduğu yerdeki kütleçekimi (yörüngede araçlarla birlikte düşer)
        double birth = 0.0;                  // s
        float life = 1.0f;                   // s
        float radius0 = 1.0f, radius1 = 1.0f;   // m: başlangıç ve bitiş yarıçapı
        float color[3] = { 1, 1, 1 };        // doğrusal, en büyüğü ~1
        float luminance = 1.0e4f;            // cd/m²
        float direction[3] = { 0, 1, 0 };    // Shield: vuruş yönü (birim)
        float seed = 0.0f;
        uint64_t follow = 0;                 // Shield: izlenen varlık (EntityId); aynı varlığın kalkanı yenilenir
    };

    class EnergyEffects
    {
    public:
        size_t capacity = 160;
        void Emit(const EnergyEffect& e)
        {
            if (e.follow != 0)
                for (EnergyEffect& old : m_items)
                    if (old.follow == e.follow && old.kind == e.kind) { old = e; return; }
            if (m_items.size() >= capacity) m_items.erase(m_items.begin());
            m_items.push_back(e);
        }
        void Update(double time)
        {
            m_now = time;
            m_items.erase(std::remove_if(m_items.begin(), m_items.end(),
                [time](const EnergyEffect& e) { return time - e.birth > e.life || time < e.birth - 3.0; }), m_items.end());
        }
        void Clear() { m_items.clear(); }
        double Now() const { return m_now; }
        std::vector<EnergyEffect>& Items() { return m_items; }
        const std::vector<EnergyEffect>& Items() const { return m_items; }

    private:
        std::vector<EnergyEffect> m_items;
        double m_now = 0.0;
    };
}
