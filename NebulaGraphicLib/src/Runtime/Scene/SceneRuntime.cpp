#include "SceneRuntime.h"

#include "../../Engine/Physics/CelestialFrame.h"

#include <algorithm>
#include <cmath>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace NebulaApp
{
    void SceneRuntime::Reset()
    {
        physics.Reset();
        timeWarp.Reset();
        pilot.Reset();
        pilot.vehicle = Nebula::InvalidEntity;
        gameplay.Reset();
        clock = 0.0;
        m_lastCollected = 0;
        m_lastEnded = false;
    }

    void SceneRuntime::Update(Nebula::Scene& scene, const FrameInput& input, float dt, Nebula::ScriptSystem* scripts)
    {
        Nebula::UpdateRotators(scene, dt);
        gameplay.PrePhysics(scene, input.game, dt);
        // Betikler: girdi ve dış kuvvetler sıfırlandıktan sonra, fizikten önce (ekledikleri kuvvet bu adıma girer).
        clock += dt;
        // Gök çerçevesi: gök cisimleri, Güneş, yıldızlar ve çerçevenin dönüşü bu karenin başlangıç anına göre.
        if (scene.environment.celestialFrame)
            Nebula::CelestialFrame::Update(scene, Nebula::CelestialFrame::JulianDate(scene.environment, physics.GetDiagnostics().time));
        // Pilot yardımcısı: tuşlar ve durum betiklerden önce (betik yönelim komutunu bu durumdan hesaplar).
        {
            const double t = physics.GetDiagnostics().time;
            if (pilot.vehicle == Nebula::InvalidEntity) pilot.vehicle = Nebula::GameplaySystem::CameraTarget(scene);
            pilot.HandleInput(scene, input.keys, t);
            pilot.Update(scene, t);
            if (scripts) scripts->SetPilotAssist(&pilot, t);
        }
        if (scripts) scripts->Update(scene, input.keys, clock, dt, &gameplay);
        // Zaman hızlandırma tuşları: ',' ve '.' karakterlerinin bu klavye düzenindeki sanal tuşu (TR-Q dahil).
        {
            int slower = 0xBC, faster = 0xBE;   // VK_OEM_COMMA, VK_OEM_PERIOD (ABD düzeni)
#if defined(_WIN32)
            const SHORT c = VkKeyScanW(L','), p = VkKeyScanW(L'.');
            if (c != -1 && (c & 0xFF00) == 0) slower = c & 0xFF;
            if (p != -1 && (p & 0xFF00) == 0) faster = p & 0xFF;
#endif
            if (input.keys.pressed[slower]) timeWarp.Decrease();
            if (input.keys.pressed[faster]) timeWarp.Increase(scene, physics);
        }
        timeWarp.Advance(scene, physics, dt);
        gameplay.PostPhysics(scene, dt);
        if (scripts) scripts->PostPhysics(scene, physics.Contacts(), gameplay.TriggerEvents(), &gameplay, dt);

        const Nebula::GameplayState& g = gameplay.State();
        if (audio)
        {
            if (g.collected > m_lastCollected) audio->PlayEffect("pickup");
            if (gameplay.Ended() && !m_lastEnded) audio->PlayEffect(g.finished ? "success" : "fail");
        }
        m_lastCollected = g.collected;
        m_lastEnded = gameplay.Ended();
    }

    void SceneRuntime::UpdateDerivedProperties(Nebula::Scene& scene, const Nebula::MeshVolumeQuery& meshVolume)
    {
        Nebula::UpdatePhysicalMaterials(scene, Nebula::PhysicalMaterialDatabase::BuiltIn(), meshVolume);
    }

    void SceneRuntime::FollowCamera(const Nebula::Scene& scene, OrbitCamera& camera, float dt, Nebula::GameplaySystem* gameplay)
    {
        float distance = 0.0f, yaw = 0.0f, pitch = 0.0f;
        if (gameplay && gameplay->TakeCameraView(distance, yaw, pitch))
        {
            if (distance > 0.0f) camera.distance = distance;
            const bool free = gameplay->State().cameraFree;   // oyuncu döndürüyor: yön/eğim onun
            if (!free && !std::isnan(yaw)) camera.yawDeg = yaw;
            if (!free && !std::isnan(pitch)) camera.pitchDeg = std::clamp(pitch, -89.0f, 89.0f);
        }
        const Nebula::Entity* followed = gameplay ? scene.Find(gameplay->State().cameraTarget) : nullptr;
        if (!followed || !followed->active) followed = scene.Find(Nebula::GameplaySystem::CameraTarget(scene));
        if (followed)
        {
            // Hedefe kilitli takip + sönümlenen geçiş farkı: hedef = konum + fark, fark ← fark·e^(−8·dt).
            // Durağan durumda fark 0'dır; hız ne olursa olsun kamera nesneyle birlikte gider.
            if (camera.followId != followed->id)
            {
                camera.followId = followed->id;
                camera.followOffset = ToFloat(camera.target - followed->transform.position);
                if (Length(camera.followOffset) > 1000.0f) camera.followOffset = Vec3{ 0, 0, 0 };   // uzak hedefe atla
            }
            camera.followOffset = camera.followOffset * std::exp(-8.0f * dt);
            camera.target = followed->transform.position + DVec3(camera.followOffset);
        }
        else camera.followId = 0;
    }
}
