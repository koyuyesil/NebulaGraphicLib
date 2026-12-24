#include "CombatFeedback.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    using Nebula::WeaponKind;
    using EventType = Nebula::CombatSystem::EventType;

    void CombatFeedback::Reset()
    {
        const float shake = shakeScale, flash = flashScale, rumble = rumbleScale;
        const bool fx = cameraEffects;
        *this = CombatFeedback{};
        shakeScale = shake; flashScale = flash; rumbleScale = rumble; cameraEffects = fx;
    }

    void CombatFeedback::SetListener(const OrbitCamera& camera)
    {
        const DVec3 eye = camera.EyeWorld();
        m_listener[0] = eye.x; m_listener[1] = eye.y; m_listener[2] = eye.z;
        const Vec3 up = camera.Up();
        Vec3 r = Cross(camera.Forward(), up);
        if (Length(r) > 1e-4f) r = Normalize(r);
        m_right[0] = r.x; m_right[1] = r.y; m_right[2] = r.z;
    }

    void CombatFeedback::FlashTo(float amount, float r, float g, float b)
    {
        if (amount <= m_flash) return;
        m_flash = std::min(amount, 1.0f);
        m_flashColor[0] = r; m_flashColor[1] = g; m_flashColor[2] = b;
    }

    void CombatFeedback::Play(Nebula::IGameAudio* audio, const char* cue, const double at[3], float gain, float pitch, double reach) const
    {
        if (!audio) return;
        const double d[3] = { at[0] - m_listener[0], at[1] - m_listener[1], at[2] - m_listener[2] };
        const double dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        const float pan = dist > 5.0 ? float(0.8 * (d[0] * m_right[0] + d[1] * m_right[1] + d[2] * m_right[2]) / dist) : 0.0f;
        audio->PlayCue(cue, float(gain / (1.0 + dist / reach)), pan, pitch);
    }

    void CombatFeedback::Update(const Nebula::Scene& scene, const Nebula::CombatSystem& combat, const EncounterDirector& encounter,
        Nebula::EntityId playerId, double time, float dt, Nebula::IGameAudio* audio)
    {
        m_clock += dt;
        m_trauma = std::max(0.0f, m_trauma - dt / 0.9f);
        m_flash *= std::exp(-dt / 0.09f);
        m_damage *= std::exp(-dt / 0.45f);
        m_rumbleLow *= std::exp(-dt / 0.16f);
        m_rumbleHigh *= std::exp(-dt / 0.08f);
        m_missileWarn -= dt; m_hullWarn -= dt; m_kineticGap -= dt; m_debrisGap -= dt; m_sparkGap -= dt;
        const Nebula::Entity* player = scene.Find(playerId);
        const Nebula::CombatComponent* pc = player && player->combat ? &*player->combat : nullptr;

        for (const Nebula::CombatSystem::Event& e : combat.Events())
        {
            const double d[3] = { e.position[0] - m_listener[0], e.position[1] - m_listener[1], e.position[2] - m_listener[2] };
            const float dist = float(std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]));
            const float near01 = 1.0f / (1.0f + dist / 250.0f);
            const bool mine = e.source == playerId, onMe = e.target == playerId;
            switch (e.type)
            {
            case EventType::Fired:
            {
                static const char* cues[] = { "kinetic", "", "interceptor", "net", "railgun", "plasma", "swarm", "emp", "nova" };
                static const float kick[] = { 0.05f, 0.0f, 0.16f, 0.1f, 0.5f, 0.12f, 0.1f, 0.55f, 0.4f };
                const int k = std::clamp(int(e.kind), 0, 8);
                if (!mine && e.kind == WeaponKind::Kinetic) { if (m_kineticGap > 0.0f) break; m_kineticGap = 0.05f; }
                if (cues[k][0]) Play(audio, cues[k], e.position, mine ? 0.75f : 0.45f, mine ? 1.0f : 0.85f, mine ? 400.0 : 160.0);
                if (mine) { Shake(kick[k]); m_rumbleHigh = std::max(m_rumbleHigh, 0.25f + kick[k]); }
                if (mine && e.kind == WeaponKind::Railgun) FlashTo(0.25f, 0.6f, 0.8f, 1.0f);
                if (mine && e.kind == WeaponKind::Emp) FlashTo(0.4f, 0.5f, 0.85f, 1.0f);
                break;
            }
            case EventType::Destroyed:
            {
                const Nebula::Entity* t = scene.Find(e.target);
                const bool big = t && t->combat && (t->combat->rank >= 2 || t->combat->team == 0);
                Play(audio, big ? "explosion_big" : "explosion", e.position, 1.0f, big ? 1.0f : 0.9f + 0.2f * float(e.target % 5) / 4.0f, 700.0);
                const float s = (big ? 1.6f : 0.75f) / (1.0f + dist / 700.0f);
                Shake(s);
                m_rumbleLow = std::max(m_rumbleLow, std::min(1.0f, s * 1.4f));
                FlashTo((big ? 0.9f : 0.45f) / (1.0f + dist / 500.0f), 1.0f, 0.86f, 0.66f);
                break;
            }
            case EventType::Blast:
                Play(audio, e.kind == WeaponKind::Nova ? "explosion" : "blast", e.position, 0.8f, e.kind == WeaponKind::Swarm ? 1.25f : 1.0f, 300.0);
                Shake((e.kind == WeaponKind::Nova ? 0.8f : 0.2f) * near01);
                break;
            case EventType::Hit:
                if (e.kind == WeaponKind::Laser && !onMe) break;
                if (onMe)
                {
                    const float s = std::clamp(float(e.energy / 1.5e5), 0.08f, 0.7f);
                    Shake(s);
                    m_damage = std::min(1.0f, m_damage + s);
                    m_rumbleLow = std::max(m_rumbleLow, s);
                }
                if (e.debris)
                {
                    // Enkaz çarpması: büyük parça kalın ve gür, küçük parça ince.
                    if (m_debrisGap > 0.0f) break;
                    m_debrisGap = 0.08f;
                    const float weight = std::clamp(float(std::log10(std::max(e.energy, 1.0)) / 5.0), 0.15f, 1.0f);
                    Play(audio, "debris_hit", e.position, (onMe ? 1.0f : 0.4f) * (0.35f + 0.65f * weight), 1.7f - 0.8f * weight, onMe ? 1000.0 : 200.0);
                    break;
                }
                Play(audio, "hit", e.position, onMe ? 0.9f : 0.45f, onMe ? 0.8f : 1.1f, onMe ? 1000.0 : 200.0);
                break;
            case EventType::SparkHit:
                if (m_sparkGap > 0.0f) break;
                m_sparkGap = 0.05f;
                Play(audio, "spark_hit", e.position, 0.3f, 0.8f + 0.1f * float(int(time * 60.0) % 6), 400.0);
                break;
            case EventType::ShieldHit:
                if (e.debris && m_debrisGap <= 0.0f) { m_debrisGap = 0.08f; Play(audio, "debris_hit", e.position, onMe ? 0.5f : 0.2f, 1.4f, onMe ? 1000.0 : 200.0); }
                Play(audio, "shield_hit", e.position, onMe ? 0.6f : 0.35f, onMe ? 0.9f : 1.2f, onMe ? 1000.0 : 220.0);
                if (onMe) { Shake(0.1f); m_rumbleHigh = std::max(m_rumbleHigh, 0.35f); }
                break;
            case EventType::ShieldDown:
                Play(audio, "shield_down", e.position, onMe ? 1.0f : 0.5f, 1.0f, onMe ? 1000.0 : 300.0);
                if (onMe) { Shake(0.45f); FlashTo(0.3f, 0.4f, 0.7f, 1.0f); }
                break;
            case EventType::Stunned:
                if (onMe) { Shake(0.5f); FlashTo(0.5f, 0.6f, 0.9f, 1.0f); }
                break;
            case EventType::Ability:
            {
                static const char* cues[] = { "absorber", "flare", "smoke", "jammer" };
                if (e.ability >= 0 && e.ability < 4) Play(audio, cues[e.ability], e.position, mine ? 0.7f : 0.35f, 1.0f, 300.0);
                break;
            }
            default: break;
            }
        }

        // Çarpışma (CombatSystem::HullContacts olayı Hit üzerinden gelir); telsiz, bildirimler, uyarılar:
        const EncounterDirector::Status& st = encounter.State();
        if (st.radioCount != m_radio)
        {
            m_radio = st.radioCount;
            if (audio) audio->PlayCue(st.radioFrom.rfind("Refakatçi", 0) == 0 ? "radio_drone" : "radio_station", 0.5f, 0.0f, 1.0f);
        }
        if (!st.feed.empty() && st.feed.back().time > m_feedTime)
        {
            bool medal = false;
            for (const EncounterDirector::Feed& f : st.feed) if (f.time > m_feedTime) medal = medal || f.medal;
            m_feedTime = st.feed.back().time;
            if (audio) audio->PlayCue(medal ? "medal" : "kill", 0.6f, 0.0f, std::min(1.5f, 1.0f + 0.06f * float(std::max(0, st.combo - 1))));
        }
        if (!pc || !player->vehicle) { if (audio) for (int i = 0; i < 6; ++i) audio->SetLoop(i, "", 0, 0, 1); return; }

        if (m_weapon != pc->selected && m_weapon >= 0 && audio) audio->PlayCue("switch", 0.5f, 0.0f, 1.0f);
        m_weapon = pc->selected;
        int incoming = 0;
        for (const Nebula::CombatSystem::Projectile& p : combat.Projectiles())
            if (p.alive && !p.debris && p.team != pc->team && p.target == playerId && !p.enemyDecoyed) ++incoming;
        if (incoming > 0 && m_missileWarn <= 0.0f && audio) { audio->PlayCue("warn_missile", 0.55f, 0.0f, 1.0f); m_missileWarn = 0.55f; }
        const float hull = float(pc->hull / std::max(pc->hullMax, 1.0));
        if (hull < 0.3f && !pc->destroyed && m_hullWarn <= 0.0f && audio) { audio->PlayCue("warn_hull", 0.5f, 0.0f, 1.0f); m_hullWarn = 1.8f; }
        const bool empty = pc->energyMax > 0.0 && pc->energy < 0.12 * pc->energyMax;
        if (empty && !m_empty && audio) audio->PlayCue("warn_energy", 0.5f, 0.0f, 1.0f);
        m_empty = empty;

        const Nebula::VehicleState& vs = player->vehicle->state;
        const float throttle = pc->destroyed ? 0.0f : vs.throttle;
        const float rcs = std::min(1.0f, std::fabs(vs.translate[0]) + std::fabs(vs.translate[1]) + std::fabs(vs.translate[2]) + 0.4f * vs.rcsLoad);
        m_thrust += (throttle - m_thrust) * (1.0f - std::exp(-dt / 0.18f));
        m_fov += (m_thrust - m_fov) * (1.0f - std::exp(-dt / 0.35f));
        m_rumbleLow = std::max(m_rumbleLow, 0.12f * m_thrust);
        // Motorun sürekli titreşimi: trauma tabanı (hızlanma hissi).
        m_trauma = std::max(m_trauma, 0.22f * m_thrust);
        if (audio)
        {
            const bool laser = pc->selected < int(pc->states.size()) && pc->selected < int(pc->weapons.size())
                && pc->weapons[size_t(pc->selected)].kind == WeaponKind::Laser && pc->states[size_t(pc->selected)].firing;
            audio->SetLoop(0, "loop_engine", 0.08f + 0.6f * m_thrust, 0.0f, 0.8f + 0.7f * m_thrust);
            audio->SetLoop(1, "loop_rcs", rcs > 0.05f ? 0.16f * rcs : 0.0f, 0.0f, 1.0f);
            audio->SetLoop(2, "loop_laser", laser ? 0.45f : 0.0f, 0.0f, 1.0f);
            audio->SetLoop(3, "loop_station", st.stationIndex >= 0 ? 0.35f : 0.0f, 0.0f, st.serving ? 1.2f : 1.0f);
            audio->SetLoop(4, "loop_static", pc->stunnedFor > 0.0 ? 0.35f : pc->jammedFor > 0.0 ? 0.14f : 0.0f, 0.0f, 1.0f);
        }
        (void)time;
    }

    void CombatFeedback::ApplyCamera(OrbitCamera& camera) const
    {
        const float s = m_trauma * m_trauma * shakeScale;
        if (s > 1e-4f)
        {
            // Yumuşak gürültü: ortak bölensiz sinüslerin toplamı, [−1, 1].
            auto noise = [&](float seed) {
                const float t = m_clock * 6.2831853f;
                return 0.5f * std::sin(t * 7.3f + seed) + 0.3f * std::sin(t * 12.7f + 2.1f * seed) + 0.2f * std::sin(t * 19.1f + 3.7f * seed);
            };
            if (camera.firstPerson)
            {
                // Hedef (kokpitin baktığı nokta) göz sabit kalacak biçimde taşınır.
                const DVec3 eye = camera.EyeWorld();
                const Vec3 right = Normalize(Cross(camera.firstForward, camera.firstUp));
                camera.firstForward = Normalize(camera.firstForward + right * (0.022f * s * noise(1.0f)) + camera.firstUp * (0.022f * s * noise(5.0f)));
                camera.firstUp = Normalize(camera.firstUp + right * (0.02f * s * noise(9.0f)));
                camera.target = eye + DVec3(camera.firstForward * camera.distance);
            }
            else
            {
                camera.yawDeg += 1.5f * s * noise(1.0f);
                camera.pitchDeg = std::clamp(camera.pitchDeg + 1.5f * s * noise(5.0f), -89.0f, 89.0f);
                const float r = 0.012f * camera.distance * s;
                camera.target = camera.target + DVec3(Vec3{ r * noise(11.0f), r * noise(13.0f), r * noise(17.0f) });
            }
        }
        if (cameraEffects) camera.fovDeg = std::min(camera.fovDeg * (1.0f + 0.16f * m_fov), 110.0f);
    }
}
