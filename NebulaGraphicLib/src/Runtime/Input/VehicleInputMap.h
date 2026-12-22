#pragma once

// İnsan girdi eşlemesi: klavye ve gamepad → VehicleCommand (ControlSource::Human). Tuşlar sabit tuş düzeninden
// (Engine/Control/KeyLayout; fiziksel tuş, klavye dilinden bağımsız); burada tuş kodu yazılmaz.
//   Gamepad: sağ tetik gaz, A tam itki, sol çubuk öteleme, sağ çubuk pitch/roll, LB/RB yaw, Y SAS, X ateş / kademe, B silah
// Hedef, yönelim kipleri, plan ve otonom yaklaşma PilotAssist::HandleInput'tadır; zaman hızlandırma SceneRuntime'dadır.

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
        // armed: araç silah taşıyor (ateş tuşu ateş eder); değilse ateş tuşu kademe ayırır.
        // hasMainEngine: ileri itki ana motoru yakar; yoksa ileri öteleme yapar.
        Nebula::VehicleCommand Read(const Nebula::ScriptInputState& keys, float dt, int currentMode, bool fine = false, bool armed = false,
            bool hasMainEngine = true);
    };
}
