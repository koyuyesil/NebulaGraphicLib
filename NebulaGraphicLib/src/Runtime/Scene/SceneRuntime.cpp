#include "SceneRuntime.h"

#include "../../Engine/Physics/CelestialFrame.h"
#include "../../Engine/Vehicle/Thrusters.h"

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
        // V: araç içi görünüm (kamera hedefinin CockpitComponent'i varsa) ↔ takip kamerası.
        if (input.keys.pressed['V']) gameplay.SetCockpitView(!gameplay.State().cockpitView);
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
        // Gök çerçevesi fiziğin vardığı ana: fizik kare başına tam sayıda sabit adım atar (0, 1, 2…), araç bu adımların
        // sonundaki konumda çizilir. Raydaki cisimler (ISS, Ay) karenin başlangıç anında kalırsa araçla aralarındaki
        // uzaklık her kare v·Δt kadar (LEO'da 7,7 km/s × 1/60 s ≈ 130 m) ileri geri oynar. Update aynı an için tekrar
        // çağrılabilir (hızlar efemeristen merkezi farkla), sonraki karenin başındaki çağrı aynı sonucu verir.
        if (scene.environment.celestialFrame)
            Nebula::CelestialFrame::Update(scene, Nebula::CelestialFrame::JulianDate(scene.environment, physics.GetDiagnostics().time));
        gameplay.PostPhysics(scene, dt);
        if (scripts) scripts->PostPhysics(scene, physics.Contacts(), gameplay.TriggerEvents(), &gameplay, dt);
        // İtici alevleri: aracın bu adımdaki son konum ve yönelimine (fizik ve betiklerden sonra).
        Nebula::Thrusters::Update(scene, clock);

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
        const Nebula::Entity* followedForCockpit = gameplay ? scene.Find(gameplay->State().cameraTarget) : nullptr;
        if (!followedForCockpit || !followedForCockpit->active) followedForCockpit = scene.Find(Nebula::GameplaySystem::CameraTarget(scene));
        const bool cockpit = gameplay && gameplay->State().cockpitView && followedForCockpit && followedForCockpit->cockpit;
        if (cockpit)
        {
            // Araç içi görünüm: göz gövdeye bağlı; fare başı çevirir (yawDeg/pitchDeg gövdeye göre). Betiğin takip
            // kamerası istekleri bu kipte uygulanmaz.
            gameplay->TakeCameraView(distance, yaw, pitch);
            if (!camera.firstPerson)
            {
                camera.savedYawDeg = camera.yawDeg; camera.savedPitchDeg = camera.pitchDeg;
                camera.savedFovDeg = camera.fovDeg; camera.savedDistance = camera.distance;
                camera.yawDeg = 0.0f; camera.pitchDeg = 0.0f;
                camera.firstPerson = true;
            }
            const Nebula::Entity& v = *followedForCockpit;
            const Nebula::CockpitComponent& c = *v.cockpit;
            double R[9];
            Nebula::RotationMatrix(v.transform, R);
            auto unit = [](Vec3 a) { const float l = Length(a); return l > 0.0f ? a * (1.0f / l) : Vec3{ 0, 0, -1 }; };
            const Vec3 f = unit(Vec3{ c.forward[0], c.forward[1], c.forward[2] });
            Vec3 u{ c.up[0], c.up[1], c.up[2] };
            u = unit(u - f * Dot(u, f));
            // Baş: önce gövde yukarı ekseni etrafında sapma, sonra yeni sağ eksen etrafında yunuslama (Rodrigues).
            const float ya = camera.yawDeg * OrbitCamera::DegToRad, pa = camera.pitchDeg * OrbitCamera::DegToRad;
            const Vec3 f1 = f * std::cos(ya) + Cross(u, f) * std::sin(ya);
            const Vec3 f2 = f1 * std::cos(pa) + u * std::sin(pa);
            const Vec3 u2 = u * std::cos(pa) - f1 * std::sin(pa);
            auto toWorld = [&](const Vec3& a) {
                return Vec3{ float(R[0] * a.x + R[1] * a.y + R[2] * a.z), float(R[3] * a.x + R[4] * a.y + R[5] * a.z), float(R[6] * a.x + R[7] * a.y + R[8] * a.z) };
            };
            const Vec3 eyeBody{ c.eye[0], c.eye[1], c.eye[2] };
            const Vec3 eyeOffset = toWorld(eyeBody);
            camera.firstForward = unit(toWorld(f2));
            camera.firstUp = unit(toWorld(u2));
            camera.fovDeg = c.fovDeg;
            camera.distance = 10.0f;
            camera.followId = v.id;
            camera.followOffset = Vec3{ 0, 0, 0 };
            camera.target = v.transform.position + DVec3(eyeOffset) + DVec3(camera.firstForward * camera.distance);
            return;
        }
        if (camera.firstPerson)
        {
            camera.firstPerson = false;
            camera.yawDeg = camera.savedYawDeg; camera.pitchDeg = camera.savedPitchDeg;
            camera.fovDeg = camera.savedFovDeg; camera.distance = camera.savedDistance;
        }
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
