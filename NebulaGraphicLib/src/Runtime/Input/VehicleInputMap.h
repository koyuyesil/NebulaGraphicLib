#pragma once

// İnsan girdi eşlemesi: klavye ve gamepad → VehicleCommand (ControlSource::Human). Tuş düzeni Ay Görevi betiğiyle aynı:
//   Shift / Ctrl gaz artır / azalt (0,6/s)   Z tam gaz   X motoru kes   Boşluk (basılı) tam itki   G kat ayır
//   W S A D öteleme (ileri, geri, sol, sağ)   R F öteleme yukarı / aşağı (burun yönü)
//   ↑ ↓ pitch   ← → roll   Q E yaw   (açısal hız ister: RCAH; Caps Lock hassas/kaba kumanda)
//   Gamepad: sağ tetik gaz, A tam itki, sol çubuk öteleme, sağ çubuk pitch/roll, LB/RB yaw, Y SAS aç/kapat
// Hedef (Tab), yönelim kipleri (T, 1–0), plan (P) ve otonom yaklaşma (O) PilotAssist::HandleInput'tadır; burada tekrar
// edilmez. Zaman hızlandırma (',' '.') SceneRuntime'dadır.

#include "../../Engine/Control/VehicleControl.h"
#include "../../Engine/Scripting/ScriptSystem.h"

namespace NebulaApp
{
    class VehicleInputMap
    {
    public:
        static constexpr float ThrottleRate = 0.6f;   // 1/s
        float throttleSetting = 0.0f;

        void Reset() { throttleSetting = 0.0f; }
        // currentMode: pilot yardımcısının kipi (gamepad Y düğmesi SAS'ı açıp kapatır).
        // fine: aracın şu anki kumanda ölçeği (Caps Lock değiştirir).
        Nebula::VehicleCommand Read(const Nebula::ScriptInputState& keys, float dt, int currentMode, bool fine = false);
    };
}
