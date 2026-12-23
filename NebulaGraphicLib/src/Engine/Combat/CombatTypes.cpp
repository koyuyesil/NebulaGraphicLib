#include "CombatTypes.h"

namespace Nebula
{
    const char* WeaponKindName(WeaponKind kind)
    {
        switch (kind)
        {
        case WeaponKind::Kinetic: return "kinetic";
        case WeaponKind::Laser: return "laser";
        case WeaponKind::Interceptor: return "interceptor";
        case WeaponKind::Net: return "net";
        case WeaponKind::Railgun: return "railgun";
        case WeaponKind::Plasma: return "plasma";
        case WeaponKind::Swarm: return "swarm";
        case WeaponKind::Emp: return "emp";
        case WeaponKind::Nova: return "nova";
        default: return "kinetic";
        }
    }

    const char* WeaponKindLabel(WeaponKind kind)
    {
        switch (kind)
        {
        case WeaponKind::Kinetic: return "Kinetik top";
        case WeaponKind::Laser: return "Lazer";
        case WeaponKind::Interceptor: return "Güdümlü önleyici";
        case WeaponKind::Net: return "Ağ";
        case WeaponKind::Railgun: return "Railgun";
        case WeaponKind::Plasma: return "Plazma topu";
        case WeaponKind::Swarm: return "Enerji roketleri";
        case WeaponKind::Emp: return "EMP dalgası";
        case WeaponKind::Nova: return "Nova alanı";
        default: return "?";
        }
    }

    bool ParseWeaponKind(const std::string& text, WeaponKind& out)
    {
        for (int i = 0; i < static_cast<int>(WeaponKind::Count); ++i)
            if (text == WeaponKindName(static_cast<WeaponKind>(i))) { out = static_cast<WeaponKind>(i); return true; }
        return false;
    }

    void WeaponColor(WeaponKind kind, float c[3])
    {
        static const float table[static_cast<int>(WeaponKind::Count)][3] = { { 1.0f, 0.55f, 0.22f }, { 0.25f, 1.0f, 0.5f }, { 1.0f, 0.7f, 0.35f },
            { 0.6f, 0.9f, 1.0f }, { 0.35f, 0.65f, 1.0f }, { 0.35f, 1.0f, 0.75f }, { 1.0f, 0.35f, 0.75f }, { 0.3f, 0.75f, 1.0f }, { 0.75f, 0.35f, 1.0f } };
        const int i = static_cast<int>(kind);
        for (int k = 0; k < 3; ++k) c[k] = table[i >= 0 && i < static_cast<int>(WeaponKind::Count) ? i : 0][k];
    }

    double ShieldMultiplier(WeaponKind kind)
    {
        switch (kind)
        {
        case WeaponKind::Plasma: return 1.8;
        case WeaponKind::Nova: return 1.3;
        case WeaponKind::Laser: return 0.8;
        case WeaponKind::Railgun: return 0.7;
        default: return 1.0;
        }
    }

    double ShieldPierce(WeaponKind kind) { return kind == WeaponKind::Railgun ? 0.35 : 0.0; }

    const char* AbilityKindName(AbilityKind kind)
    {
        switch (kind)
        {
        case AbilityKind::Flare: return "flare";
        case AbilityKind::Smoke: return "smoke";
        case AbilityKind::Jammer: return "jammer";
        default: return "absorber";
        }
    }

    const char* AbilityKindLabel(AbilityKind kind)
    {
        switch (kind)
        {
        case AbilityKind::Absorber: return "Emici alan";
        case AbilityKind::Flare: return "Flare";
        case AbilityKind::Smoke: return "Sis perdesi";
        case AbilityKind::Jammer: return "Karıştırıcı";
        default: return "?";
        }
    }

    bool ParseAbilityKind(const std::string& text, AbilityKind& out)
    {
        for (int i = 0; i < AbilityCount; ++i)
            if (text == AbilityKindName(static_cast<AbilityKind>(i))) { out = static_cast<AbilityKind>(i); return true; }
        return false;
    }

    const char* CombatAutonomyName(CombatAutonomy mode)
    {
        switch (mode)
        {
        case CombatAutonomy::Hunter: return "hunter";
        case CombatAutonomy::Drone: return "drone";
        case CombatAutonomy::Escort: return "escort";
        default: return "none";
        }
    }

    bool ParseCombatAutonomy(const std::string& text, CombatAutonomy& out)
    {
        for (int i = 0; i < static_cast<int>(CombatAutonomy::Count); ++i)
            if (text == CombatAutonomyName(static_cast<CombatAutonomy>(i))) { out = static_cast<CombatAutonomy>(i); return true; }
        return false;
    }
}
