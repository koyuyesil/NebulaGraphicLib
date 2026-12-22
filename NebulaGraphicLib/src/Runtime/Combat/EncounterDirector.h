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
// Doğuş: şablon varlık (sahnede etkin olmayan) çoğaltılır; konum korunan cismin LVLH çerçevesinde (radyal, yörünge boyunca,
// yörünge düzlemine dik; Clohessy & Wiltshire 1960 ekseni), jitter yarıçaplı kürede tohumlu dağılım. Hız: korunan cismin hızı
// + ω × göreli konum (ω = r × v / |r|², merkez cisme göre) — LVLH çerçevesinde başlangıçta duran nokta — ve isteğe bağlı
// hedefe doğru "closing" (m/s).
// Puan: yok edilen düşman şablon türüne göre (otonomi kipi), işlevsiz bırakılan ve yakalanan çarpanlarla; korunan cisme her
// MJ zarar (enkaz dahil) ceza. Bütün dalgalar bitip canlı düşman kalmayınca bölüm kazanılır.

#include "../../Engine/Combat/CombatSystem.h"
#include "../../Engine/Gameplay/GameplaySystem.h"
#include "../../Engine/Scene/Scene.h"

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
        };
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
            Nebula::EntityId protectedId = Nebula::InvalidEntity, playerId = Nebula::InvalidEntity;
        };

        void Reset();
        bool Load(const std::string& path, std::string* error);
        void Update(Nebula::Scene& scene, Nebula::CombatSystem& combat, Nebula::GameplaySystem& gameplay, double time);
        const Status& State() const { return m_status; }
        bool Loaded() const { return m_status.loaded; }
        const std::string& Path() const { return m_path; }

    private:
        void SpawnWave(Nebula::Scene& scene, const Wave& wave, double time);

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
