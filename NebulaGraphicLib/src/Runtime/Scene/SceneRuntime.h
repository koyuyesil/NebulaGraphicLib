#pragma once

// Oynatılan sahnenin kare güncellemesi: düzenleyicinin Oynat modu ve dışa aktarılan oyun aynı sırayı kullanır.
//
// Sıra (Gregory, Game Engine Architecture 3. bs. §16.6): girdi → oyun mantığı (kuvvetler) → betikler →
// fizik adımları (sabit adım, birikimli zaman) → tetikler ve kurallar → olaylar (OnCollision, OnTriggerEnter).
// Animasyon (döndürücüler) ve izler de burada ilerler; düzenleme hali değişmez.

#include "../../Engine/Audio/GameAudio.h"
#include "../../Engine/Gameplay/GameplaySystem.h"
#include "../../Engine/Physics/PhysicsWorld.h"
#include "../../Engine/Physics/TimeWarp.h"
#include "../../Engine/Vehicle/PilotAssist.h"
#include "../../Engine/Scene/PhysicsMaterialSystem.h"
#include "../../Engine/Scene/Scene.h"
#include "../../Engine/Scripting/ScriptSystem.h"
#include "../Camera/OrbitCamera.h"

namespace NebulaApp
{
    struct FrameInput
    {
        Nebula::GameInput game;              // oyuncu kontrolü (hareket, zıplama)
        Nebula::ScriptInputState keys;       // betiklerin gördüğü klavye (sanal tuş kodları) ve gamepad
    };

    class SceneRuntime
    {
    public:
        // Oynatma başlangıcı: fizik, oyun durumu ve betik saati sıfırlanır.
        void Reset();

        // Bir kare. scripts boş olabilir (betiksiz oyun).
        void Update(Nebula::Scene& scene, const FrameInput& input, float dt, Nebula::ScriptSystem* scripts);

        // Fiziksel malzemeden türetilen özellikler (m = ρV, μ, e): ölçek veya malzeme değişince güncellenir.
        static void UpdateDerivedProperties(Nebula::Scene& scene, const Nebula::MeshVolumeQuery& meshVolume);

        // Kamera takibi: betiğin seçtiği hedef, yoksa oyuncu; hedefe üstel yaklaşma (zaman sabiti 1/8 s, kare hızından bağımsız).
        static void FollowCamera(const Nebula::Scene& scene, OrbitCamera& camera, float dt, Nebula::GameplaySystem* gameplay = nullptr);

        // Oyun olaylarının sesleri (toplama, görev sonu). nullptr: sessiz.
        Nebula::IGameAudio* audio = nullptr;

        Nebula::PhysicsWorld physics;
        Nebula::TimeWarp timeWarp;           // ',' yavaşlatır, '.' hızlandırır (klavye düzenindeki karakterle)
        Nebula::PilotAssist pilot;           // hedef (Tab), otomatik yönelim (T, 1–0), transfer planı (P)
        Nebula::GameplaySystem gameplay;
        double clock = 0.0;                  // betiklerin gördüğü oyun süresi

    private:
        int m_lastCollected = 0;
        bool m_lastEnded = false;
    };
}
