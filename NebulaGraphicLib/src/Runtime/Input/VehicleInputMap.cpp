#include "VehicleInputMap.h"

#include "../../Engine/Control/KeyLayout.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    namespace
    {
        using Nebula::GameAction;
        constexpr int PadLeftX = 0, PadLeftY = 1, PadRightX = 2, PadRightY = 3, PadRightTrigger = 5;
        constexpr int PadA = 0, PadB = 1, PadX = 2, PadY = 3, PadLeftShoulder = 4, PadRightShoulder = 5;
        float Act(const Nebula::ScriptInputState& k, GameAction a) { return Nebula::KeyLayout::Down(k, a) ? 1.0f : 0.0f; }
        float Clamp1(float v) { return std::clamp(v, -1.0f, 1.0f); }
    }

    Nebula::VehicleCommand VehicleInputMap::Read(const Nebula::ScriptInputState& k, float dt, int currentMode, bool fine, bool armed,
        bool hasMainEngine)
    {
        namespace KL = Nebula::KeyLayout;
        Nebula::VehicleCommand c;
        const bool pad = k.padConnected;
        // Gaz: artır / azalt basılı tutunca kademeli (0,6/s); tam gaz, gazı kes.
        if (KL::Down(k, GameAction::ThrottleUp)) throttleSetting += ThrottleRate * dt;
        if (KL::Down(k, GameAction::ThrottleDown)) throttleSetting -= ThrottleRate * dt;
        if (KL::Pressed(k, GameAction::ThrottleFull)) throttleSetting = 1.0f;
        if (KL::Pressed(k, GameAction::ThrottleCut)) throttleSetting = 0.0f;
        throttleSetting = std::clamp(throttleSetting, 0.0f, 1.0f);
        float throttle = throttleSetting;
        // İleri itki: ana motorlu araçta ana motor tam itki, ana motoru olmayan araçta ileri öteleme.
        const bool forward = KL::Down(k, GameAction::Forward);
        if ((forward && hasMainEngine) || (pad && k.padDown[PadA])) throttle = 1.0f;
        if (pad) throttle = std::max(throttle, k.padAxes[PadRightTrigger]);
        c.throttle = throttle;

        // Öteleme (gövde): x sağ, y burun (yukarı), z geri. Ters itici geri öteleme yapar (yavaşlama).
        c.translate[0] = Act(k, GameAction::TranslateRight) - Act(k, GameAction::TranslateLeft);
        c.translate[1] = Act(k, GameAction::TranslateUp) - Act(k, GameAction::TranslateDown);
        c.translate[2] = Act(k, GameAction::Reverse) - (forward && !hasMainEngine ? 1.0f : 0.0f);
        if (pad) { c.translate[0] += k.padAxes[PadLeftX]; c.translate[2] -= k.padAxes[PadLeftY]; }
        const float tl = std::sqrt(c.translate[0] * c.translate[0] + c.translate[1] * c.translate[1] + c.translate[2] * c.translate[2]);
        if (tl > 1.0f) for (float& t : c.translate) t /= tl;

        // Dönme (gövde): x pitch, y yaw, z roll
        c.rotate[0] = Act(k, GameAction::NoseUp) - Act(k, GameAction::NoseDown);
        c.rotate[1] = Act(k, GameAction::YawLeft) - Act(k, GameAction::YawRight);
        c.rotate[2] = Act(k, GameAction::RollLeft) - Act(k, GameAction::RollRight);
        if (pad)
        {
            c.rotate[0] -= k.padAxes[PadRightY];
            c.rotate[2] -= k.padAxes[PadRightX];
            c.rotate[1] += (k.padDown[PadLeftShoulder] ? 1.0f : 0.0f) - (k.padDown[PadRightShoulder] ? 1.0f : 0.0f);
        }
        for (float& r : c.rotate) r = Clamp1(r);

        if (KL::Pressed(k, GameAction::FineControl)) c.fineControl = fine ? 0 : 1;
        if (pad && k.padPressed[PadY]) c.attitudeMode = currentMode == 0 ? 1 : 0;   // SAS: Manual ↔ Hold

        // Eylem tuşu: silahlı araçta ateş (basılı), silahsız araçta kademe ayırma.
        if (armed) c.fire = KL::Down(k, GameAction::Fire) || (pad && k.padDown[PadX]);
        else if (KL::Pressed(k, GameAction::Fire) || (pad && k.padPressed[PadX])) c.separateStage = true;
        if (KL::Pressed(k, GameAction::CycleWeapon) || (pad && k.padPressed[PadB])) c.cycleWeapon = 1;
        // Farenin ileri / geri yan düğmeleri (XBUTTON2 / XBUTTON1) de silah değiştirir.
        if (armed && k.pressed[0x06]) c.cycleWeapon = 1;
        if (KL::Pressed(k, GameAction::PreviousWeapon) || (armed && k.pressed[0x05])) c.cycleWeapon = -1;
        if (armed)
        {
            static const GameAction defense[4] = { GameAction::Absorber, GameAction::Flare, GameAction::Smoke, GameAction::Jammer };
            static const int padButton[4] = { 10, 11, 12, 13 };   // D-pad ↑ ↓ ← →
            for (int i = 0; i < 4; ++i)
                if (KL::Pressed(k, defense[i]) || (pad && k.padPressed[padButton[i]])) c.abilities |= 1u << i;
            if (KL::Pressed(k, GameAction::FlightAssist)) c.flightAssist = 2;
        }
        if (KL::Pressed(k, GameAction::AimAssist)) c.aimAssist = 2;
        return c;
    }
}
