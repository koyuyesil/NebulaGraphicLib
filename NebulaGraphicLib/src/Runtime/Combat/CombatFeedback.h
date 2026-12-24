#pragma once

// Savaşın duyusal geri bildirimi: olaylardan ses, kamera sarsıntısı, ekran parlaması ve denetleyici titreşimi üretir. Fiziği ve
// oyun kurallarını etkilemez; şiddetleri oyuncu ayarıdır (PlayerSettings).
// Sarsıntı: "trauma" modeli (Squirrel Eiserloh, "Math for Game Programmers: Juicing Your Cameras With Math", GDC 2016):
// trauma olayla artar, doğrusal azalır; genlik trauma², yön yumuşak gürültüden. Konum yerine yalnız dönme ve küçük kayma.

#include "../../Engine/Audio/GameAudio.h"
#include "../../Engine/Combat/CombatSystem.h"
#include "../Camera/OrbitCamera.h"
#include "EncounterDirector.h"

namespace NebulaApp
{
    class CombatFeedback
    {
    public:
        // Oyuncu ayarları [0, 1]
        float shakeScale = 1.0f, flashScale = 1.0f, rumbleScale = 1.0f;
        bool cameraEffects = true;           // hızlanmada görüş açısı değişimi ve hız çizgileri

        void Reset();
        // Kare sonu: combat.Events() bu karenin olayları. camera: dinleyicinin yeri ve sağ yönü (pan).
        void Update(const Nebula::Scene& scene, const Nebula::CombatSystem& combat, const EncounterDirector& encounter, Nebula::EntityId player,
            double time, float dt, Nebula::IGameAudio* audio);
        void SetListener(const OrbitCamera& camera);
        // Çizim kamerasına uygular (oyun kamerasının kopyasına).
        void ApplyCamera(OrbitCamera& camera) const;

        float Trauma() const { return m_trauma; }
        float Flash() const { return m_flash * flashScale; }           // [0, 1]
        const float* FlashColor() const { return m_flashColor; }
        float Damage() const { return m_damage; }                      // [0, 1]: hasar kızarması (kenar)
        float RumbleLow() const { return m_rumbleLow * rumbleScale; }
        float RumbleHigh() const { return m_rumbleHigh * rumbleScale; }

    private:
        void Shake(float amount) { m_trauma = m_trauma + amount > 1.0f ? 1.0f : m_trauma + amount; }
        void FlashTo(float amount, float r, float g, float b);
        void Play(Nebula::IGameAudio* audio, const char* cue, const double at[3], float gain, float pitch, double reach) const;

        double m_listener[3] = { 0, 0, 0 }, m_right[3] = { 1, 0, 0 };
        float m_trauma = 0.0f, m_flash = 0.0f, m_damage = 0.0f, m_rumbleLow = 0.0f, m_rumbleHigh = 0.0f, m_clock = 0.0f;
        float m_flashColor[3] = { 1, 1, 1 };
        float m_thrust = 0.0f, m_fov = 0.0f;
        float m_missileWarn = 0.0f, m_hullWarn = 0.0f, m_kineticGap = 0.0f, m_debrisGap = 0.0f, m_sparkGap = 0.0f;
        int m_weapon = -1;
        size_t m_feedCount = 0;
        double m_feedTime = -1.0;
        uint32_t m_radio = 0;
        bool m_empty = false;
    };
}
