#pragma once

// Karşılaşma yöneticisi (savunma oyunlarının dalga düzeni): içerik bir JSON dosyasıdır (SceneEnvironment::encounter), kurallar
// burada. Dosya:
//   {
//     "protect": "ISS",                 korunan varlık (yok edilirse bölüm kaybedilir)
//     "player": "Muhafız",              oyuncu aracı (yok edilirse kaybedilir; boş: denetlenmez)
//     "seed": 7,                        dalgaların tohumu (belirlenimci)
//     "score": { "hunter": 150, "drone": 60, "disable": 0.5, "capture": 1.5, "protectPerMJ": -150, "waveBonus": 200 },
//     "waves": [
//       { "label": "Birinci dalga", "delay": 6,
//         "spawns": [ { "template": "Şablon Avcı", "count": 2, "lvlh": [0, -3500, 0], "jitter": 600, "closing": 4 } ] }
//     ]
//   }
// İsteğe bağlı alanlar (kurgu oyun kuralları):
//   "stations": [ { "entity": "ISS", "radius": 300, "repair": 60000, "energy": 10, "shield": 80000, "rearm": 0.1, "hail": "…" } ]
//       yarıçap içindeyken saniyede dayanım (J), enerji (EN), kalkan (J) ve cephane (oran) verir; hail: ilk yaklaşmada telsiz.
//   "drones": { "template": "Şablon Refakatçi", "station": "ISS", "interval": 20, "max": 2 }   dost dron doğuşu
//   "objectives": [ { "type": "reach|scan|supply|kills", "target": "Tiangong", "from": "ISS", "radius": 300, "hold": 6, "count": 5,
//       "label": "…", "score": 200, "radio": "…" } ]   sırayla etkin olur; hepsi bitmeden bölüm kazanılmaz
//   "endless": [ { "template": "Şablon Avcı", "every": 1, "from": 1, "base": 1, "growth": 0.5, "lvlh": [0, -3500, 0], "jitter": 900 } ]
//       yazılı dalgalar bitince sayısı artan dalgalar (bölüm oyuncu ya da istasyon yok olunca biter)
//   spawn "target": saldırı hedefini değiştirir (ör. oyuncu aracı).
// Seri: ComboWindow saniye içinde art arda imha; puan çarpanı 1 + 0,25 (n − 1), en çok 3.
// Doğuş: şablon varlık (sahnede etkin olmayan) çoğaltılır; konum korunan cismin LVLH çerçevesinde (radyal, yörünge boyunca,
// yörünge düzlemine dik; Clohessy & Wiltshire 1960 ekseni), jitter yarıçaplı kürede tohumlu dağılım. Hız: korunan cismin hızı
// + ω × göreli konum (ω = r × v / |r|², merkez cisme göre) — LVLH çerçevesinde başlangıçta duran nokta — ve isteğe bağlı
// hedefe doğru "closing" (m/s).
// Puan: yok edilen düşman şablon türüne göre (otonomi kipi), işlevsiz bırakılan ve yakalanan çarpanlarla; korunan cisme her
// MJ zarar (enkaz dahil) ceza. Bütün dalgalar bitip canlı düşman kalmayınca bölüm kazanılır.

#include "../../Engine/Combat/CombatSystem.h"
#include "../../Engine/Gameplay/GameplaySystem.h"
#include "../../Engine/Scene/Scene.h"
#include "PilotProfile.h"

#include <string>
#include <vector>

namespace NebulaApp
{
    class EncounterDirector
    {
    public:
        struct Spawn
        {
            std::string templateName;
            int count = 1;
            double lvlh[3] = { 0, 0, 0 };   // m: radyal, yörünge boyunca, dik
            double jitter = 0.0;            // m
            double closing = 0.0;           // m/s
            std::string target;             // boş: şablonunki
        };
        struct Station
        {
            std::string entity, hail;
            double radius = 300.0, repair = 0.0, energy = 0.0, shield = 0.0, rearm = 0.0;
            bool visited = false;
        };
        enum class ObjectiveType { Reach, Scan, Supply, Kills };
        struct Objective
        {
            ObjectiveType type = ObjectiveType::Reach;
            std::string target, from, label, radio;
            double radius = 300.0, hold = 0.0, progress = 0.0;   // hold: s
            int count = 1, score = 100;
            bool loaded = false, done = false;                   // loaded: ikmal yükü alındı
        };
        struct EndlessRule
        {
            Spawn spawn;
            int every = 1, from = 1;
            double base = 1.0, growth = 0.5;
        };
        // İmha / madalya bildirimi (HUD).
        struct Feed
        {
            std::string text, detail;
            int points = 0;
            double time = 0.0;
            bool medal = false;
            Nebula::WeaponKind weapon = Nebula::WeaponKind::Kinetic;
            // İmhanın yeri, korunan istasyona göre (m): istasyonla birlikte yörüngede kalır. hasAt yoksa çizilmez.
            bool hasAt = false;
            double at[3] = { 0, 0, 0 };
        };
        static constexpr double ComboWindow = 9.0;   // s

