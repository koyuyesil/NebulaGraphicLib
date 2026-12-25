#pragma once

// Kabin ışıkları (LightComponent::cyclePeriod > 0): renk tonu zamanla döner, h = t / dönem + faz (belirlenimci, yalnız saate bağlı).
// Kip, ışığın bağlı olduğu araçtan gelir (AppendageComponent::parent → CabinComponent::lightMode). HSV → RGB: Smith 1978,
// "Color Gamut Transform Pairs" (SIGGRAPH). Aynı varlığın lamba mesh'i (LED şerit) ışığın rengiyle yayar.
// Dayanım %30'un altındayken RGB kipinde ışıklar kırmızı nabız atar (kurgu alarm).

#include "../Scene/Scene.h"

#include <cmath>

namespace Nebula
{
    namespace CabinLights
    {
        // h, s, v ∈ [0, 1] → sRGB.
        inline void HsvToRgb(double h, double s, double v, float rgb[3])
        {
            h -= std::floor(h);
            const double x = h * 6.0;
            const int i = static_cast<int>(x) % 6;
            const double f = x - std::floor(x), p = v * (1.0 - s), q = v * (1.0 - s * f), t = v * (1.0 - s * (1.0 - f));
            const double table[6][3] = { { v, t, p }, { q, v, p }, { p, v, t }, { p, q, v }, { t, p, v }, { v, p, q } };
            for (int k = 0; k < 3; ++k) rgb[k] = static_cast<float>(table[i][k]);
        }

        inline const char* ModeName(int mode)
        {
            static const char* const names[] = { "RGB", "neon", "çalışma", "kapalı" };
            return mode >= 0 && mode < static_cast<int>(CabinLightMode::Count) ? names[mode] : "?";
        }

        inline void Update(Scene& scene, double time)
        {
            for (Entity& e : scene.Entities())
            {
                if (!e.active || !e.light || e.light->cyclePeriod <= 0.0f) continue;
                LightComponent& l = *e.light;
                int mode = 0;
                bool alarm = false, present = true;
                if (e.appendage)
                    for (const Entity& p : scene.Entities())
                    {
                        if (p.name != e.appendage->parent) continue;
                        present = p.active;
                        if (p.cabin) mode = p.cabin->lightMode;
                        alarm = p.combat && p.combat->initialized && p.combat->hull < 0.3 * p.combat->hullMax;
                        break;
                    }
                l.lit = present && mode != static_cast<int>(CabinLightMode::Off);
                if (e.meshRenderer) e.meshRenderer->visible = present;   // araç yok olunca şerit de kalkar
                if (!l.lit)
                {
                    if (e.meshRenderer) for (float& c : e.meshRenderer->material.emissive) c = 0.0f;
                    continue;
                }
                if (mode == static_cast<int>(CabinLightMode::Work)) { l.color[0] = 1.0f; l.color[1] = 0.93f; l.color[2] = 0.84f; }
                else if (alarm) HsvToRgb(0.0, 0.95, 0.35 + 0.65 * (0.5 + 0.5 * std::sin(time * 6.0)), l.color);
                else if (mode == static_cast<int>(CabinLightMode::Neon))
                    HsvToRgb(std::fmod(static_cast<double>(l.cyclePhase), 0.5) < 0.25 ? 0.53 : 0.86, 0.9, 1.0, l.color);   // camgöbeği / pembe
                else HsvToRgb(time / l.cyclePeriod + l.cyclePhase, 0.88, 1.0, l.color);
                if (e.meshRenderer)
                    for (int k = 0; k < 3; ++k) e.meshRenderer->material.emissive[k] = l.color[k];
            }
        }
    }
}
