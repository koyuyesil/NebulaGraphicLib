#include "SceneRuntime.h"

#include "../../Engine/Control/KeyLayout.h"

#include "../../Engine/Effects/BlinkingLights.h"
#include "../../Engine/Effects/CabinLights.h"
#include "../../Engine/Vehicle/CabinCrew.h"
#include "../../Engine/Vehicle/CabinWalk.h"
#include "../../Engine/Physics/CelestialFrame.h"
#include "../../Engine/Vehicle/Appendages.h"
#include "../../Engine/Vehicle/Thrusters.h"
#include "../../Engine/Vehicle/VehicleController.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace NebulaApp
{
    static constexpr const char* GuidanceWarpNotice = "Yanma ya da ayrılma yaklaşıyor: hızlandırma düşürüldü";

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
        m_keepCamera = false;
        physics.preStep = nullptr;
        physics.postStep = nullptr;
        combat.Reset();
        encounter.Reset();
        combatAi.clear();
        m_encounterTried = false;
        m_aimAssistWasOn = false;
        m_aimPause = 0.0f;
        m_aimYield = false;
        m_aimTarget = Nebula::InvalidEntity;
        feedback.Reset();
        m_heldGuidance = m_heldHuman = Nebula::VehicleCommand{};
        m_heldBurnEnd = -1.0;
        flightAssist = true;
        uiCommand = Nebula::VehicleCommand{};
        route.Reset();
        rescueOptions.clear();
        rescueTime = -1.0;
        m_rescue = m_flybyAbandoned = false;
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
            // Güdüm fizik adımlarında çalışır (GuidanceStep); ray kademesinde fizik adımı yoktur, kare başına bir kez çalışır.
            if (timeWarp.OnRails())
            {
                StartGuidance(*vehicle->vehicle, t);
                SubmitGuidance(scene, *vehicle, t);
            }
            else SubmitHeldGuidance(t);
            const bool armed = vehicle->combat && !vehicle->combat->weapons.empty();
            // Takip kamerası ekseni verilmiş araçta tuşlar kameranın gördüğü yönlere göredir.
            VehicleInputMap::Frame view;
            if (vehicle->vehicle->chaseAxes)
                for (int k = 0; k < 3; ++k) { view.forward[k] = vehicle->vehicle->chaseForward[k]; view.up[k] = vehicle->vehicle->chaseUp[k]; }
            view.steer = armed;
            const bool piloting = Nebula::CabinWalk::Piloting(*vehicle);
            Nebula::VehicleCommand human = piloting
                ? humanInput.Read(input.keys, dt, static_cast<int>(pilot.mode), vehicle->vehicle->fineControl, armed, vehicle->vehicle->spec.thrust > 0.0, &view)
                : VehicleInputMap::ReadCabin(input.keys, headYawDeg, Nebula::CabinWalk::AtConsole(*vehicle->cabin));
            if (vehicle->cabin) VehicleInputMap::ReadCabinRequests(input.keys, human);
            if (uiCommand.selectWeapon >= 0) human.selectWeapon = uiCommand.selectWeapon;
            human.abilities |= uiCommand.abilities;
            if (uiCommand.aimAssist >= 0) human.aimAssist = uiCommand.aimAssist;
            if (uiCommand.flightAssist >= 0) human.flightAssist = uiCommand.flightAssist;
            if (uiCommand.rescue != 0) human.rescue = uiCommand.rescue;
            uiCommand = Nebula::VehicleCommand{};
            control.Submit(Nebula::ControlSource::Human, human);
            m_heldHuman = Nebula::HeldCommand(human);
            Nebula::VehicleCommand command = control.Resolve();
            if (command.rescue != 0) Rescue(scene, *vehicle, command.rescue, t);
            if (vehicle->cabin)
            {
                // Kabin: dış kamerada pilot kaptan koltuğundadır. Koltuktan kalkınca gaz kesilir, yönelim tutma (SAS) devralır; uçuş
                // yardımı açıksa araç istasyona göre durur.
                Nebula::CabinComponent& cabin = *vehicle->cabin;
                if (!gameplay.State().cockpitView) { Nebula::CabinWalk::ReturnToPilot(cabin); command.cabinUse = false; }
                if (Nebula::CabinWalk::Update(cabin, command, dt))
                {
                    if (audio) audio->PlayEffect("click");
                    humanInput.throttleSetting = 0.0f;
                    if (!Nebula::CabinWalk::Piloting(*vehicle)) pilot.SetMode(Nebula::AttitudeMode::Hold);
                }
                cabin.headYawDeg = headYawDeg; cabin.headPitchDeg = headPitchDeg;
                if (gameplay.State().cockpitView && Nebula::KeyLayout::Pressed(input.keys, Nebula::GameAction::CabinView)) cabin.thirdPerson = !cabin.thirdPerson;
                cabin.headHidden = gameplay.State().cockpitView && (!cabin.thirdPerson || m_insideHead);
                Nebula::CabinWalk::UpdateGame(cabin, command, dt);
                if (const uint32_t ev = cabin.game.events; audio && ev != 0 && Nebula::CabinWalk::AtConsole(cabin))
                {
                    using G = Nebula::PaddleGame;
                    if (ev & G::EventWin) audio->PlayCue("medal", 0.5f, 0.0f, 1.0f);
                    else if (ev & G::EventGameOver) audio->PlayCue("warn_hull", 0.5f, 0.0f, 1.0f);
                    else if (ev & G::EventPoint) audio->PlayCue("kill", 0.5f, 0.0f, 1.0f);
                    else if (ev & G::EventLoss) audio->PlayCue("warn_energy", 0.5f, 0.0f, 1.0f);
                    else if (ev & G::EventSmash) audio->PlayCue("spark_hit", 0.6f, 0.0f, 1.0f);
                    else if (ev & G::EventHit) audio->PlayCue("switch", 0.7f, 0.0f, 1.0f);
                    else if (ev & G::EventBounce) audio->PlayCue("switch", 0.4f, 0.0f, 0.7f);
                }
            }
            if (hasCombat && vehicle->combat)
            {
                // Silahlar: güdümlü silahların hedefi pilot yardımcısının hedefi (Tab). Nişan yardımı açıksa ve elle dönme
                // yoksa yönelim seçili silahın vuruş yönüne (yön komutu; pilot yardımcısı "komut yönü" kipine geçer).
                if (command.flightAssist == 2) flightAssist = !flightAssist;
                else if (command.flightAssist >= 0) flightAssist = command.flightAssist == 1;
                if (vehicle->combat->stunnedFor > 0.0)
                {
                    // EMP: sistemler kapalı; yalnız hedef ve görünüm istekleri geçer.
                    command.throttle = 0.0f;
                    for (int k = 0; k < 3; ++k) command.translate[k] = command.rotate[k] = 0.0f;
                }
                else if (flightAssist && vehicle->combat->energyMax > 0.0) ApplyFlightAssist(scene, *vehicle, command);
                // Hedef yok edilince en yakın düşmana geçilir (enerji sistemi olan savaş aracında).
                if (const Nebula::Entity* old = scene.Find(pilot.target); vehicle->combat->energyMax > 0.0 && old && old->combat
                    && old->combat->team == 2 && (!old->active || old->combat->destroyed || old->combat->disabled))
                {
                    double nearest = 1e30;
                    Nebula::EntityId next = Nebula::InvalidEntity;
                    for (const Nebula::Entity& e : scene.Entities())
                    {
                        if (!e.active || !e.combat || e.combat->team != 2 || e.combat->destroyed || e.combat->disabled) continue;
                        const double dx = e.transform.position.x - vehicle->transform.position.x, dy = e.transform.position.y - vehicle->transform.position.y,
                            dz = e.transform.position.z - vehicle->transform.position.z, d = dx * dx + dy * dy + dz * dz;
                        if (d < nearest) { nearest = d; next = e.id; }
                    }
                    pilot.target = next;
                    m_aimTarget = next;   // kendiliğinden geçiş: burun yeni hedefe çekilmez
                    m_aimYield = true;
                }
                combat.SetTarget(vehicle->id, pilot.target);
                combat.ApplyCommand(scene, *vehicle, command);
                Nebula::VehicleObservation o;
                combat.Observe(scene, *vehicle, o);
                // Nişan yardımı pilotla çekişmez: elle dönüşten sonra bekler; pilot burnu hedeften uzağa çevirdiyse (> 35°) karışmaz.
                if (m_aimTarget != pilot.target || !m_aimAssistWasOn) { m_aimTarget = pilot.target; m_aimYield = false; m_aimPause = 0.0f; }
                if (command.HasRotate()) { m_aimPause = 1.2f; m_aimYield = true; }
                else m_aimPause = std::max(0.0f, m_aimPause - dt);
                double nose[9];
                Nebula::VehicleDynamics::BodyToWorld(vehicle->vehicle->state, nose);
                const double along = nose[1] * o.leadDirection[0] + nose[4] * o.leadDirection[1] + nose[7] * o.leadDirection[2];
                const bool assist = m_aimPause <= 0.0f && (!m_aimYield || along > 0.82);
                if (vehicle->combat->aimAssist && !assist && pilot.mode == Nebula::AttitudeMode::Direction) pilot.SetMode(Nebula::AttitudeMode::Hold);
                if (vehicle->combat->aimAssist && assist && o.hasLead && !command.HasRotate())
                {
                    command.hasDirection = true;
                    for (int k = 0; k < 3; ++k) command.direction[k] = float(o.leadDirection[k]);
                }
                else if (m_aimAssistWasOn && !vehicle->combat->aimAssist && pilot.mode == Nebula::AttitudeMode::Direction)
                    pilot.SetMode(Nebula::AttitudeMode::Hold);
                m_aimAssistWasOn = vehicle->combat->aimAssist;
            }
            if (command.timeWarpStep > 0) timeWarp.Increase(scene, physics);
            if (command.timeWarpStep < 0) timeWarp.Decrease(GuidanceActive() ? GuidanceWarpNotice : nullptr);
            Nebula::VehicleController::BeginFrame(scene, *vehicle, command, &pilot, t);

            // Takip kamerası (Ay Görevi betiğindekiyle aynı): araç seçilince arkasına geçer; fareyle döndürmek serbest
            // bırakır, C takibe döndürür. Takipte yön aracın ön ekseninin (gövde −Z) yatay izdüşümünden.
            // Aynı araçla süren geçişlerde (bölüm devri, kat ayrılması) oyuncunun kadrajı korunur: uzaklık ve bakış yönü değişmez,
            // takip eksenleri yeni yapılandırmaya göre ancak C ile (ya da araç değişince) kurulur.
            const bool sameCraft = m_keepCamera || chaseVehicle == vehicle->id;
            if (sameCraft && (m_keepCamera || m_chaseConfiguration != vehicle->vehicle->configuration))
            {
                float distance, yaw, pitch;
                if (m_keepCamera) gameplay.TakeCameraView(distance, yaw, pitch);   // yeni bölüm betiğinin açılış görünümü uygulanmaz
                m_keepCamera = false;
                chaseVehicle = vehicle->id;
                m_chaseConfiguration = vehicle->vehicle->configuration;
                gameplay.SetCameraTarget(vehicle->id);
                gameplay.SetCameraFree(true);
            }
            if (chaseVehicle != vehicle->id)
            {
                chaseVehicle = vehicle->id;
                m_chaseConfiguration = vehicle->vehicle->configuration;
                gameplay.SetCameraTarget(vehicle->id);
                gameplay.SetCameraFree(false);
                // Uzaklık aracın boyutuna göre: çap ya da bağlı katlarla toplam boy (fırlatma aracı yığını).
                const Nebula::VehicleSpec& spec = vehicle->vehicle->spec;
                double length = spec.height;
                for (size_t i = static_cast<size_t>(std::max(vehicle->vehicle->state.firstAttached, 0)); i < spec.stages.size(); ++i) length += spec.stages[i].length;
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
                if (anyVehicle) GuidanceStep(s, t, h);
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
        if (hasCombat) feedback.Update(scene, combat, encounter, pilot.vehicle, physics.GetDiagnostics().time, dt, audio);
        gameplay.PostPhysics(scene, dt);
        if (scripts) scripts->PostPhysics(scene, physics.Contacts(), gameplay.TriggerEvents(), &gameplay, dt);
        if (vehicle) Nebula::VehicleController::EndFrame(scene, *vehicle, &pilot, infiniteFuel);
        // Menteşeli eklentiler (güneş panelleri) ve itici alevleri: aracın bu adımdaki son konum ve yönelimine.
        Nebula::Appendages::Update(scene, physics.GetDiagnostics().time, dt);
        Nebula::CabinCrew::Update(scene, dt);
        Nebula::BlinkingLights::Update(scene, physics.GetDiagnostics().time);
        Nebula::CabinLights::Update(scene, physics.GetDiagnostics().time);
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

    Nebula::ForecastImpulse SceneRuntime::PlannedImpulse() const
    {
        Nebula::ForecastImpulse impulse;
        const Nebula::ManeuverStatus& s = maneuver.Status();
        if (!maneuver.Active() || s.impulseTime < 0.0) return impulse;
        impulse.time = std::max(s.impulseTime, physics.GetDiagnostics().time);
        for (int k = 0; k < 3; ++k) impulse.dv[k] = s.impulse[k];
        impulse.burning = s.phase == Nebula::ManeuverPhase::Burn;
        return impulse;
    }

    void SceneRuntime::Rescue(const Nebula::Scene& scene, const Nebula::Entity& vehicle, int request, double t)
    {
        using Kind = Nebula::Orbital::RescueOption::Kind;
        if (!vehicle.vehicle || ascent.Active() || entry.Active()) { route.Notify("Kurtarma planı tırmanışta ve girişte yapılamaz.", true); return; }
        rescueOptions = Nebula::PlanRescue(scene, vehicle, t);
        rescueTime = t;
        if (request != 1 && request != 2) return;
        const Kind kind = request == 1 ? Kind::FlybyReturn : Kind::DirectReturn;
        const auto it = std::find_if(rescueOptions.begin(), rescueOptions.end(), [&](const auto& o) { return o.kind == kind; });
        if (it == rescueOptions.end() || !it->solved) { route.Notify("Kurtarma: yol bulunamadı.", true); return; }
        char text[160];
        if (!it->feasible)
        {
            std::snprintf(text, sizeof text, "Kurtarma: yakıt yetmez, %.0f m/s gerekir.", it->requiredDv);
            route.Notify(text, true);
            return;
        }
        Nebula::ManeuverProgram program;
        if (vehicle.vehicle->maneuvers) program = *vehicle.vehicle->maneuvers;
        program.burns.clear();
        program.separateAtEnd = false;
        Nebula::ApsisBurn burn;
        burn.atTime = t + (it->jdImpulse - Nebula::CelestialFrame::JulianDate(scene.environment, t)) * 86400.0;
        if (kind == Kind::FlybyReturn)
        {
            // Kapalı çevrim: yol düzeltmesi yanmadan önce aynı koşulları güncel durumdan yeniden çözer.
            burn.flybyBody = static_cast<int>(it->body);
            burn.targetAltitude = it->closestAltitude;
            burn.returnPeriapsisAltitude = it->returnPeriapsis - program.referenceRadius;
        }
        else
        {
            burn.fixedImpulse = true;
            for (int k = 0; k < 3; ++k) burn.impulse[k] = it->dv[k];
            route.Abandon();
            m_flybyAbandoned = true;
        }
        program.burns.push_back(burn);
        maneuver.Start(program, t);
        control.SetController(Nebula::ControlSource::Autonomy);
        m_maneuverStarted = m_rescue = true;
        std::snprintf(text, sizeof text, "Kurtarma planı kuruldu: %.1f m/s, yanma %.0f dakika sonra.", it->requiredDv, (burn.atTime - t) / 60.0);
        route.Notify(text, false);
    }

    void SceneRuntime::ResumeRescue(const Nebula::ApsisManeuver& running, bool abandonFlyby)
    {
        if (running.Active())
        {
            maneuver = running;
            control.SetController(Nebula::ControlSource::Autonomy);
            m_rescue = true;
        }
        m_maneuverStarted = true;
        m_flybyAbandoned = abandonFlyby;
        if (abandonFlyby) route.Abandon();
    }

    void SceneRuntime::StartGuidance(const Nebula::VehicleComponent& vehicle, double t)
    {
        if (vehicle.ascent && !m_ascentStarted)
        {
            ascent.Start(*vehicle.ascent, t);
            control.SetController(Nebula::ControlSource::Autonomy);
            m_ascentStarted = true;
        }
        if (vehicle.maneuvers && !m_maneuverStarted && !ascent.Active())
        {
            maneuver.Start(*vehicle.maneuvers, t);
            control.SetController(Nebula::ControlSource::Autonomy);
            m_maneuverStarted = true;
        }
        if (vehicle.entry && !m_entryStarted && !ascent.Active() && !maneuver.Active())
        {
            entry.Start(*vehicle.entry);
            control.SetController(Nebula::ControlSource::Autonomy);
            m_entryStarted = true;
        }
    }

    void SceneRuntime::SubmitGuidance(const Nebula::Scene& scene, const Nebula::Entity& vehicle, double t)
    {
        m_heldGuidance = Nebula::VehicleCommand{};
        m_heldBurnEnd = -1.0;
        if (!GuidanceActive()) return;
        Nebula::VehicleObservation o = Nebula::VehicleController::Observe(scene, vehicle, &pilot, t);
        o.timeWarp = timeWarp.Rate();
        const Nebula::RouteStatus& path = route.Status();
        o.hasRoute = path.tracked; o.routePasses = path.passes; o.routeReturns = path.returns;
        o.routeAltitude = path.altitude; o.routeTargetAltitude = path.targetAltitude;
        const Nebula::VehicleCommand c = ascent.Active() ? ascent.Update(o) : maneuver.Active() ? maneuver.Update(o) : entry.Update(o);
        control.Submit(Nebula::ControlSource::Autonomy, c);
        if (!GuidanceActive()) { control.SetController(Nebula::ControlSource::Human); return; }
        m_heldGuidance = Nebula::HeldCommand(c);
        if (c.burnTime >= 0.0) m_heldBurnEnd = t + c.burnTime;
    }

    void SceneRuntime::SubmitHeldGuidance(double t)
    {
        if (!GuidanceActive()) return;
        Nebula::VehicleCommand c = m_heldGuidance;
        if (m_heldBurnEnd >= 0.0) c.burnTime = std::max(0.0, m_heldBurnEnd - t);
        control.Submit(Nebula::ControlSource::Autonomy, c);
    }

    void SceneRuntime::GuidanceStep(Nebula::Scene& scene, double t, double h)
    {
        Nebula::Entity* vehicle = scene.Find(pilot.vehicle);
        if (!vehicle || !vehicle->active || !vehicle->vehicle) return;
        // Yönelim referansları (yörünge yönleri, hedef yönü) ve otonom yaklaşma: her fizik adımının başındaki durumdan.
        pilot.Update(scene, t, false);
        const long long every = std::max(1LL, std::llround(GuidancePeriod / h));
        if (std::llround(t / h) % every != 0) return;
        StartGuidance(*vehicle->vehicle, t);
        // Rota izleme: çözülmemiş yanma beklenirken (impulseTime < 0) öngörü yapılmaz.
        route.Update(scene, *vehicle, t, double(every) * h, timeWarp.Rate(), PlannedImpulse(), ascent.Active() || (maneuver.Active() && maneuver.Status().impulseTime < 0.0));
        if (!GuidanceActive()) return;
        SubmitGuidance(scene, *vehicle, t);
        control.Submit(Nebula::ControlSource::Human, m_heldHuman);
        Nebula::VehicleCommand command = control.Resolve();
        if (vehicle->combat && vehicle->combat->stunnedFor > 0.0)
        {
            command.throttle = 0.0f;
            for (int k = 0; k < 3; ++k) command.translate[k] = command.rotate[k] = 0.0f;
        }
        else if (vehicle->combat && flightAssist && vehicle->combat->energyMax > 0.0) ApplyFlightAssist(scene, *vehicle, command);
        if (command.timeWarpStep < 0) timeWarp.Decrease(GuidanceWarpNotice);
        Nebula::VehicleController::BeginFrame(scene, *vehicle, command, &pilot, t);
    }

    void SceneRuntime::ApplyFlightAssist(const Nebula::Scene& scene, const Nebula::Entity& vehicle, Nebula::VehicleCommand& command) const
    {
        // Uçuş yardımı: referansa (en yakın takım 0 cismi: istasyon) göre hız. Burna dik bileşen her zaman, burun yönündeki bileşen
        // gaz ve eksenel öteleme bırakılınca RCS ile sönümlenir: a = −v / τ, τ = 0,6 s (orantılı geri besleme). Oyuncunun verdiği
        // eksene dokunulmaz.
        const Nebula::Entity* ref = nullptr;
        double best = 1e30;
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.combat || e.combat->team != 0 || !e.rigidBody || e.combat->destroyed) continue;
            const double dx = e.transform.position.x - vehicle.transform.position.x, dy = e.transform.position.y - vehicle.transform.position.y,
                dz = e.transform.position.z - vehicle.transform.position.z, d = dx * dx + dy * dy + dz * dz;
            if (d < best) { best = d; ref = &e; }
        }
        if (!ref || !vehicle.rigidBody || !vehicle.vehicle) return;
        const Nebula::VehicleComponent& v = *vehicle.vehicle;
        double R[9], rel[3], thrust[3];
        Nebula::VehicleDynamics::BodyToWorld(v.state, R);
        Nebula::VehicleDynamics::TranslateThrustAxes(v.spec, thrust);
        const double mass = Nebula::VehicleDynamics::TotalMass(v.spec, v.state);
        for (int k = 0; k < 3; ++k) rel[k] = vehicle.rigidBody->velocity[k] - ref->rigidBody->velocity[k];
        for (int j = 0; j < 3; ++j)
        {
            if (std::fabs(command.translate[j]) > 0.05f) continue;
            if (j == 1 && command.throttle > 0.02f) continue;
            const double body = R[j] * rel[0] + R[3 + j] * rel[1] + R[6 + j] * rel[2], accel = thrust[j] / std::max(mass, 1.0);
            if (accel <= 0.0 || std::fabs(body) < 0.05) continue;
            command.translate[j] = float(std::clamp(-body / (0.6 * accel), -1.0, 1.0));
        }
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
            if (!c.disabled && !c.destroyed && c.stunnedFor <= 0.0)
            {
                const Nebula::Entity* target = nullptr;
                const Nebula::Entity* leader = nullptr;
                for (const Nebula::Entity& o : scene.Entities())
                    if (o.active && o.name == c.autonomyTarget) { target = &o; break; }
                if (c.autonomy == Nebula::CombatAutonomy::Escort)
                {
                    // Refakatçi: autonomyTarget izlenen araçtır; hedef, öndekine en yakın canlı düşman (oyuncunun hedefi menzildeyse o).
                    leader = target;
                    target = nullptr;
                    const Nebula::Entity& from = leader ? *leader : *e;
                    double best = 3500.0;
                    for (const Nebula::Entity& o : scene.Entities())
                    {
                        if (!o.active || !o.combat || o.combat->team != 2 || o.combat->destroyed || o.combat->disabled) continue;
                        const double dx = o.transform.position.x - from.transform.position.x, dy = o.transform.position.y - from.transform.position.y,
                            dz = o.transform.position.z - from.transform.position.z;
                        double d = std::sqrt(dx * dx + dy * dy + dz * dz);
                        if (o.id == pilot.target && d < best) d *= 0.3;
                        if (d < best) { best = d; target = &o; }
                    }
                }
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
                settings.maxSpeed = c.aiSpeed;
                if (leader && leader->rigidBody)
                {
                    // Düzen noktası: liderin gövde ekseninde, varlık kimliğinden türeyen açıda halka (kanat düzeni).
                    double R[9];
                    Nebula::RotationMatrix(leader->transform, R);
                    const double slot = double(c.formationSlot) * 2.0943951023931953 + 0.5;
                    const double b[3] = { std::cos(slot) * c.standoff, -0.35 * c.standoff, std::sin(slot) * c.standoff * 0.6 };
                    const double lp[3] = { leader->transform.position.x - e->transform.position.x, leader->transform.position.y - e->transform.position.y,
                        leader->transform.position.z - e->transform.position.z };
                    settings.hasAnchor = true;
                    for (int k = 0; k < 3; ++k)
                    {
                        settings.anchorRelative[k] = lp[k] + R[k * 3] * b[0] + R[k * 3 + 1] * b[1] + R[k * 3 + 2] * b[2];
                        settings.anchorVelocity[k] = leader->rigidBody->velocity[k] - e->rigidBody->velocity[k];
                    }
                    settings.burst = 0.8; settings.pause = 0.5;
                }
                if (!c.weapons.empty())
                {
                    const Nebula::WeaponSpec& w = c.weapons[std::clamp(c.selected, 0, int(c.weapons.size()) - 1)];
                    settings.fireRange = std::min(w.range, 2500.0);
                    settings.aimTolerance = std::max(settings.aimTolerance, 0.8 * w.gimbalDeg);   // taret konisi içinde ateş
                }
                cmd = Nebula::CombatAI::Decide(o, settings, combatAi[id]);
                // Birden çok silahı olan araç 5 saniyede bir sıradakine geçer.
                if (c.weapons.size() > 1) cmd.selectWeapon = int(t / 5.0) % int(c.weapons.size());
            }
            combat.ApplyCommand(scene, *e, cmd);
            Nebula::VehicleController::BeginFrame(scene, *e, cmd, nullptr, t);
        }
    }

    void SceneRuntime::UpdateDerivedProperties(Nebula::Scene& scene, const Nebula::MeshVolumeQuery& meshVolume)
    {
        Nebula::UpdatePhysicalMaterials(scene, Nebula::PhysicalMaterialDatabase::BuiltIn(), meshVolume);
    }

    void SceneRuntime::CabinLook(const Nebula::Scene& scene, OrbitCamera& camera, const Nebula::ScriptInputState& keys, float dt)
    {
        headYawDeg = camera.firstPerson ? camera.yawDeg : 0.0f;
        headPitchDeg = camera.firstPerson ? camera.pitchDeg : 0.0f;
        m_insideHead = camera.insideHead;
        const Nebula::Entity* v = scene.Find(pilot.vehicle);
        if (!camera.firstPerson || !v || !v->cabin || Nebula::CabinWalk::Piloting(*v)) return;
        namespace KL = Nebula::KeyLayout;
        constexpr float TurnRate = 100.0f;   // °/s
        float turn = (KL::Down(keys, Nebula::GameAction::YawLeft) ? 1.0f : 0.0f) - (KL::Down(keys, Nebula::GameAction::YawRight) ? 1.0f : 0.0f);
        if (keys.padConnected)
        {
            turn -= keys.padAxes[2];
            camera.pitchDeg = std::clamp(camera.pitchDeg + keys.padAxes[3] * TurnRate * 0.7f * dt, -85.0f, 85.0f);
        }
        camera.yawDeg += std::clamp(turn, -1.0f, 1.0f) * TurnRate * dt;
        headYawDeg = camera.yawDeg;
    }

    void SceneRuntime::FollowCamera(const Nebula::Scene& scene, OrbitCamera& camera, float dt, Nebula::GameplaySystem* gameplay,
        bool allowChase)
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
            const bool entered = !camera.firstPerson;
            if (entered)
            {
                if (camera.chase) camera.fovDeg = camera.chaseSavedFovDeg;
                camera.savedYawDeg = camera.yawDeg; camera.savedPitchDeg = camera.pitchDeg;
                camera.savedFovDeg = camera.fovDeg; camera.savedDistance = camera.distance;
                camera.yawDeg = 0.0f; camera.pitchDeg = 0.0f;
                camera.firstPerson = true;
                camera.chase = false;
            }
            const Nebula::Entity& v = *followedForCockpit;
            const Nebula::CockpitComponent& c = *v.cockpit;
            double R[9];
            Nebula::RotationMatrix(v.transform, R);
            auto unit = [](Vec3 a) { const float l = Length(a); return l > 0.0f ? a * (1.0f / l) : Vec3{ 0, 0, -1 }; };
            const Vec3 f = unit(Vec3{ c.forward[0], c.forward[1], c.forward[2] });
            camera.cabin = v.cabin.has_value();
            const int seat = v.cabin && v.cabin->initialized ? v.cabin->seat : 0;
            if (seat != camera.cabinSeat)
            {
                if (seat >= 0 && v.cabin) { camera.yawDeg = v.cabin->seats[static_cast<size_t>(seat)].yawDeg; camera.pitchDeg = 0.0f; }
                camera.cabinSeat = seat;
            }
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
            Vec3 eyeBody{ c.eye[0], c.eye[1], c.eye[2] };
            float fov = c.fovDeg;
            if (v.cabin && v.cabin->initialized)
            {
                const Nebula::CabinComponent& cabin = *v.cabin;
                float at[3] = { cabin.eye[0], cabin.eye[1], cabin.eye[2] };
                if (cabin.thirdPerson)
                {
                    // Pilotun arkasından: gözden önce omuz üstüne, sonra bakışın tersine; oda kutusunda kalır.
                    const auto cabinAxis = [&](const Vec3& a, float out[3]) {
                        const Vec3 r = Cross(f, u);
                        out[0] = Dot(a, r); out[1] = Dot(a, u); out[2] = Dot(a, f);
                    };
                    float shoulder[3], back[3];
                    cabinAxis(Cross(f1, u), shoulder);
                    cabinAxis(f2 * -1.0f, back);
                    const float side = Nebula::CabinWalk::CameraReach(cabin, at, shoulder, 0.30f);
                    for (int k = 0; k < 3; ++k) at[k] += shoulder[k] * side;
                    const float reach = Nebula::CabinWalk::CameraReach(cabin, at, back, 1.7f);
                    for (int k = 0; k < 3; ++k) at[k] += back[k] * reach;
                    camera.insideHead = reach < 0.6f;
                }
                else
                {
                    camera.insideHead = true;
                    if (Nebula::CabinWalk::AtConsole(cabin)) fov = cabin.seats[static_cast<size_t>(cabin.seat)].consoleFovDeg;
                }
                float b[3];
                Nebula::CabinWalk::ToBody(c, at, b);
                eyeBody = Vec3{ b[0], b[1], b[2] };
            }
            const Vec3 eyeOffset = toWorld(eyeBody);
            camera.firstForward = unit(toWorld(f2));
            camera.firstUp = unit(toWorld(u2));
            // Oyun koltuğunda ekrana yumuşakça yaklaşır (üstel, zaman sabiti 1/6 s).
            if (entered || !v.cabin) camera.fovDeg = c.fovDeg;
            else camera.fovDeg += (fov - camera.fovDeg) * (1.0f - std::exp(-6.0f * dt));
            camera.distance = 10.0f;
            camera.followId = v.id;
            camera.followOffset = Vec3{ 0, 0, 0 };
            camera.target = v.transform.position + DVec3(eyeOffset) + DVec3(camera.firstForward * camera.distance);
            return;
        }
        if (camera.firstPerson)
        {
            camera.firstPerson = false;
            camera.cabin = false;
            camera.yawDeg = camera.savedYawDeg; camera.pitchDeg = camera.savedPitchDeg;
            camera.fovDeg = camera.savedFovDeg; camera.distance = camera.savedDistance;
        }
        // Savaş aracı: kamera gövde eksenlerine bağlı, dönüşü üstel yumuşatmayla izler (kare hızından bağımsız, 1 − e^(−6 dt)).
        const Nebula::Entity* ship = followedForCockpit;
        const bool chase = allowChase && gameplay && ship && ship->vehicle && ship->vehicle->chaseAxes && ship->combat && ship->combat->energyMax > 0.0;
        if (chase)
        {
            const Nebula::VehicleComponent& vc = *ship->vehicle;
            double R[9];
            Nebula::RotationMatrix(ship->transform, R);
            auto world = [&](const float a[3], float sign) {
                Vec3 v{ float(R[0] * a[0] + R[1] * a[1] + R[2] * a[2]), float(R[3] * a[0] + R[4] * a[1] + R[5] * a[2]), float(R[6] * a[0] + R[7] * a[1] + R[8] * a[2]) };
                return Normalize(v * sign);
            };
            const float cf[3] = { float(vc.chaseForward[0]), float(vc.chaseForward[1]), float(vc.chaseForward[2]) };
            const float cu[3] = { float(vc.chaseUp[0]), float(vc.chaseUp[1]), float(vc.chaseUp[2]) };
            const Vec3 back = world(cf, -1.0f), up = world(cu, 1.0f);
            const bool enter = !camera.chase || camera.followId != ship->id;
            float k = 1.0f - std::exp(-6.0f * dt);
            if (enter) { k = 1.0f; camera.yawDeg = 0.0f; camera.pitchDeg = float(vc.chasePitchDeg); }
            Vec3 b = camera.chaseBack * (1.0f - k) + back * k;
            if (Length(b) < 0.05f) b = back;   // tam ters yön: ara değer belirsiz
            b = Normalize(b);
            Vec3 u = camera.chaseUp * (1.0f - k) + up * k;
            u = u - b * Dot(u, b);
            if (Length(u) < 0.05f) u = up - b * Dot(up, b);
            camera.chaseBack = b; camera.chaseUp = Normalize(u);
            if (!camera.chase) camera.chaseSavedFovDeg = camera.fovDeg;
            if (enter) camera.fovDeg = OrbitCamera::ChaseFovDeg;
            camera.chase = true;
            gameplay->TakeCameraView(distance, yaw, pitch);   // betiğin dünya açıları bu kipte uygulanmaz
            if (distance > 0.0f) camera.distance = distance;
            if (!gameplay->State().cameraFree)
            {
                const float ease = std::exp(-6.0f * dt);
                camera.yawDeg *= ease;
                camera.pitchDeg = float(vc.chasePitchDeg) + (camera.pitchDeg - float(vc.chasePitchDeg)) * ease;
            }
            if (enter) { camera.followId = ship->id; camera.followOffset = Vec3{ 0, 0, 0 }; }
            // Araç kadrajın altında kalır: burnun önü (nişan alanı) açık.
            camera.target = ship->transform.position + DVec3(camera.chaseUp * (0.16f * camera.distance));
            return;
        }
        if (camera.chase) { camera.chase = false; camera.fovDeg = camera.chaseSavedFovDeg; }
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
