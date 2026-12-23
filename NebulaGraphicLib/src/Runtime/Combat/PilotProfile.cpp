#include "PilotProfile.h"

#include "../Core/Json.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    using Nebula::WeaponKind;

    const UpgradeInfo& PilotProfile::Info(Upgrade u)
    {
        static const UpgradeInfo table[UpgradeCount] = {
            { "weapons", "Silah gücü", "+%12 zarar", 5, 150 },
            { "energy", "Reaktör", "+%15 enerji ve yenilenme", 5, 120 },
            { "shield", "Kalkan üreteci", "+%20 kalkan, daha hızlı yenilenme", 5, 140 },
            { "hull", "Gövde zırhı", "+%15 dayanım", 5, 120 },
            { "drone-count", "Drone sayısı", "+1 refakatçi", 3, 260 },
            { "drone-armor", "Drone zırhı", "+%30 drone dayanımı", 4, 130 },
            { "drone-support", "Drone silahları", "+%25 drone zararı", 4, 150 },
        };
        return table[std::clamp(static_cast<int>(u), 0, UpgradeCount - 1)];
    }

    const std::vector<Achievement>& PilotProfile::Achievements()
    {
        static const std::vector<Achievement> list = {
            { "first-kill", "İlk temas", "İlk düşmanı imha et", 50 },
            { "combo-3", "Zincirleme", "Üçlü seri yap", 80 },
            { "combo-6", "Fırtına", "Altılı seri yap", 200 },
            { "kills-50", "Muhafız", "Toplam 50 imha", 200 },
            { "kills-200", "Yörünge ası", "Toplam 200 imha", 500 },
            { "boss", "Amiral avcısı", "Bir komuta gemisini imha et", 300 },
            { "untouched", "Dokunulmaz", "İstasyon zarar görmeden bir dalgayı bitir", 150 },
            { "grid", "Diplomat", "Bir görevde üç ayrı istasyona yanaş", 150 },
            { "endless-10", "Sönmeyen nöbet", "Sonsuz nöbette 10. dalgaya ulaş", 400 },
        };
        return list;
    }

    int PilotProfile::UnlockCost(WeaponKind kind)
    {
        switch (kind)
        {
        case WeaponKind::Emp: return 250;
        case WeaponKind::Railgun: return 350;
        case WeaponKind::Swarm: return 450;
        case WeaponKind::Nova: return 800;
        default: return 0;
        }
    }

    const char* PilotProfile::RankName(int rank)
    {
        static const char* names[] = { "Aday pilot", "Pilot", "Kıdemli pilot", "Kol lideri", "Filo subayı", "Filo komutanı", "Yörünge muhafızı", "Efsane" };
        return names[std::clamp(rank, 0, 7)];
    }

    int PilotProfile::XpForRank(int rank) { return rank <= 0 ? 0 : 400 * rank * (rank + 1) / 2; }

    PilotProfile::PilotProfile()
    {
        for (int i = 0; i < static_cast<int>(WeaponKind::Count); ++i) unlocked[i] = UnlockCost(static_cast<WeaponKind>(i)) == 0;
    }

    int PilotProfile::Rank() const
    {
        int r = 0;
        while (r < 7 && xp >= XpForRank(r + 1)) ++r;
        return r;
    }

    int PilotProfile::Cost(Upgrade u) const
    {
        const UpgradeInfo& i = Info(u);
        return Level(u) >= i.maxLevel ? -1 : i.baseCost * (Level(u) + 1);
    }

    bool PilotProfile::Buy(Upgrade u)
    {
        const int cost = Cost(u);
        if (cost < 0 || credits < cost) return false;
        credits -= cost;
        ++levels[static_cast<int>(u)];
        dirty = true;
        return true;
    }

    bool PilotProfile::Buy(WeaponKind kind)
    {
        bool& open = unlocked[static_cast<int>(kind)];
        const int cost = UnlockCost(kind);
        if (open || credits < cost) return false;
        credits -= cost;
        open = true;
        dirty = true;
        return true;
    }

    void PilotProfile::AddReward(int score)
    {
        if (score <= 0) return;
        xp += score;
        credits += std::max(1, score / 4);
        dirty = true;
    }

    bool PilotProfile::Has(const std::string& id) const { return std::find(achievements.begin(), achievements.end(), id) != achievements.end(); }

    bool PilotProfile::Unlock(const std::string& id)
    {
        if (Has(id)) return false;
        for (const Achievement& a : Achievements())
            if (id == a.id)
            {
                achievements.push_back(id);
                credits += a.credits;
                dirty = true;
                return true;
            }
        return false;
    }

    void PilotProfile::UnlockAll() { for (bool& b : unlocked) b = true; }

    void PilotProfile::ApplyTo(Nebula::CombatComponent& c)
    {
        if (!m_hasBase) { m_base = c; m_hasBase = true; }
        // Kalan oranlar ve atımlar (tür başına) korunur.
        const bool live = c.initialized;
        const double hull = c.hullMax > 0.0 ? c.hull / c.hullMax : 1.0, shield = c.shieldMax > 0.0 ? c.shield / c.shieldMax : 1.0;
        const double energy = c.energyMax > 0.0 ? c.energy / c.energyMax : 1.0;
        const WeaponKind selected = c.weapons.empty() ? WeaponKind::Kinetic : c.weapons[size_t(std::clamp(c.selected, 0, int(c.weapons.size()) - 1))].kind;
        const std::vector<Nebula::WeaponSpec> oldSpecs = c.weapons;
        const std::vector<Nebula::WeaponState> oldStates = c.states;
        c.weapons.clear();
        for (const Nebula::WeaponSpec& w : m_base.weapons)
            if (unlocked[static_cast<int>(w.kind)]) c.weapons.push_back(w);
        c.damageScale = 1.0 + 0.12 * Level(Upgrade::Weapons);
        c.energyMax = m_base.energyMax * (1.0 + 0.15 * Level(Upgrade::Energy));
        c.energyRegen = m_base.energyRegen * (1.0 + 0.15 * Level(Upgrade::Energy));
        c.shieldMax = m_base.shieldMax * (1.0 + 0.20 * Level(Upgrade::Shield));
        c.shieldRegen = m_base.shieldRegen * (1.0 + 0.25 * Level(Upgrade::Shield));
        c.hullMax = m_base.hullMax * (1.0 + 0.15 * Level(Upgrade::Hull));
        c.selected = 0;
        for (size_t i = 0; i < c.weapons.size(); ++i) if (c.weapons[i].kind == selected) c.selected = int(i);
        if (!live) return;
        c.hull = hull * c.hullMax; c.shield = shield * c.shieldMax; c.energy = energy * c.energyMax;
        c.states.assign(c.weapons.size(), Nebula::WeaponState{});
        for (size_t i = 0; i < c.weapons.size(); ++i)
        {
            c.states[i].ammo = c.weapons[i].ammo;
            for (size_t j = 0; j < oldSpecs.size() && j < oldStates.size(); ++j)
                if (oldSpecs[j].kind == c.weapons[i].kind) c.states[i] = oldStates[j];
        }
    }

    void PilotProfile::ApplyToDrone(Nebula::CombatComponent& d) const
    {
        const double armor = 1.0 + 0.30 * Level(Upgrade::DroneArmor);
        d.hullMax *= armor;
        d.shieldMax *= armor;
        d.damageScale = 1.0 + 0.25 * Level(Upgrade::DroneSupport);
    }

    bool PilotProfile::Load(const std::string& path)
    {
        Json j;
        if (!Json::LoadFile(path, j, nullptr) || !j.IsObject()) return false;
        *this = PilotProfile{};
        auto num = [&](const char* key) { return int(std::clamp(j[key].AsNumber(0.0), 0.0, 1.0e9)); };
        xp = num("xp"); credits = num("credits"); kills = num("kills"); bossKills = num("bossKills"); bestCombo = num("bestCombo");
        bestWave = num("bestWave"); stationsVisited = num("stationsVisited"); missions = num("missions");
        for (int i = 0; i < UpgradeCount; ++i)
            levels[i] = std::clamp(int(j["upgrades"][Info(static_cast<Upgrade>(i)).id].AsNumber(0.0)), 0, Info(static_cast<Upgrade>(i)).maxLevel);
        for (const Json& w : j["weapons"].Items())
        {
            WeaponKind kind;
            if (Nebula::ParseWeaponKind(w.AsString(std::string()), kind)) unlocked[static_cast<int>(kind)] = true;
        }
        for (const Json& a : j["achievements"].Items())
            for (const Achievement& known : Achievements())
                if (a.AsString(std::string()) == known.id && !Has(known.id)) achievements.push_back(known.id);
        dirty = false;
        return true;
    }

    bool PilotProfile::Save(const std::string& path)
    {
        Json j = Json::MakeObject();
        j.Set("format", "NebulaPilot 1");
        j.Set("xp", xp); j.Set("credits", credits); j.Set("kills", kills); j.Set("bossKills", bossKills); j.Set("bestCombo", bestCombo);
        j.Set("bestWave", bestWave); j.Set("stationsVisited", stationsVisited); j.Set("missions", missions);
        Json up = Json::MakeObject();
        for (int i = 0; i < UpgradeCount; ++i) up.Set(Info(static_cast<Upgrade>(i)).id, levels[i]);
        j.Set("upgrades", std::move(up));
        Json w = Json::MakeArray();
        for (int i = 0; i < static_cast<int>(WeaponKind::Count); ++i)
            if (unlocked[i]) w.Push(Nebula::WeaponKindName(static_cast<WeaponKind>(i)));
        j.Set("weapons", std::move(w));
        Json a = Json::MakeArray();
        for (const std::string& id : achievements) a.Push(id);
        j.Set("achievements", std::move(a));
        if (!j.SaveFile(path, nullptr)) return false;
        dirty = false;
        return true;
    }
}
