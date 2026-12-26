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
        bool hasMainEngine, const Frame* frame)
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

        const Frame view = frame ? *frame : Frame{};
        const float* F = view.forward;
        const float* U = view.up;
        const float S[3] = { F[1] * U[2] - F[2] * U[1], F[2] * U[0] - F[0] * U[2], F[0] * U[1] - F[1] * U[0] };
        // Öteleme: sağ S, yukarı U, ileri F. Ters itici geri öteleme yapar (yavaşlama).
        float right = Act(k, GameAction::TranslateRight) - Act(k, GameAction::TranslateLeft);
        const float up = Act(k, GameAction::TranslateUp) - Act(k, GameAction::TranslateDown);
        float ahead = (forward && !hasMainEngine ? 1.0f : 0.0f) - Act(k, GameAction::Reverse);
        if (pad) { right += k.padAxes[PadLeftX]; ahead += k.padAxes[PadLeftY]; }
        for (int i = 0; i < 3; ++i) c.translate[i] = right * S[i] + up * U[i] + ahead * F[i];
        const float tl = std::sqrt(c.translate[0] * c.translate[0] + c.translate[1] * c.translate[1] + c.translate[2] * c.translate[2]);
        if (tl > 1.0f) for (float& t : c.translate) t /= tl;

        // Dönme (sağ el kuralı): burun yukarı +S, sola dönüş +U, sağa yatış +F.
        float pitch = Act(k, GameAction::NoseUp) - Act(k, GameAction::NoseDown);
        float side = Act(k, GameAction::RollRight) - Act(k, GameAction::RollLeft);   // A / D
        float twist = Act(k, GameAction::YawRight) - Act(k, GameAction::YawLeft);    // Q / E
        if (pad)
        {
            pitch -= k.padAxes[PadRightY];
            side += k.padAxes[PadRightX];
            twist += (k.padDown[PadRightShoulder] ? 1.0f : 0.0f) - (k.padDown[PadLeftShoulder] ? 1.0f : 0.0f);
        }
        if (invertPitch) pitch = -pitch;
        const float yawRight = view.steer ? side : twist, rollRight = view.steer ? twist : side;
        for (int i = 0; i < 3; ++i) c.rotate[i] = pitch * S[i] - yawRight * U[i] + rollRight * F[i];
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

    Nebula::VehicleCommand VehicleInputMap::ReadCabin(const Nebula::ScriptInputState& k, float headYawDeg, bool console)
    {
        Nebula::VehicleCommand c;
        if (console)
        {
            // Büyük ekrandaki oyun: W / S ya da ok tuşları raketi oynatır, Boşluk başlatır ve güçlü vurur.
            c.cabinPad = Act(k, GameAction::NoseDown) + Act(k, GameAction::TranslateUp) - Act(k, GameAction::NoseUp) - Act(k, GameAction::TranslateDown);
            if (k.padConnected) c.cabinPad += k.padAxes[PadLeftY];
            c.cabinPad = Clamp1(c.cabinPad);
            c.cabinButton = Nebula::KeyLayout::Down(k, GameAction::Fire) || (k.padConnected && k.padDown[PadA]);
            return c;
        }
        // Yürürken tuşlar uçuş düzenindeki yerlerinde kalır: W ileri, S geri, A sol, D sağ.
        float ahead = Act(k, GameAction::NoseDown) - Act(k, GameAction::NoseUp), side = Act(k, GameAction::RollRight) - Act(k, GameAction::RollLeft);
        if (k.padConnected) { ahead += k.padAxes[PadLeftY]; side += k.padAxes[PadLeftX]; }
        const float a = headYawDeg * 0.017453292519943295f, s = std::sin(a), n = std::cos(a);
        // Bakış (kabin: sağ, ileri) = (−sin a, cos a); başın sağı = (cos a, sin a).
        c.cabinMove[0] = Clamp1(side * n - ahead * s);
        c.cabinMove[1] = Clamp1(side * s + ahead * n);
        return c;
    }

    void VehicleInputMap::ReadCabinRequests(const Nebula::ScriptInputState& k, Nebula::VehicleCommand& c)
    {
        namespace KL = Nebula::KeyLayout;
        if (KL::Pressed(k, GameAction::CabinUse)) c.cabinUse = true;
        if (KL::Pressed(k, GameAction::CabinLights)) c.cabinLights = 2;
    }
}
