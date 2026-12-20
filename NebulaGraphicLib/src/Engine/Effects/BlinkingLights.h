#pragma once

// Yanıp sönen ışıklar (seyir ışıkları, çarpışma önleme flaşı): LightComponent::blinkPeriod > 0 olan ışık, sahne saatine
// göre her dönemin başında blinkOn saniye yanar. Uçak seyir/çarpışma önleme ışıkları düzeni örnek alınır (FAA 14 CFR
// 25.1385–25.1401: sol kırmızı, sağ yeşil, beyaz flaş; flaş sıklığı dakikada 40–100). Belirlenimci: yalnız saate bağlı.

#include "../Scene/Scene.h"

#include <cmath>

namespace Nebula
{
    namespace BlinkingLights
    {
        inline void Update(Scene& scene, double time)
        {
            for (Entity& e : scene.Entities())
            {
                if (!e.light) continue;
                LightComponent& l = *e.light;
                if (l.blinkPeriod <= 0.0f) { l.lit = true; continue; }
                const double t = std::fmod(time + l.blinkPhase, double(l.blinkPeriod));
                l.lit = (t < 0.0 ? t + l.blinkPeriod : t) < l.blinkOn;
            }
        }
    }
}
