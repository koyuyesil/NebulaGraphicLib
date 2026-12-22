#include "VehicleInputMap.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    namespace
    {
        constexpr int KeySpace = 0x20, KeyShift = 0x10, KeyControl = 0x11;
        constexpr int KeyLeft = 0x25, KeyUp = 0x26, KeyRight = 0x27, KeyDown = 0x28;
        constexpr int PadLeftX = 0, PadLeftY = 1, PadRightX = 2, PadRightY = 3, PadRightTrigger = 5;
        constexpr int PadA = 0, PadB = 1, PadX = 2, PadY = 3, PadLeftShoulder = 4, PadRightShoulder = 5;
        constexpr int KeyEnter = 0x0D;
        float Key(const Nebula::ScriptInputState& k, int vk) { return k.down[vk] ? 1.0f : 0.0f; }
        float Clamp1(float v) { return std::clamp(v, -1.0f, 1.0f); }
    }

    Nebula::VehicleCommand VehicleInputMap::Read(const Nebula::ScriptInputState& k, float dt, int currentMode, bool fine)
    {
        Nebula::VehicleCommand c;
        const bool pad = k.padConnected;
        if (k.down[KeyShift]) throttleSetting += ThrottleRate * dt;
        if (k.down[KeyControl]) throttleSetting -= ThrottleRate * dt;
        if (k.pressed['Z']) throttleSetting = 1.0f;
        if (k.pressed['X']) throttleSetting = 0.0f;
        throttleSetting = std::clamp(throttleSetting, 0.0f, 1.0f);
        float throttle = throttleSetting;
        if (k.down[KeySpace] || (pad && k.padDown[PadA])) throttle = 1.0f;
        if (pad) throttle = std::max(throttle, k.padAxes[PadRightTrigger]);
        c.throttle = throttle;

        // Öteleme (gövde): x sağ, y burun, z geri
        c.translate[0] = Key(k, 'D') - Key(k, 'A');
        c.translate[1] = Key(k, 'R') - Key(k, 'F');
        c.translate[2] = Key(k, 'S') - Key(k, 'W');
        if (pad) { c.translate[0] += k.padAxes[PadLeftX]; c.translate[2] -= k.padAxes[PadLeftY]; }
        const float tl = std::sqrt(c.translate[0] * c.translate[0] + c.translate[1] * c.translate[1] + c.translate[2] * c.translate[2]);
        if (tl > 1.0f) for (float& t : c.translate) t /= tl;

        // Dönme (gövde): x pitch (↑ burun öne), y yaw (Q sola), z roll (← burun sola)
        c.rotate[0] = Key(k, KeyDown) - Key(k, KeyUp);
        c.rotate[1] = Key(k, 'Q') - Key(k, 'E');
        c.rotate[2] = Key(k, KeyLeft) - Key(k, KeyRight);
        if (pad)
        {
            c.rotate[0] -= k.padAxes[PadRightY];
            c.rotate[2] -= k.padAxes[PadRightX];
            c.rotate[1] += (k.padDown[PadLeftShoulder] ? 1.0f : 0.0f) - (k.padDown[PadRightShoulder] ? 1.0f : 0.0f);
        }
        for (float& r : c.rotate) r = Clamp1(r);

        if (k.pressed['G']) c.separateStage = true;
        if (k.pressed[0x14]) c.fineControl = fine ? 0 : 1;   // Caps Lock
        if (pad && k.padPressed[PadY]) c.attitudeMode = currentMode == 0 ? 1 : 0;   // SAS: Manual ↔ Hold

        // Silahlar (CombatComponent taşıyan araç): Enter ateş (basılı), B silah değiştir, U nişan yardımı; gamepad X ateş, B değiştir.
        c.fire = k.down[KeyEnter] || (pad && k.padDown[PadX]);
        if (k.pressed['B'] || (pad && k.padPressed[PadB])) c.cycleWeapon = 1;
        if (k.pressed['U']) c.aimAssist = 2;
        return c;
    }
}