        struct Wave
        {
            std::string label;
            double delay = 5.0;             // s: önceki dalga temizlendikten (ilk dalga: başlangıçtan) sonra
            std::vector<Spawn> spawns;
        };
        struct Status
        {
            bool loaded = false;
            int wave = 0, waveCount = 0;    // wave: başlamış dalga sayısı
            int alive = 0;                  // canlı düşman
            double nextWaveIn = -1.0;       // s; −1: bekleyen dalga yok
            int score = 0, kills = 0, protectHits = 0;
            std::string banner;             // ekranda kısa ileti
            double bannerUntil = 0.0;
            bool won = false, lost = false;
            std::vector<Feed> feed;         // en yeni sonda (en çok 8)
            int combo = 0, bestCombo = 0;
            double comboUntil = 0.0, multiplier = 1.0;
            int stationIndex = -1;          // hizmet veren istasyon (stations dizini)
            bool serving = false;           // şu an bir şey yenileniyor
            int drones = 0, dronesMax = 0;
            double nextDroneIn = -1.0;
            std::string radio, radioFrom;   // telsiz iletisi
            double radioUntil = 0.0;
            int objective = -1;             // etkin hedef dizini; −1: yok ya da hepsi bitti
            bool endless = false;
            Nebula::EntityId bossId = Nebula::InvalidEntity;
            uint32_t radioCount = 0;        // yeni telsiz iletisi sayacı (ses)
            Nebula::EntityId protectedId = Nebula::InvalidEntity, playerId = Nebula::InvalidEntity;
        };

        void Reset();
        bool Load(const std::string& path, std::string* error);
        void Update(Nebula::Scene& scene, Nebula::CombatSystem& combat, Nebula::GameplaySystem& gameplay, double time);
        const Status& State() const { return m_status; }
        bool Loaded() const { return m_status.loaded; }
        const std::string& Path() const { return m_path; }
        const std::vector<Station>& Stations() const { return m_stations; }
        const std::vector<Objective>& Objectives() const { return m_objectives; }
        // Kalıcı ilerleme (yoksa bütün silahlar açık, yükseltmesiz). Update boyunca geçerli kalmalıdır.
        PilotProfile* profile = nullptr;

    private:
        void SpawnWave(Nebula::Scene& scene, const Wave& wave, double time);
        void Score(Nebula::GameplaySystem& gameplay, int points, bool reward = true);
        void Medal(const std::string& text, int points, double time, Nebula::GameplaySystem& gameplay);
        void Radio(const std::string& from, const std::string& text, double time);
        void Achieve(const char* id, double time);
        void Kill(const Nebula::Scene& scene, const Nebula::Entity& target, const Nebula::CombatSystem::Event& ev, int base, double time, Nebula::GameplaySystem& gameplay);
        void UpdateStations(Nebula::Scene& scene, double time, double dt, Nebula::GameplaySystem& gameplay);
        void UpdateDrones(Nebula::Scene& scene, double time);
        void UpdateObjectives(Nebula::Scene& scene, double time, double dt, Nebula::GameplaySystem& gameplay);
        Wave EndlessWave(int number) const;

        std::vector<Station> m_stations;
        std::vector<Objective> m_objectives;
        std::vector<EndlessRule> m_endless;
        std::string m_droneTemplate, m_droneStation;
        double m_droneInterval = 20.0, m_droneNext = -1.0;
        int m_droneMax = 0, m_droneCounter = 0;
        double m_lastTime = -1.0, m_waveDamageStart = 0.0;

        std::string m_path, m_protect, m_player;
        std::vector<Wave> m_waves;
        int m_scoreHunter = 150, m_scoreDrone = 60, m_scoreWave = 200;
        double m_scoreProtectPerMJ = -150.0, m_protectDamage = 0.0, m_protectPenalty = 0.0;
        double m_disableFactor = 0.5, m_captureFactor = 1.5;
        uint64_t m_seed = 7, m_rng = 7;
        Status m_status;
        double m_waitStart = -1.0;
        int m_spawnCounter = 0;
        bool m_started = false;
    };
}
