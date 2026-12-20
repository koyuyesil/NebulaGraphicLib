#include "RocketPlume.h"

#include <algorithm>
#include <cmath>

namespace Nebula::RocketPlume
{
    double AreaRatio(double mach, double gamma)
    {
        const double k = (gamma + 1.0) / (2.0 * (gamma - 1.0));
        return std::pow(2.0 / (gamma + 1.0) * (1.0 + 0.5 * (gamma - 1.0) * mach * mach), k) / mach;
    }

    double StagnationPressureRatio(double mach, double gamma)
    {
        return std::pow(1.0 + 0.5 * (gamma - 1.0) * mach * mach, gamma / (gamma - 1.0));
    }

    double SupersonicMach(double areaRatio, double gamma)
    {
        if (areaRatio <= 1.0) return 1.0;
        double lo = 1.0, hi = 100.0;   // A/A* süpersonik dalda Mach ile tekdüze artar: ikiye bölme
        for (int i = 0; i < 100; ++i)
        {
            const double mid = 0.5 * (lo + hi);
            (AreaRatio(mid, gamma) < areaRatio ? lo : hi) = mid;
        }
        return 0.5 * (lo + hi);
    }

    JetShape Compute(const Nozzle& n, double ambientPressure, double maxRadiusRatio)
    {
        JetShape s;
        const double g = n.gamma;
        s.exitMach = SupersonicMach(n.areaRatio, g);
        s.exitPressure = n.chamberPressure / StagnationPressureRatio(s.exitMach, g);
        const double throatRadius = n.exitRadius / std::sqrt(std::max(n.areaRatio, 1.0));
        const double maxRadius = n.exitRadius * maxRadiusRatio;
        if (ambientPressure <= 0.0 || n.chamberPressure <= 0.0)
        {
            s.jetMach = 0.0; s.jetRadius = maxRadius; s.cellSpacing = 0.0;
            return s;
        }
        const double ratio = std::max(n.chamberPressure / ambientPressure, 1.0 + 1e-9);
        s.jetMach = std::sqrt(2.0 / (g - 1.0) * (std::pow(ratio, (g - 1.0) / g) - 1.0));
        s.jetRadius = std::min(throatRadius * std::sqrt(AreaRatio(std::max(s.jetMach, 1.0), g)), maxRadius);
        s.cellSpacing = s.jetMach > 1.0 ? 1.306 * std::sqrt(s.jetMach * s.jetMach - 1.0) * 2.0 * s.jetRadius : 0.0;
        return s;
    }
}
