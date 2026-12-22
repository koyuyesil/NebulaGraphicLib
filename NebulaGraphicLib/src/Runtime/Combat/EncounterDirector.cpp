#include "EncounterDirector.h"

#include "../Core/Json.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    namespace
    {
        double Uniform(uint64_t& s)
        {
            // xorshift64* (Vigna 2016)
            s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
            return double((s * 0x2545F4914F6CDD1Dull) >> 11) * (1.0 / 9007199254740992.0);
        }
        Nebula::Entity* FindByName(Nebula::Scene& scene, const std::string& name)
        {
            for (Nebula::Entity& e : scene.Entities()) if (e.name == name) return &e;
            return nullptr;
        }
        bool Alive(const Nebula::Entity& e)
        {
            return e.active && e.combat && !e.combat->destroyed && !e.combat->disabled;
        }
    }

    void EncounterDirector::Reset()
    {
        const bool loaded = m_status.loaded;
        const int waves = int(m_waves.size());
        m_status = Status{};
        m_status.loaded = loaded;
        m_status.waveCount = waves;
        m_rng = m_seed ? m_seed : 7;
        m_waitStart = -1.0;
        m_spawnCounter = 0;
        m_started = false;
        m_protectDamage = m_protectPenalty = 0.0;
    }

    bool EncounterDirector::Load(const std::string& path, std::string* error)
    {
        m_waves.clear();
        m_status = Status{};
        m_path = path;
        Json j;
        if (!Json::LoadFile(path, j, error) || !j.IsObject())
        {
            if (error && error->empty()) *error = "karşılaşma dosyası okunamadı";
            return false;
        }
        m_protect = j["protect"].AsString(std::string());
        m_player = j["player"].AsString(std::string());
        m_seed = uint64_t(j["seed"].AsNumber(7.0));
        if (j.Has("score"))
        {
            const Json& s = j["score"];
            m_scoreHunter = int(s["hunter"].AsNumber(m_scoreHunter));
            m_scoreDrone = int(s["drone"].AsNumber(m_scoreDrone));
            m_scoreWave = int(s["waveBonus"].AsNumber(m_scoreWave));
            m_scoreProtectPerMJ = s["protectPerMJ"].AsNumber(m_scoreProtectPerMJ);
            m_disableFactor = s["disable"].AsNumber(m_disableFactor);
            m_captureFactor = s["capture"].AsNumber(m_captureFactor);
        }
        if (j["waves"].IsArray())
            for (const Json& w : j["waves"].Items())
            {
                Wave wave;
                wave.label = w["label"].AsString(std::string());
                wave.delay = w["delay"].AsNumber(5.0);
                if (w["spawns"].IsArray())
                    for (const Json& s : w["spawns"].Items())
                    {
                        Spawn sp;
                        sp.templateName = s["template"].AsString(std::string());
                        sp.count = std::max(0, int(s["count"].AsNumber(1.0)));
                        if (s["lvlh"].IsArray())
                        {
                            const auto& a = s["lvlh"].Items();
                            for (size_t k = 0; k < 3 && k < a.size(); ++k) sp.lvlh[k] = a[k].AsNumber(0.0);
                        }
                        sp.jitter = s["jitter"].AsNumber(0.0);
                        sp.closing = s["closing"].AsNumber(0.0);
                        wave.spawns.push_back(sp);
                    }
                m_waves.push_back(std::move(wave));
            }
        m_status.loaded = true;
        m_status.waveCount = int(m_waves.size());
        m_rng = m_seed ? m_seed : 7;
        return true;
    }

    void EncounterDirector::SpawnWave(Nebula::Scene& scene, const Wave& wave, double time)
    {
        const Nebula::Entity* prot = scene.Find(m_status.protectedId);
        if (!prot) return;
        double x[3] = { prot->transform.position.x, prot->transform.position.y, prot->transform.position.z };
        double v[3] = { 0, 0, 0 };
        if (prot->rigidBody) for (int k = 0; k < 3; ++k) v[k] = prot->rigidBody->velocity[k];
        // Merkez cisme göre konum ve hız (LVLH ekseni için).
        double c[3] = { 0, 0, 0 }, vc[3] = { 0, 0, 0 };
        if (const Nebula::Entity* center = FindByName(scene, scene.environment.gravityFrame))
        {
            c[0] = center->transform.position.x; c[1] = center->transform.position.y; c[2] = center->transform.position.z;
            if (center->rigidBody) for (int k = 0; k < 3; ++k) vc[k] = center->rigidBody->velocity[k];
        }
        const double r[3] = { x[0] - c[0], x[1] - c[1], x[2] - c[2] };
        const double rv[3] = { v[0] - vc[0], v[1] - vc[1], v[2] - vc[2] };
        const double rl = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
        double h[3] = { r[1] * rv[2] - r[2] * rv[1], r[2] * rv[0] - r[0] * rv[2], r[0] * rv[1] - r[1] * rv[0] };
        const double hl = std::sqrt(h[0] * h[0] + h[1] * h[1] + h[2] * h[2]);
        double R[3] = { 0, 1, 0 }, W[3] = { 0, 0, 1 }, S[3] = { 1, 0, 0 }, omega[3] = { 0, 0, 0 };
        if (rl > 1.0 && hl > 1e-9)
        {
            for (int k = 0; k < 3; ++k) { R[k] = r[k] / rl; W[k] = h[k] / hl; omega[k] = h[k] / (rl * rl); }
            S[0] = W[1] * R[2] - W[2] * R[1]; S[1] = W[2] * R[0] - W[0] * R[2]; S[2] = W[0] * R[1] - W[1] * R[0];
        }
        for (const Spawn& sp : wave.spawns)
        {
            const Nebula::Entity* tpl = FindByName(scene, sp.templateName);
            if (!tpl) continue;
            const Nebula::EntityId tplId = tpl->id;
            const std::string base = tpl->marker && !tpl->marker->label.empty() ? tpl->marker->label : sp.templateName;
            for (int i = 0; i < sp.count; ++i)
            {
                // Jitter: düzgün dağılımlı küre içi nokta.
                double j[3] = { 0, 0, 0 };
                if (sp.jitter > 0.0)
                {
                    const double u = 2.0 * Uniform(m_rng) - 1.0, th = 6.283185307179586 * Uniform(m_rng);
                    const double rr = std::sqrt(std::max(0.0, 1.0 - u * u)), rad = sp.jitter * std::cbrt(Uniform(m_rng));
                    j[0] = rr * std::cos(th) * rad; j[1] = rr * std::sin(th) * rad; j[2] = u * rad;
                }
                double off[3];
                for (int k = 0; k < 3; ++k) off[k] = R[k] * sp.lvlh[0] + S[k] * sp.lvlh[1] + W[k] * sp.lvlh[2] + j[k];
                const double ol = std::sqrt(off[0] * off[0] + off[1] * off[1] + off[2] * off[2]);
                const Nebula::EntityId id = scene.Duplicate(tplId);
                Nebula::Entity* e = scene.Find(id);
                if (!e) continue;
                e->name = base + " " + std::to_string(++m_spawnCounter);
                e->active = true;
                e->transform.position = { x[0] + off[0], x[1] + off[1], x[2] + off[2] };
                if (e->marker) e->marker->label = e->name;
                if (e->rigidBody)
                {
                    // ω × Δr: LVLH çerçevesinde duran nokta; isteğe bağlı hedefe doğru yaklaşma.
                    const double w[3] = { omega[1] * off[2] - omega[2] * off[1], omega[2] * off[0] - omega[0] * off[2], omega[0] * off[1] - omega[1] * off[0] };
                    for (int k = 0; k < 3; ++k)
                        e->rigidBody->velocity[k] = v[k] + w[k] - (ol > 0.0 ? sp.closing * off[k] / ol : 0.0);
                    for (int k = 0; k < 3; ++k) e->rigidBody->simPosition[k] = 0.0;
                    e->rigidBody->simSynced = false;
                }
                if (e->combat) { e->combat->initialized = false; e->combat->appliedForce[0] = e->combat->appliedForce[1] = e->combat->appliedForce[2] = 0.0; }
                if (e->vehicle)
                {
                    e->vehicle->appliedForce[0] = e->vehicle->appliedForce[1] = e->vehicle->appliedForce[2] = 0.0;
                    if (e->rigidBody) for (double& f : e->rigidBody->externalForce) f = 0.0;
                }
            }
        }
        m_status.banner = wave.label.empty() ? "Dalga " + std::to_string(m_status.wave) : wave.label;
        m_status.bannerUntil = time + 4.0;
    }

    void EncounterDirector::Update(Nebula::Scene& scene, Nebula::CombatSystem& combat, Nebula::GameplaySystem& gameplay, double time)
    {
        if (!m_status.loaded) return;
        if (!m_started)
        {
            m_started = true;
            if (Nebula::Entity* p = FindByName(scene, m_protect)) m_status.protectedId = p->id;
            if (Nebula::Entity* p = FindByName(scene, m_player)) m_status.playerId = p->id;
            m_waitStart = time;
        }
        if (m_status.won || m_status.lost) return;

        // Olaylardan puan: düşman (takım 2) yok edildi / işlevsiz / yakalandı; korunan cisme isabet.
        for (const Nebula::CombatSystem::Event& ev : combat.Events())
        {
            const Nebula::Entity* t = scene.Find(ev.target);
            if (!t || !t->combat) continue;
            const Nebula::CombatComponent& c = *t->combat;
            if (c.team == 2)
            {
                const int base = c.autonomy == Nebula::CombatAutonomy::Drone ? m_scoreDrone : m_scoreHunter;
                int pts = 0;
                if (ev.type == Nebula::CombatSystem::EventType::Destroyed) pts = base;
                else if (ev.type == Nebula::CombatSystem::EventType::Disabled) pts = int(std::lround(base * m_disableFactor));
                else if (ev.type == Nebula::CombatSystem::EventType::Captured) pts = int(std::lround(base * m_captureFactor));
                if (pts != 0) { m_status.score += pts; ++m_status.kills; gameplay.AddScore(pts); }
            }
            else if (t->id == m_status.protectedId && ev.type == Nebula::CombatSystem::EventType::Hit)
            {
                // Ceza zarar enerjisiyle orantılı (tam sayı puana yuvarlanır; kesir birikir).
                ++m_status.protectHits;
                m_protectDamage += ev.energy;
                const double due = m_scoreProtectPerMJ * m_protectDamage / 1e6;
                const int step = int(due - m_protectPenalty);
                if (step != 0) { m_protectPenalty += step; m_status.score += step; gameplay.AddScore(step); }
            }
        }

        const Nebula::Entity* prot = scene.Find(m_status.protectedId);
        if (prot && prot->combat && prot->combat->destroyed)
        {
            m_status.lost = true;
            gameplay.FinishLevel(false, prot->name + " yok edildi");
            return;
        }
        const Nebula::Entity* player = scene.Find(m_status.playerId);
        if (m_status.playerId != Nebula::InvalidEntity && (!player || (player->combat && player->combat->destroyed)))
        {
            m_status.lost = true;
            gameplay.FinishLevel(false, "Devriye aracı yok edildi");
            return;
        }

        int alive = 0;
        for (const Nebula::Entity& e : scene.Entities())
            if (e.combat && e.combat->team == 2 && Alive(e)) ++alive;
        m_status.alive = alive;

        if (alive == 0)
        {
            if (m_status.wave >= int(m_waves.size()))
            {
                m_status.won = true;
                m_status.banner = "Bütün dalgalar püskürtüldü";
                m_status.bannerUntil = time + 6.0;
                gameplay.FinishLevel(true, "İstasyon korundu");
                return;
            }
            if (m_waitStart < 0.0)
            {
                m_waitStart = time;
                if (m_status.wave > 0)
                {
                    m_status.score += m_scoreWave;
                    gameplay.AddScore(m_scoreWave);
                    m_status.banner = "Dalga temizlendi";
                    m_status.bannerUntil = time + 3.0;
                }
            }
            const Wave& next = m_waves[m_status.wave];
            m_status.nextWaveIn = std::max(0.0, m_waitStart + next.delay - time);
            if (time >= m_waitStart + next.delay)
            {
                ++m_status.wave;
                m_waitStart = -1.0;
                m_status.nextWaveIn = -1.0;
                SpawnWave(scene, next, time);
            }
        }
        else m_status.nextWaveIn = -1.0;
    }
}
