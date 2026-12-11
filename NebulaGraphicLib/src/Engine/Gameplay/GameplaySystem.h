#pragma once

// Oyun mantığı sistemi: PlayerController ve Pickup bileşenlerinin davranışı.
// Yöntem: bileşen + sistem ayrımı (Gregory, "Game Engine Architecture", 3. bs., §16.6 "Updating Game Objects in
// Real Time"): kare başında girdi okunur ve kuvvetlere çevrilir (fizik öncesi), fizik adımları atılır, ardından
// tetikler ve oyun kuralları değerlendirilir (fizik sonrası). Davranış yalnızca Oynat sırasında çalışır.
//
// Fiziğe müdahale yalnızca fiziksel büyüklüklerle yapılır:
//  - Hareket: yatay itme kuvveti F (N); ivmeyi fizik çözücüsü F = m a ile hesaplar.
//  - Zıplama: düşey dürtü J (N·s), Δv = J / m; yalnızca cisim bir yüzeye değerken (zemin sınaması).
//  - Düşme sınırı: oyun kuralıdır (fizik değil); cismi başlangıç konumuna ışınlar ve hızını sıfırlar.
//
// Grafik API'sinden ve arayüzden bağımsızdır; girdiyi uygulama GameInput ile verir (klavye, gamepad, yapay zekâ...).

#include "../Scene/Scene.h"

#include <unordered_map>

namespace Nebula
{
    // Bir karenin oyun girdisi. Hareket dünya yatay düzleminde (x, z), büyüklüğü en fazla 1 olacak şekilde kırpılır.
    struct GameInput
    {
        double moveX = 0.0;
        double moveZ = 0.0;
        bool jumpPressed = false;   // bu karede basıldı (basılı tutmak tekrar zıplatmaz)
    };

    struct GameplayState
    {
        bool started = false;
        int score = 0;
        int collected = 0;
        int totalPickups = 0;
        double time = 0.0;          // oynanan süre (s); tüm toplanabilirler alınınca durur
        bool finished = false;      // tüm toplanabilirler alındı
        int respawns = 0;
        bool grounded = false;      // oyuncu bir yüzeye değiyor
        EntityId player = InvalidEntity;
    };

    class GameplaySystem
    {
    public:
        // Oynat'a basılınca (veya Durdur'da) çağrılır: puan, süre ve başlangıç konumları sıfırlanır.
        void Reset() { m_state = GameplayState{}; m_spawn.clear(); }

        // Fizik adımlarından önce: girdiyi kuvvete/dürtüye çevirir.
        void PrePhysics(Scene& scene, const GameInput& input, double dt);
        // Fizik adımlarından sonra: toplanabilirler, düşme sınırı, bitiş koşulu.
        void PostPhysics(Scene& scene, double dt);
        // Duraklatılınca: oyun kodunun yazdığı dış kuvvetler kaldırılır.
        static void ClearForces(Scene& scene);

        const GameplayState& State() const { return m_state; }
        // Kameranın izleyeceği nesne (cameraFollows açık ilk oyuncu); yoksa InvalidEntity.
        static EntityId CameraTarget(const Scene& scene);
        // Sahnede oyun mantığı bileşeni var mı (girdi yönlendirmesi buna göre yapılır).
        static bool HasGameplay(const Scene& scene);
        // Betiklerin puan eklemesi (NebulaHost::addScore).
        void AddScore(int points) { m_state.score += points; }

        // Zemin sınaması: küre çarpıştırıcılı nesnenin, yerçekimine karşı yönde (yukarı) bakan bir yüzeye
        // tolerance kadar yakın olup olmadığı. Yüzey normali ile yukarı yön arasındaki açı ≤ 60° olmalı.
        static bool IsGrounded(const Scene& scene, const Entity& body, double tolerance = 0.02);

    private:
        void Begin(Scene& scene);

        GameplayState m_state;
        std::unordered_map<EntityId, Geometry::Vec3> m_spawn;
    };
}
