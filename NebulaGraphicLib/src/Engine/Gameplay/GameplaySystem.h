#pragma once

#include <limits>

#include <cmath>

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

#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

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
        bool finished = false;      // görev başarıyla bitti (tüm toplanabilirler alındı, kazanma tetiği veya betik)
        bool failed = false;        // görev başarısız bitti (kaybetme tetiği veya betik)
        std::string message;        // bitiş iletisi (tetik veya betik verir)
        int respawns = 0;
        bool grounded = false;      // oyuncu bir yüzeye değiyor
        EntityId player = InvalidEntity;
        EntityId cameraTarget = InvalidEntity; // betiğin seçtiği kamera hedefi (yoksa oyuncu)
        // Betiğin istediği kamera görünümü (bir kez uygulanır).
        bool cameraViewPending = false;
        bool cameraFree = false;               // oyuncu kamerayı fareyle döndürdü: betik yön/eğim isteği uygulanmaz
        bool cockpitView = false;              // kamera hedefin kokpitinde (CockpitComponent; V tuşu ya da betik)
        float cameraDistance = 0.0f, cameraYawDeg = 0.0f, cameraPitchDeg = 0.0f;
    };

    // Tetik olayı: other, trigger kutusuna bu adımda girdi.
    struct TriggerEvent
    {
        EntityId trigger = InvalidEntity;
        EntityId other = InvalidEntity;
    };

    class GameplaySystem
    {
    public:
        // Oynat'a basılınca (veya Durdur'da) çağrılır: puan, süre ve başlangıç konumları sıfırlanır.
        void Reset() { m_state = GameplayState{}; m_spawn.clear(); m_inside.clear(); m_spent.clear(); m_triggerEvents.clear(); }

        // Fizik adımlarından önce: girdiyi kuvvete/dürtüye çevirir.
        void PrePhysics(Scene& scene, const GameInput& input, double dt);
        // Fizik adımlarından sonra: toplanabilirler, düşme sınırı, bitiş koşulu.
        void PostPhysics(Scene& scene, double dt);
        // Duraklatılınca: oyun kodunun yazdığı dış kuvvetler kaldırılır.
        static void ClearForces(Scene& scene);

        const GameplayState& State() const { return m_state; }
        // Kameranın izleyeceği nesne (cameraFollows açık ilk oyuncu); yoksa InvalidEntity.
        static EntityId CameraTarget(const Scene& scene);
        // Sahnede oynanan bir şey var mı: oyuncu, araç, savaş, tetikleyici ya da betik (göstergeler ve girdi yönlendirmesi buna göre yapılır).
        static bool HasGameplay(const Scene& scene);
        // Betiklerin puan eklemesi (NebulaHost::addScore).
        void AddScore(int points) { m_state.score += points; }
        // Görevi bitirir (ilk çağrı geçerlidir; süre durur).
        void FinishLevel(bool success, const std::string& message);
        void SetCameraTarget(EntityId id) { m_state.cameraTarget = id; }
        void SetCameraFree(bool free) { m_state.cameraFree = free; }
        void SetCockpitView(bool on) { m_state.cockpitView = on; }
        // Aynı karedeki istekler birleşir: verilmeyen alan (uzaklık ≤ 0, NaN açı) önceki bekleyen değeri korur.
        void RequestCameraView(float distance, float yawDeg, float pitchDeg)
        {
            if (!m_state.cameraViewPending)
            {
                m_state.cameraDistance = 0.0f;
                m_state.cameraYawDeg = m_state.cameraPitchDeg = std::numeric_limits<float>::quiet_NaN();
            }
            m_state.cameraViewPending = true;
            if (distance > 0.0f) m_state.cameraDistance = distance;
            if (!std::isnan(yawDeg)) m_state.cameraYawDeg = yawDeg;
            if (!std::isnan(pitchDeg)) m_state.cameraPitchDeg = pitchDeg;
        }
        // Bekleyen kamera görünümü isteğini alır (bir kez).
        bool TakeCameraView(float& distance, float& yawDeg, float& pitchDeg)
        {
            if (!m_state.cameraViewPending) return false;
            m_state.cameraViewPending = false;
            distance = m_state.cameraDistance; yawDeg = m_state.cameraYawDeg; pitchDeg = m_state.cameraPitchDeg;
            return true;
        }
        // Bu karenin PostPhysics'inde üretilen tetik girişleri (bir sonraki karede temizlenir).
        const std::vector<TriggerEvent>& TriggerEvents() const { return m_triggerEvents; }
        bool Ended() const { return m_state.finished || m_state.failed; }

        // Zemin sınaması: küre çarpıştırıcılı nesnenin, yerçekimine karşı yönde (yukarı) bakan bir yüzeye
        // tolerance kadar yakın olup olmadığı. Yüzey normali ile yukarı yön arasındaki açı ≤ 60° olmalı.
        static bool IsGrounded(const Scene& scene, const Entity& body, double tolerance = 0.02);

    private:
        void Begin(Scene& scene);

        GameplayState m_state;
        std::unordered_map<EntityId, Geometry::DVec3> m_spawn;
        std::set<std::pair<EntityId, EntityId>> m_inside;   // (tetik, nesne) şu an içeride
        std::set<EntityId> m_spent;                         // "bir kez" tetikleri
        std::vector<TriggerEvent> m_triggerEvents;
        void UpdateTriggers(Scene& scene);
    };
}
