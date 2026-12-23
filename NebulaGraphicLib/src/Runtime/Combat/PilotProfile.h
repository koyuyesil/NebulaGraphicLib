#pragma once

// Pilot profili (savunma oyunlarının kalıcı ilerlemesi): deneyim ve rütbe, kredi, silah kilitleri, yükseltmeler, başarımlar,
// toplam sayaçlar. %APPDATA%/<Oyun>/pilot.json dosyasında tutulur (RunGame okur ve yazar). Yalnız CombatComponent'in başlangıç
// değerlerini ölçekler: savaş sistemi profilden habersizdir. Bütün sayılar oyun kuralıdır.

#include "../../Engine/Combat/CombatTypes.h"
#include "../../Engine/Scene/Scene.h"

#include <string>
#include <vector>

namespace NebulaApp
{
    enum class Upgrade : int { Weapons = 0, Energy, Shield, Hull, DroneCount, DroneArmor, DroneSupport, Count };

    struct UpgradeInfo
    {
        const char* id;        // dosyadaki anahtar
        const char* label;
        const char* effect;    // düzey başına etki
        int maxLevel;
        int baseCost;          // düzey n → n + 1: baseCost (n + 1)
    };

    struct Achievement
    {
        const char* id;
        const char* label;
        const char* text;
        int credits;
    };

    class PilotProfile
    {
    public:
        static constexpr int UpgradeCount = static_cast<int>(Upgrade::Count);
        static const UpgradeInfo& Info(Upgrade u);
        static const std::vector<Achievement>& Achievements();
        // Silahın açılma bedeli (kredi); 0: baştan açık.
        static int UnlockCost(Nebula::WeaponKind kind);
        static const char* RankName(int rank);
        static int XpForRank(int rank);          // rütbeye ulaşmak için toplam deneyim

        int xp = 0, credits = 0;
        int levels[UpgradeCount] = {};
        bool unlocked[static_cast<int>(Nebula::WeaponKind::Count)] = {};
        std::vector<std::string> achievements;
        int kills = 0, bossKills = 0, bestCombo = 0, bestWave = 0, stationsVisited = 0, missions = 0;
        bool dirty = false;                      // kaydedilmemiş değişiklik

        PilotProfile();
        int Rank() const;
        int Level(Upgrade u) const { return levels[static_cast<int>(u)]; }
        int Cost(Upgrade u) const;               // sonraki düzeyin bedeli; −1: en üst düzey
        bool Buy(Upgrade u);
        bool Buy(Nebula::WeaponKind kind);
        void AddReward(int score);               // puan → deneyim ve kredi
        bool Unlock(const std::string& achievement);   // ilk kez kazanıldıysa true (kredisi eklenir)
        bool Has(const std::string& achievement) const;
        void UnlockAll();                        // görüntü yakalama ve denemeler

        // Sahne başında oyuncu aracına uygular: kilitli silahlar çıkarılır, değerler ölçeklenir. Taban değerler bir kez saklanır;
        // hangarda yükseltme alınınca yeniden çağrılabilir (kalan oranlar korunur).
        void ApplyTo(Nebula::CombatComponent& player);
        void ApplyToDrone(Nebula::CombatComponent& drone) const;
        void ForgetBase() { m_hasBase = false; }
        int DroneBonus() const { return Level(Upgrade::DroneCount); }

        bool Load(const std::string& path);
        bool Save(const std::string& path);

    private:
        Nebula::CombatComponent m_base;
        bool m_hasBase = false;
    };
}
