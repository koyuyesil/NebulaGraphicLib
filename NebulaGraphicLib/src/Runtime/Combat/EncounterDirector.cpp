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
        m_status.endless = !m_endless.empty();
        for (Station& s : m_stations) s.visited = false;
        for (Objective& o : m_objectives) { o.progress = 0.0; o.loaded = o.done = false; }
        m_droneNext = -1.0;
        m_droneCounter = 0;
        m_lastTime = -1.0;
        m_waveDamageStart = 0.0;
        if (profile) profile->ForgetBase();
    }

    bool EncounterDirector::Load(const std::string& path, std::string* error)
    {
        m_waves.clear();
        m_stations.clear(); m_objectives.clear(); m_endless.clear();
        m_droneTemplate.clear(); m_droneMax = 0;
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
        const auto readSpawn = [](const Json& s) {
            Spawn sp;
            sp.templateName = s["template"].AsString(std::string());
            sp.count = std::max(0, int(s["count"].AsNumber(1.0)));
            const auto& a = s["lvlh"].Items();
            for (size_t k = 0; k < 3 && k < a.size(); ++k) sp.lvlh[k] = a[k].AsNumber(0.0);
            sp.jitter = s["jitter"].AsNumber(0.0);
            sp.closing = s["closing"].AsNumber(0.0);
            sp.target = s["target"].AsString(std::string());
            return sp;
        };
        for (const Json& s : j["stations"].Items())
        {
            Station st;
            st.entity = s["entity"].AsString(std::string());
            st.hail = s["hail"].AsString(std::string());
            st.radius = s["radius"].AsNumber(300.0);
            st.repair = s["repair"].AsNumber(0.0); st.energy = s["energy"].AsNumber(0.0);
            st.shield = s["shield"].AsNumber(0.0); st.rearm = s["rearm"].AsNumber(0.0);
            m_stations.push_back(std::move(st));
        }
        if (j["drones"].IsObject())
        {
            const Json& d = j["drones"];
            m_droneTemplate = d["template"].AsString(std::string());
            m_droneStation = d["station"].AsString(m_protect);
            m_droneInterval = std::max(2.0, d["interval"].AsNumber(20.0));
            m_droneMax = std::max(0, int(d["max"].AsNumber(2.0)));
        }
        for (const Json& o : j["objectives"].Items())
        {
            Objective ob;
            const std::string type = o["type"].AsString(std::string("reach"));
            ob.type = type == "scan" ? ObjectiveType::Scan : type == "supply" ? ObjectiveType::Supply : type == "kills" ? ObjectiveType::Kills : ObjectiveType::Reach;
            ob.target = o["target"].AsString(std::string()); ob.from = o["from"].AsString(std::string());
            ob.label = o["label"].AsString(ob.target); ob.radio = o["radio"].AsString(std::string());
            ob.radius = o["radius"].AsNumber(300.0); ob.hold = o["hold"].AsNumber(0.0);
            ob.count = std::max(1, int(o["count"].AsNumber(1.0))); ob.score = int(o["score"].AsNumber(100.0));
            m_objectives.push_back(std::move(ob));
        }
        for (const Json& e : j["endless"].Items())
        {
            EndlessRule r;
            r.spawn = readSpawn(e);
            r.every = std::max(1, int(e["every"].AsNumber(1.0))); r.from = std::max(1, int(e["from"].AsNumber(1.0)));
            r.base = e["base"].AsNumber(1.0); r.growth = e["growth"].AsNumber(0.5);
            m_endless.push_back(std::move(r));
        }
        if (j["waves"].IsArray())
            for (const Json& w : j["waves"].Items())
            {
                Wave wave;
                wave.label = w["label"].AsString(std::string());
                wave.delay = w["delay"].AsNumber(5.0);
                if (w["spawns"].IsArray())
                    for (const Json& s : w["spawns"].Items()) wave.spawns.push_back(readSpawn(s));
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
                if (e->combat && !sp.target.empty()) e->combat->autonomyTarget = sp.target;
                if (e->combat && e->combat->rank >= 2) m_status.bossId = e->id;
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
        const double dt = m_lastTime < 0.0 ? 0.0 : std::max(0.0, time - m_lastTime);
        m_lastTime = time;
        if (profile)
            if (Nebula::Entity* p = scene.Find(m_status.playerId); p && p->combat && p->combat->energyMax >= 0.0 && dt == 0.0) profile->ApplyTo(*p->combat);
        if (time > m_status.comboUntil) { m_status.combo = 0; m_status.multiplier = 1.0; }

        // Olaylardan puan: düşman (takım 2) yok edildi / işlevsiz / yakalandı; korunan cisme isabet.
        for (const Nebula::CombatSystem::Event& ev : combat.Events())
        {
            const Nebula::Entity* t = scene.Find(ev.target);
            if (!t || !t->combat) continue;
            const Nebula::CombatComponent& c = *t->combat;
            if (c.team == 2)
            {
                const int base = (c.autonomy == Nebula::CombatAutonomy::Drone ? m_scoreDrone : m_scoreHunter) * (c.rank >= 2 ? 8 : c.rank == 1 ? 2 : 1);
                int pts = 0;
                if (ev.type == Nebula::CombatSystem::EventType::Destroyed) pts = base;
                else if (ev.type == Nebula::CombatSystem::EventType::Disabled) pts = int(std::lround(base * m_disableFactor));
                else if (ev.type == Nebula::CombatSystem::EventType::Captured) pts = int(std::lround(base * m_captureFactor));
                if (pts != 0) Kill(scene, *t, ev, pts, time, gameplay);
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

        UpdateStations(scene, time, dt, gameplay);
        UpdateObjectives(scene, time, dt, gameplay);
        UpdateDrones(scene, time);

        int alive = 0;
        for (const Nebula::Entity& e : scene.Entities())
            if (e.combat && e.combat->team == 2 && Alive(e)) ++alive;
        m_status.alive = alive;

        if (alive == 0)
        {
            if (m_status.wave >= int(m_waves.size()) && m_endless.empty())
            {
                if (m_status.objective >= 0) { m_status.nextWaveIn = -1.0; return; }   // dalgalar bitti, hedefler sürüyor
                if (profile) { ++profile->missions; profile->dirty = true; }
                m_status.won = true;
                m_status.banner = "Bütün dalgalar püskürtüldü";
                m_status.bannerUntil = time + 6.0;
                gameplay.FinishLevel(true, m_objectives.empty() ? "İstasyon korundu" : "Görev hedefleri tamamlandı");
                return;
            }
            if (m_waitStart < 0.0)
            {
                m_waitStart = time;
                if (m_status.wave > 0)
                {
                    Score(gameplay, m_scoreWave);
                    if (m_protectDamage <= m_waveDamageStart) { Medal("KUSURSUZ SAVUNMA", 100, time, gameplay); Achieve("untouched", time); }
                    m_waveDamageStart = m_protectDamage;
                    m_status.banner = "Dalga temizlendi";
                    m_status.bannerUntil = time + 3.0;
                }
            }
            const Wave next = m_status.wave < int(m_waves.size()) ? m_waves[size_t(m_status.wave)] : EndlessWave(m_status.wave + 1);
            m_status.nextWaveIn = std::max(0.0, m_waitStart + next.delay - time);
            if (time >= m_waitStart + next.delay)
            {
                ++m_status.wave;
                m_waitStart = -1.0;
                m_status.nextWaveIn = -1.0;
                SpawnWave(scene, next, time);
                if (profile && m_status.endless)
                {
                    if (m_status.wave > profile->bestWave) { profile->bestWave = m_status.wave; profile->dirty = true; }
                    if (m_status.wave >= 10) Achieve("endless-10", time);
                }
            }
        }
        else m_status.nextWaveIn = -1.0;
    }

    // --- Puan, seri, madalya ------------------------------------------------------------------------------------------

    void EncounterDirector::Score(Nebula::GameplaySystem& gameplay, int points, bool reward)
    {
        m_status.score += points;
        gameplay.AddScore(points);
        if (reward && profile) profile->AddReward(points);
    }

    void EncounterDirector::Medal(const std::string& text, int points, double time, Nebula::GameplaySystem& gameplay)
    {
        Feed f;
        f.text = text; f.points = points; f.time = time; f.medal = true;
        m_status.feed.push_back(std::move(f));
        if (m_status.feed.size() > 8) m_status.feed.erase(m_status.feed.begin());
        Score(gameplay, points);
    }

    void EncounterDirector::Radio(const std::string& from, const std::string& text, double time)
    {
        m_status.radioFrom = from;
        m_status.radio = text;
        m_status.radioUntil = time + 5.5;
        ++m_status.radioCount;
    }

    void EncounterDirector::Achieve(const char* id, double time)
    {
        if (!profile || !profile->Unlock(id)) return;
        for (const Achievement& a : PilotProfile::Achievements())
            if (std::string(a.id) == id)
            {
                Feed f;
                f.text = std::string("BAŞARIM: ") + a.label;
                f.detail = a.text;
                f.time = time;
                f.medal = true;
                m_status.feed.push_back(std::move(f));
            }
        if (m_status.feed.size() > 8) m_status.feed.erase(m_status.feed.begin());
    }

    void EncounterDirector::Kill(const Nebula::Scene& scene, const Nebula::Entity& target, const Nebula::CombatSystem::Event& ev, int base, double time,
        Nebula::GameplaySystem& gameplay)
    {
        using EventType = Nebula::CombatSystem::EventType;
        ++m_status.kills;
        const Nebula::Entity* source = scene.Find(ev.source);
        const bool ours = source && source->combat && source->combat->team == 1;
        if (!ours) { Score(gameplay, base, false); return; }   // çarpma ya da enkaz: seriye sayılmaz
        m_status.combo = time <= m_status.comboUntil ? m_status.combo + 1 : 1;
        m_status.comboUntil = time + ComboWindow;
        m_status.multiplier = std::min(3.0, 1.0 + 0.25 * (m_status.combo - 1));
        m_status.bestCombo = std::max(m_status.bestCombo, m_status.combo);
        const int points = int(std::lround(base * m_status.multiplier));
        Feed f;
        f.text = target.name;
        f.detail = ev.type == EventType::Captured ? "YAKALANDI" : ev.type == EventType::Disabled ? "ETKİSİZ" : "İMHA";
        if (ev.source != m_status.playerId) f.detail += "  ·  " + source->name;
        f.points = points; f.time = time; f.weapon = ev.kind;
        if (const Nebula::Entity* anchor = scene.Find(m_status.protectedId))
        {
            f.hasAt = true;
            f.at[0] = target.transform.position.x - anchor->transform.position.x;
            f.at[1] = target.transform.position.y - anchor->transform.position.y;
            f.at[2] = target.transform.position.z - anchor->transform.position.z;
        }
        m_status.feed.push_back(std::move(f));
        if (m_status.feed.size() > 8) m_status.feed.erase(m_status.feed.begin());
        Score(gameplay, points);
        for (Objective& o : m_objectives) if (!o.done && o.type == ObjectiveType::Kills) o.progress += 1.0;

        const auto distance = [](const Nebula::Entity& a, const Nebula::Entity& b) {
            const double dx = a.transform.position.x - b.transform.position.x, dy = a.transform.position.y - b.transform.position.y, dz = a.transform.position.z - b.transform.position.z;
            return std::sqrt(dx * dx + dy * dy + dz * dz);
        };
        if (m_status.combo == 2) Medal("İKİLİ İMHA", 50, time, gameplay);
        else if (m_status.combo == 3) Medal("ÜÇLÜ İMHA", 100, time, gameplay);
        else if (m_status.combo == 4) Medal("DÖRTLÜ İMHA", 150, time, gameplay);
        else if (m_status.combo >= 5) Medal("SERİ x" + std::to_string(m_status.combo), 200, time, gameplay);
        if (ev.source == m_status.playerId)
        {
            const double d = distance(*source, target);
            if (d > 2000.0) Medal("UZAK ATIŞ", 60, time, gameplay);
            else if (d < 150.0) Medal("YAKIN TEMAS", 40, time, gameplay);
        }
        const Nebula::Entity* prot = scene.Find(m_status.protectedId);
        if (prot && target.combat->autonomy == Nebula::CombatAutonomy::Drone && distance(*prot, target) < 600.0) Medal("SON ANDA", 50, time, gameplay);
        if (target.combat->rank >= 2) Medal("KOMUTA GEMİSİ DÜŞTÜ", 500, time, gameplay);
        if (profile)
        {
            ++profile->kills;
            if (target.combat->rank >= 2) { ++profile->bossKills; Achieve("boss", time); }
            profile->bestCombo = std::max(profile->bestCombo, m_status.combo);
            profile->dirty = true;
            Achieve("first-kill", time);
            if (m_status.combo >= 3) Achieve("combo-3", time);
            if (m_status.combo >= 6) Achieve("combo-6", time);
            if (profile->kills >= 50) Achieve("kills-50", time);
            if (profile->kills >= 200) Achieve("kills-200", time);
        }
    }

    // --- İstasyon hizmetleri, dost dronlar, görev hedefleri --------------------------------------------------------------

    namespace
    {
        // Uzaklık istasyonun yüzeyine göre (sınır küresi çıkarılır, en az 0).
        double Gap(const Nebula::Entity& a, const Nebula::Entity& b)
        {
            const double dx = a.transform.position.x - b.transform.position.x, dy = a.transform.position.y - b.transform.position.y, dz = a.transform.position.z - b.transform.position.z;
            return std::max(0.0, std::sqrt(dx * dx + dy * dy + dz * dz) - Nebula::CombatSystem::BoundingRadius(b));
        }
    }

    void EncounterDirector::UpdateStations(Nebula::Scene& scene, double time, double dt, Nebula::GameplaySystem& gameplay)
    {
        m_status.stationIndex = -1;
        m_status.serving = false;
        Nebula::Entity* player = scene.Find(m_status.playerId);
        if (!player || !player->active || !player->combat) return;
        for (size_t i = 0; i < m_stations.size(); ++i)
        {
            Station& s = m_stations[i];
            const Nebula::Entity* e = FindByName(scene, s.entity);
            if (!e || !e->active || (e->combat && e->combat->destroyed) || Gap(*player, *e) > s.radius) continue;
            m_status.stationIndex = int(i);
            if (!s.visited)
            {
                s.visited = true;
                if (!s.hail.empty()) Radio(s.entity, s.hail, time);
                int visited = 0;
                for (const Station& q : m_stations) visited += q.visited ? 1 : 0;
                if (profile) { ++profile->stationsVisited; profile->dirty = true; }
                if (visited >= 3) Achieve("grid", time);
                if (s.entity != m_protect) Score(gameplay, 50);
            }
            Nebula::CombatComponent& c = *player->combat;
            m_status.serving = Nebula::CombatSystem::Repair(*player, s.repair * dt) && s.repair > 0.0;
            if (s.energy > 0.0 && c.energy < c.energyMax) { c.energy = std::min(c.energyMax, c.energy + s.energy * dt); m_status.serving = true; }
            if (s.shield > 0.0 && c.shield < c.shieldMax) { c.shield = std::min(c.shieldMax, c.shield + s.shield * dt); m_status.serving = true; }
            if (s.rearm > 0.0)
            {
                // Cephane saniyede bir kez, tam sayı atım olarak yüklenir.
                if (std::floor(time) != std::floor(time - dt)) Nebula::CombatSystem::Rearm(*player, s.rearm);
                for (size_t w = 0; w < c.weapons.size() && w < c.states.size(); ++w)
                    if (c.weapons[w].ammo > 0 && c.states[w].ammo < c.weapons[w].ammo) m_status.serving = true;
            }
            if (player->vehicle)
            {
                double& fuel = player->vehicle->state.fuel;
                fuel = std::min(player->vehicle->spec.fuel, fuel + 0.04 * player->vehicle->spec.fuel * dt);
            }
            break;
        }
    }

    void EncounterDirector::UpdateDrones(Nebula::Scene& scene, double time)
    {
        if (m_droneTemplate.empty()) return;
        m_status.dronesMax = m_droneMax + (profile ? profile->DroneBonus() : 0);
        bool used[16] = {};
        int count = 0;
        for (const Nebula::Entity& e : scene.Entities())
            if (e.combat && e.combat->autonomy == Nebula::CombatAutonomy::Escort && Alive(e))
            {
                ++count;
                if (e.combat->formationSlot >= 0 && e.combat->formationSlot < 16) used[e.combat->formationSlot] = true;
            }
        m_status.drones = count;
        if (count >= m_status.dronesMax) { m_droneNext = -1.0; m_status.nextDroneIn = -1.0; return; }
        if (m_droneNext < 0.0) m_droneNext = time + (m_droneCounter == 0 ? 3.0 : m_droneInterval);
        m_status.nextDroneIn = std::max(0.0, m_droneNext - time);
        if (time < m_droneNext) return;
        m_droneNext = -1.0;
        const Nebula::Entity* tpl = FindByName(scene, m_droneTemplate);
        const Nebula::Entity* station = FindByName(scene, m_droneStation);
        if (!tpl || !station || !station->active || (station->combat && station->combat->destroyed)) return;
        const Nebula::EntityId stationId = station->id;
        const std::string player = m_player;
        Nebula::Entity* d = scene.Find(scene.Duplicate(tpl->id));
        station = scene.Find(stationId);
        if (!d || !station) return;
        int slot = 0;
        while (slot < 15 && used[slot]) ++slot;
        d->name = "Refakatçi " + std::to_string(++m_droneCounter);
        d->active = true;
        if (d->marker) d->marker->label = d->name;
        // Çıkış: istasyonun oyuncuya bakan yanından, istasyonun hızı + 6 m/s ile.
        double n[3] = { 0, 1, 0 };
        if (const Nebula::Entity* p = scene.Find(m_status.playerId))
        {
            n[0] = p->transform.position.x - station->transform.position.x; n[1] = p->transform.position.y - station->transform.position.y;
            n[2] = p->transform.position.z - station->transform.position.z;
            const double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (l > 1e-6) for (double& v : n) v /= l;
            d->transform.rotationDeg = p->transform.rotationDeg;
        }
        const double off = Nebula::CombatSystem::BoundingRadius(*station) + 6.0;
        d->transform.position = { station->transform.position.x + n[0] * off, station->transform.position.y + n[1] * off, station->transform.position.z + n[2] * off };
        if (d->rigidBody)
        {
            for (int k = 0; k < 3; ++k)
            {
                d->rigidBody->velocity[k] = (station->rigidBody ? station->rigidBody->velocity[k] : 0.0) + 6.0 * n[k];
                d->rigidBody->externalForce[k] = 0.0;
                d->rigidBody->simPosition[k] = 0.0;
            }
            d->rigidBody->simSynced = false;
        }
        if (d->vehicle) { d->vehicle->initialized = false; for (double& f : d->vehicle->appliedForce) f = 0.0; }
        if (d->combat)
        {
            d->combat->initialized = false;
            d->combat->autonomyTarget = player;
            d->combat->formationSlot = slot;
            for (double& f : d->combat->appliedForce) f = 0.0;
            if (profile) profile->ApplyToDrone(*d->combat);
        }
        static const char* lines[] = { "Fırlatıldı, düzene giriyorum.", "Bağlantı kuruldu, seni izliyorum.", "Silahlar hazır, kanattayım." };
        Radio(d->name, lines[m_droneCounter % 3], time);
    }

    void EncounterDirector::UpdateObjectives(Nebula::Scene& scene, double time, double dt, Nebula::GameplaySystem& gameplay)
    {
        m_status.objective = -1;
        for (size_t i = 0; i < m_objectives.size(); ++i)
        {
            Objective& o = m_objectives[i];
            if (o.done) continue;
            m_status.objective = int(i);
            const Nebula::Entity* player = scene.Find(m_status.playerId);
            const Nebula::Entity* target = FindByName(scene, o.target);
            bool complete = false;
            if (o.type == ObjectiveType::Kills) complete = o.progress >= o.count;
            else if (player && target)
            {
                if (o.type == ObjectiveType::Supply && !o.loaded)
                {
                    const Nebula::Entity* from = FindByName(scene, o.from);
                    if (from && Gap(*player, *from) < o.radius) { o.loaded = true; Radio(o.from, "Yük kilitlendi. Teslimat noktası: " + o.target + ".", time); }
                }
                else if (Gap(*player, *target) < o.radius)
                {
                    o.progress += dt;
                    complete = o.progress >= o.hold;
                }
                else if (o.type == ObjectiveType::Scan) o.progress = std::max(0.0, o.progress - 0.5 * dt);
            }
            if (!complete) return;
            o.done = true;
            Medal("HEDEF TAMAM", o.score, time, gameplay);
            if (!o.radio.empty()) Radio(o.target.empty() ? m_protect : o.target, o.radio, time);
            m_status.objective = i + 1 < m_objectives.size() ? int(i + 1) : -1;
            return;
        }
    }

    EncounterDirector::Wave EncounterDirector::EndlessWave(int number) const
    {
        Wave w;
        w.label = "Sonsuz nöbet: dalga " + std::to_string(number);
        w.delay = 8.0;
        const int n = number - int(m_waves.size());
        for (const EndlessRule& r : m_endless)
        {
            if (n < r.from || (n - r.from) % r.every != 0) continue;
            Spawn s = r.spawn;
            s.count = std::min(12, int(std::floor(r.base + r.growth * (n - r.from))));
            if (s.count > 0) w.spawns.push_back(std::move(s));
        }
        return w;
    }
}
