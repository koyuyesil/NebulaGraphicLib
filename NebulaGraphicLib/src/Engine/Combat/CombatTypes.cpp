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
        default: return "?";
        }
    }

    bool ParseWeaponKind(const std::string& text, WeaponKind& out)
    {
        for (int i = 0; i < static_cast<int>(WeaponKind::Count); ++i)
            if (text == WeaponKindName(static_cast<WeaponKind>(i))) { out = static_cast<WeaponKind>(i); return true; }
        return false;
    }

    const char* CombatAutonomyName(CombatAutonomy mode)
    {
        switch (mode)
        {
        case CombatAutonomy::Hunter: return "hunter";
        case CombatAutonomy::Drone: return "drone";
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
