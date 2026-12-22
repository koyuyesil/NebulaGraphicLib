#include "SceneRuntime.h"

#include "../../Engine/Control/KeyLayout.h"

#include "../../Engine/Effects/BlinkingLights.h"
#include "../../Engine/Physics/CelestialFrame.h"
#include "../../Engine/Vehicle/Appendages.h"
#include "../../Engine/Vehicle/Thrusters.h"
#include "../../Engine/Vehicle/VehicleController.h"

#include <algorithm>
#include <cmath>
#include <limits>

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
        control.Reset();
        humanInput.Reset();
        ascent.Stop();
        m_ascentStarted = false;
        maneuver.Stop();
        m_maneuverStarted = false;
        entry.Stop();
        m_entryStarted = false;
        chaseVehicle = Nebula::InvalidEntity;
        physics.preStep = nullptr;
        physics.postStep = nullptr;
        combat.Reset();
        encounter.Reset();
        combatAi.clear();
        m_encounterTried = false;
        m_aimAssistWasOn = false;
        clock = 0.0;
        m_lastCollected = 0;
        m_lastEnded = false;
    }

    void SceneRuntime::Update(Nebula::Scene& scene, const FrameInput& input, float dt, Nebula::ScriptSystem* scripts)
    {
        Nebula::UpdateRotators(scene, dt);
        gameplay.PrePhysics(scene, input.game, dt);
        // Betikler: girdi ve dış kuvvetler sıfırlandıktan sonra, fizikten önce (ekledikleri kuvvet bu adıma girer).
        // Betik saati fizikle aynı sınırla ilerler (TimeWarp::Advance takılan kareyi 0,1 s'ye kırpar): görev saati fizik saatinden kaymaz.
        clock += std::clamp(double(dt), 0.0, 0.1);
        // Gök çerçevesi: gök cisimleri, Güneş, yıldızlar ve çerçevenin dönüşü bu karenin başlangıç anına göre.
        if (scene.environment.celestialFrame)
            Nebula::CelestialFrame::Update(scene, Nebula::CelestialFrame::JulianDate(scene.environment, physics.GetDiagnostics().time));
        // Pilot yardımcısı: tuşlar ve durum betiklerden önce (betik yönelim komutunu bu durumdan hesaplar).
        {
            const double t = physics.GetDiagnostics().time;
            if (pilot.vehicle == Nebula::InvalidEntity)
            {
                pilot.vehicle = Nebula::GameplaySystem::CameraTarget(scene);
                // Süzülüş yönelimi tanımlı araç (Orion) bölüme bu kipte başlar (kat bağlıyken SAS gibi tutar).
                const Nebula::Entity* v = scene.Find(pilot.vehicle);
                if (v && v->vehicle && v->vehicle->spec.coastSunTail) pilot.SetMode(Nebula::AttitudeMode::Coast);
            }
            pilot.HandleInput(scene, input.keys, t);
            pilot.Update(scene, t);
            if (scripts) scripts->SetPilotAssist(&pilot, t);
        }
        if (scripts) scripts->Update(scene, input.keys, clock, dt, &gameplay);
        // Motorun sürdüğü araç: insan girdisi ve diğer kaynaklar ControlChannel'da birleşir; araç dinamiği her fizik adımında
        // (PhysicsWorld::preStep) ilerler, böylece zaman hızlandırmada yönelim, itki ve yakıt fizikle aynı saatte kalır.
        const bool infiniteFuel = scripts && scripts->DeveloperMode();
        Nebula::Entity* vehicle = scene.Find(pilot.vehicle);
        if (vehicle && (!vehicle->active || !vehicle->vehicle)) vehicle = nullptr;
        bool anyVehicle = false;
        for (const Nebula::Entity& e : scene.Entities()) anyVehicle = anyVehicle || (e.active && e.vehicle);
        if (anyVehicle) Nebula::VehicleController::PrepareFrame(scene, physics.GetDiagnostics().time);
        const bool hasCombat = Nebula::CombatSystem::HasCombat(scene);
        if (hasCombat)
        {
            combat.BeginFrame(scene, physics.GetDiagnostics().time);
            if (!m_encounterTried && !scene.environment.encounter.empty())
            {
                m_encounterTried = true;
                std::string error;
                if (encounter.Load(scene.environment.encounter, &error)) encounter.Reset();
            }
        }
        if (vehicle)
        {
            const double t = physics.GetDiagnostics().time;
            if (vehicle->vehicle->ascent && !m_ascentStarted)
            {
                ascent.Start(*vehicle->vehicle->ascent, t);
                control.SetController(Nebula::ControlSource::Autonomy);
                m_ascentStarted = true;
            }
            if (vehicle->vehicle->maneuvers && !m_maneuverStarted && !ascent.Active())
            {
                maneuver.Start(*vehicle->vehicle->maneuvers, t);
                control.SetController(Nebula::ControlSource::Autonomy);
                m_maneuverStarted = true;
            }
            if (vehicle->vehicle->entry && !m_entryStarted && !ascent.Active() && !maneuver.Active())
            {
                entry.Start(*vehicle->vehicle->entry);
                control.SetController(Nebula::ControlSource::Autonomy);
                m_entryStarted = true;
            }
            if (ascent.Active() || maneuver.Active() || entry.Active())
            {
                Nebula::VehicleObservation o = Nebula::VehicleController::Observe(scene, *vehicle, &pilot, t);
                o.timeWarp = timeWarp.Rate();
                Nebula::AscentGuidance* a = ascent.Active() ? &ascent : nullptr;
                const Nebula::VehicleCommand ac = a ? a->Update(o) : maneuver.Active() ? maneuver.Update(o) : entry.Update(o);
                control.Submit(Nebula::ControlSource::Autonomy, ac);
                if (!ascent.Active() && !maneuver.Active() && !entry.Active()) control.SetController(Nebula::ControlSource::Human);
            }
            const bool armed = vehicle->combat && !vehicle->combat->weapons.empty();
            control.Submit(Nebula::ControlSource::Human, humanInput.Read(input.keys, dt, static_cast<int>(pilot.mode), vehicle->vehicle->fineControl, armed,
                vehicle->vehicle->spec.thrust > 0.0));
            Nebula::VehicleCommand command = control.Resolve();
            if (hasCombat && vehicle->combat)
            {
                // Silahlar: güdümlü silahların hedefi pilot yardımcısının hedefi (Tab). Nişan yardımı açıksa ve elle dönme
                // yoksa yönelim seçili silahın vuruş yönüne (yön komutu; pilot yardımcısı "komut yönü" kipine geçer).
                combat.SetTarget(vehicle->id, pilot.target);
                combat.ApplyCommand(scene, *vehicle, command);
                Nebula::VehicleObservation o;
                combat.Observe(scene, *vehicle, o);
                if (vehicle->combat->aimAssist && o.hasLead && !command.HasRotate())
                {
                    command.hasDirection = true;
                    for (int k = 0; k < 3; ++k) command.direction[k] = float(o.leadDirection[k]);
                }
                else if (m_aimAssistWasOn && !vehicle->combat->aimAssist && pilot.mode == Nebula::AttitudeMode::Direction)
                    pilot.SetMode(Nebula::AttitudeMode::Hold);
                m_aimAssistWasOn = vehicle->combat->aimAssist;
            }
            if (command.timeWarpStep > 0) timeWarp.Increase(scene, physics);
            if (command.timeWarpStep < 0) timeWarp.Decrease();
            Nebula::VehicleController::BeginFrame(scene, *vehicle, command, &pilot, t);

            // Takip kamerası (Ay Görevi betiğindekiyle aynı): araç seçilince arkasına geçer; fareyle döndürmek serbest
            // bırakır, C takibe döndürür. Takipte yön aracın ön ekseninin (gövde −Z) yatay izdüşümünden.
            if (chaseVehicle != vehicle->id)
            {
                chaseVehicle = vehicle->id;
                gameplay.SetCameraTarget(vehicle->id);
                gameplay.SetCameraFree(false);
                // Uzaklık aracın boyutuna göre: çap ya da bağlı katlarla toplam boy (fırlatma aracı yığını).
                const Nebula::VehicleSpec& spec = vehicle->vehicle->spec;
                double length = spec.height;
                for (const Nebula::StageSpec& st : spec.stages) length += st.length;
                // Savaş aracında isabet kutularını kapsayan küre de (radyatör, panel kanatları silindirin dışında kalır).
                const double span = vehicle->combat ? 6.0 * Nebula::CombatSystem::BoundingRadius(*vehicle) : 0.0;
                gameplay.RequestCameraView(float(std::max({ 4.0, 8.5 * spec.radius, 2.0 * length, span })), std::numeric_limits<float>::quiet_NaN(), 4.0f);
            }
            if (Nebula::KeyLayout::Pressed(input.keys, Nebula::GameAction::CameraFree)) gameplay.SetCameraFree(!gameplay.State().cameraFree);
            if (!gameplay.State().cameraFree && vehicle->vehicle->chaseAxes)
            {
                // Araç eksenleriyle: kameraya yön c = −F cos p cos s + U sin p + S cos p sin s (S = F × U; dünya),
                // yaw = atan2(c_x, c_z), eğim = asin(c_y).
                const Nebula::VehicleComponent& vc = *vehicle->vehicle;
                double R[9];
                Nebula::VehicleDynamics::BodyToWorld(vc.state, R);
                const double p = vc.chasePitchDeg * 3.14159265358979323846 / 180.0, sd = vc.chaseSideDeg * 3.14159265358979323846 / 180.0;
                double F[3] = { 0, 0, 0 }, U[3] = { 0, 0, 0 }, c[3];
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j) { F[i] += R[i * 3 + j] * vc.chaseForward[j]; U[i] += R[i * 3 + j] * vc.chaseUp[j]; }
                const double S[3] = { F[1] * U[2] - F[2] * U[1], F[2] * U[0] - F[0] * U[2], F[0] * U[1] - F[1] * U[0] };
                for (int i = 0; i < 3; ++i) c[i] = -F[i] * std::cos(p) * std::cos(sd) + U[i] * std::sin(p) + S[i] * std::cos(p) * std::sin(sd);
                const double cl = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
                if (cl > 1e-9)
                    gameplay.RequestCameraView(0.0f, float(std::atan2(c[0], c[2]) * 57.29577951308232),
                        float(std::clamp(std::asin(std::clamp(c[1] / cl, -1.0, 1.0)) * 57.29577951308232, -80.0, 80.0)));
            }
            else if (!gameplay.State().cameraFree)
            {
                double R[9];
                Nebula::VehicleDynamics::BodyToWorld(vehicle->vehicle->state, R);
                const double fx = -R[2], fz = -R[8];   // gövde −Z dünyada (yatay bileşen)
                if (fx * fx + fz * fz > 1e-4)
                    gameplay.RequestCameraView(0.0f, float(std::atan2(-fx, -fz) * 57.29577951308232), std::numeric_limits<float>::quiet_NaN());
            }
        }
        if (hasCombat) UpdateCombatVehicles(scene, physics.GetDiagnostics().time);
        if (anyVehicle || hasCombat)
            physics.preStep = [this, infiniteFuel, anyVehicle, hasCombat](Nebula::Scene& s, double t, double h) {
                if (anyVehicle) Nebula::VehicleController::StepPhysics(s, &pilot, t, h, infiniteFuel);
                if (hasCombat) combat.PreStep(s, physics, t, h);
            };
        else physics.preStep = nullptr;
        if (hasCombat)
            physics.postStep = [this](Nebula::Scene& s, double t, double h) { combat.PostStep(s, physics, t, h); };
        else physics.postStep = nullptr;
        // Kokpit tuşu (Control/KeyLayout): araç içi görünüm (kamera hedefinin CockpitComponent'i varsa) ↔ takip kamerası.
        if (Nebula::KeyLayout::Pressed(input.keys, Nebula::GameAction::Cockpit)) gameplay.SetCockpitView(!gameplay.State().cockpitView);
        // Zaman hızlandırma (F5 yavaşlat, F6 hızlandır; Control/KeyLayout).
        if (Nebula::KeyLayout::Pressed(input.keys, Nebula::GameAction::WarpSlower)) timeWarp.Decrease();
        if (Nebula::KeyLayout::Pressed(input.keys, Nebula::GameAction::WarpFaster)) timeWarp.Increase(scene, physics);
        timeWarp.Advance(scene, physics, dt);
        // Gök çerçevesi fiziğin vardığı ana: fizik kare başına tam sayıda sabit adım atar (0, 1, 2…), araç bu adımların
        // sonundaki konumda çizilir. Raydaki cisimler (ISS, Ay) karenin başlangıç anında kalırsa araçla aralarındaki
        // uzaklık her kare v·Δt kadar (LEO'da 7,7 km/s × 1/60 s ≈ 130 m) ileri geri oynar. Update aynı an için tekrar
        // çağrılabilir (hızlar efemeristen merkezi farkla), sonraki karenin başındaki çağrı aynı sonucu verir.
        if (scene.environment.celestialFrame)
            Nebula::CelestialFrame::Update(scene, Nebula::CelestialFrame::JulianDate(scene.environment, physics.GetDiagnostics().time));
        if (hasCombat)
        {
            combat.EndFrame(scene, physics.GetDiagnostics().time, dt);
            // EndFrame varlık ekleyebilir: önceden alınan işaretçi yeniden bulunur.
            vehicle = scene.Find(pilot.vehicle);
            if (vehicle && (!vehicle->active || !vehicle->vehicle)) vehicle = nullptr;
            if (encounter.Loaded()) encounter.Update(scene, combat, gameplay, physics.GetDiagnostics().time);
            vehicle = scene.Find(pilot.vehicle);
            if (vehicle && (!vehicle->active || !vehicle->vehicle)) vehicle = nullptr;
        }
        gameplay.PostPhysics(scene, dt);
        if (scripts) scripts->PostPhysics(scene, physics.Contacts(), gameplay.TriggerEvents(), &gameplay, dt);
        if (vehicle) Nebula::VehicleController::EndFrame(scene, *vehicle, &pilot, infiniteFuel);
        // Menteşeli eklentiler (güneş panelleri) ve itici alevleri: aracın bu adımdaki son konum ve yönelimine.
        Nebula::Appendages::Update(scene, physics.GetDiagnostics().time, dt);
        Nebula::BlinkingLights::Update(scene, physics.GetDiagnostics().time);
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

    void SceneRuntime::UpdateCombatVehicles(Nebula::Scene& scene, double t)
    {
        // Otonom savaş araçları (düşmanlar): gözlem → CombatAI → komut → araç. Oyuncunun sürdüğü araç atlanır.
        std::vector<Nebula::EntityId> ids;
        for (const Nebula::Entity& e : scene.Entities())
            if (e.active && e.combat && e.vehicle && e.rigidBody && e.combat->autonomy != Nebula::CombatAutonomy::None && e.id != pilot.vehicle)
                ids.push_back(e.id);
        for (Nebula::EntityId id : ids)
        {
            Nebula::Entity* e = scene.Find(id);
            if (!e) continue;
            Nebula::CombatComponent& c = *e->combat;
            Nebula::VehicleCommand cmd;
            if (!c.disabled && !c.destroyed)
            {
                const Nebula::Entity* target = nullptr;
                for (const Nebula::Entity& o : scene.Entities())
                    if (o.active && o.name == c.autonomyTarget) { target = &o; break; }
                combat.SetTarget(id, target ? target->id : Nebula::InvalidEntity);
                Nebula::VehicleObservation o = Nebula::VehicleController::Observe(scene, *e, nullptr, t);
                if (target)
                {
                    o.hasTarget = true;
                    const double tp[3] = { target->transform.position.x, target->transform.position.y, target->transform.position.z };
                    const double ep[3] = { e->transform.position.x, e->transform.position.y, e->transform.position.z };
                    for (int k = 0; k < 3; ++k)
                    {
                        o.targetRelative[k] = tp[k] - ep[k];
                        o.targetRelativeVelocity[k] = (target->rigidBody ? target->rigidBody->velocity[k] : 0.0) - e->rigidBody->velocity[k];
                    }
                    o.targetDistance = std::sqrt(o.targetRelative[0] * o.targetRelative[0] + o.targetRelative[1] * o.targetRelative[1] + o.targetRelative[2] * o.targetRelative[2]);
                }
                combat.Observe(scene, *e, o);
                Nebula::CombatAiSettings settings;
                settings.mode = c.autonomy;
                settings.standoff = c.standoff;
                if (!c.weapons.empty())
                {
                    const Nebula::WeaponSpec& w = c.weapons[std::clamp(c.selected, 0, int(c.weapons.size()) - 1)];
                    settings.fireRange = std::min(w.range, 2500.0);
                    settings.aimTolerance = std::max(settings.aimTolerance, 0.8 * w.gimbalDeg);   // taret konisi içinde ateş
                }
                cmd = Nebula::CombatAI::Decide(o, settings, combatAi[id]);
            }
            combat.ApplyCommand(scene, *e, cmd);
            Nebula::VehicleController::BeginFrame(scene, *e, cmd, nullptr, t);
        }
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
