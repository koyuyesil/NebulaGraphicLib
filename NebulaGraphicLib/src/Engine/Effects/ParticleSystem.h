#pragma once

// Parçacık sistemi (Reeves 1983, "Particle Systems — A Technique for Modeling a Class of Fuzzy Objects"): duman, buhar
// ve motor parlaması. Parçacık durumsuzdur (Latta 2004, "Building a Million Particle System"): doğduğu andaki değerler
// saklanır, her andaki konum ve boy kapalı biçimden hesaplanır (çizimde GPU köşe shader'ı, sıralamada CPU aynı formülü
// kullanır). CPU yalnız doğurur ve süresi dolanı atar.
//
// Hareket: duman, havaya göre ilk hızını üstel olarak yitirir (Stokes sürüklemesi, gevşeme süresi τ) ve havayla taşınır:
//   x(t) = x₀ + v_hava t + v₀ τ (1 − e^{−t/τ}) + ½ a t²  (a: doğduğu yerdeki kütleçekimi ivmesi; yörüngede araçlarla birlikte düşer).
// Yayılma: türbülanslı yayınım (Fick; Pasquill–Gifford dağılım modelinin temeli, σ² = σ₀² + 2Kt), yarıçap r = √(r₀² + 4Kt).
// Görünürlük: duman kütlesi korunur, merkezden geçen optik kalınlık τ = τ₀ (r₀/r)² (Beer–Lambert, alan büyüdükçe seyrelir).
// YAKLAŞIK YÖNTEM: τ, K ve parlama sönümü sabit katsayılardır (ExhaustEffects.cpp); türbülans ve yanma çözülmez.

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Nebula
{
    enum class ParticleKind : int { Smoke = 0, Glow = 1 };

    struct Particle
    {
        double position[3] = { 0, 0, 0 };   // doğduğu yer (sahne, m)
        float velocity[3] = { 0, 0, 0 };    // havaya göre ilk hız (m/s)
        float air[3] = { 0, 0, 0 };         // havanın sahnedeki hızı (m/s)
        float accel[3] = { 0, 0, 0 };       // m/s²: ömür boyunca sabit (çekim); 0: havada taşınan duman
        bool solid = false;                 // kıvılcım: gövdeye çarpınca seker (CombatSystem::SparkContacts)
        double birth = 0.0;                 // s (fizik saati)
        float life = 1.0f;                  // s
        float tau = 0.1f;                   // s: göreli hızın gevşeme süresi
        float radius = 1.0f;                // m: ilk yarıçap
        float diffusion = 1.0f;             // m²/s: türbülanslı yayınım katsayısı K
        float opticalDepth = 1.0f;          // ilk merkez optik kalınlığı (duman)
        float color[3] = { 1, 1, 1 };       // duman: yansıtma (albedo); parlama: ışıklılık (doğrusal, ışınımla aynı ölçek)
        float decay = 1.0f;                 // s: parlamanın üstel sönüm süresi
        ParticleKind kind = ParticleKind::Smoke;
    };

    class ParticleSystem
    {
    public:
        void Emit(const Particle& p);
        // Süresi dolanları atar, saati ilerletir (fizik adımı sonunda).
        void Update(double time);
        void Clear() { m_items.clear(); m_emitters.clear(); }
        const std::vector<Particle>& Items() const { return m_items; }
        std::vector<Particle>& Items() { return m_items; }
        double Now() const { return m_now; }
        size_t capacity = 24000;            // dolunca en eski duman atılır

        static void PositionAt(const Particle& p, double time, double out[3]);
        static double RadiusAt(const Particle& p, double time);
        static double OpticalDepthAt(const Particle& p, double time);

        // Yayıcı durumu (yayıcı anahtarı başına): son doğum noktası ve tohumlu rastgele sayı (belirlenimci).
        struct Emitter
        {
            double last[3] = { 0, 0, 0 }; bool started = false; double carry = 0.0; double ground[3] = { 0, 0, 0 }; bool hasGround = false;
            // Son karedeki jet sütunu (kesilmede havada bırakılır): ağız, eksen (ağızdan durma noktasına), yarıçap r₀ + spread·s.
            struct Jet { bool valid = false; double nozzle[3] = {}, axis[3] = {}, wind[3] = {}; double r0 = 0, spread = 0, flow = 0, tau = 1; } jet;
        };
        Emitter& EmitterFor(uint64_t key) { return m_emitters[key]; }
        // [0, 1) — xorshift64* (Vigna 2016), tek tohum: aynı girdiyle aynı efekt.
        double Random();

    private:
        std::vector<Particle> m_items;
        std::unordered_map<uint64_t, Emitter> m_emitters;
        double m_now = 0.0;
        uint64_t m_state = 0x9E3779B97F4A7C15ull;
    };
}
