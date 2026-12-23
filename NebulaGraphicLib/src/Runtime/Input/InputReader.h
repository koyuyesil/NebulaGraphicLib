#pragma once

// Kare girdisi: betik klavyesi (sanal tuş kodları), gamepad (XInput) ve oyuncu kontrolü (kameraya göre hareket).

#include "../../Engine/Gameplay/GameplaySystem.h"
#include "../../Engine/Scripting/ScriptSystem.h"
#include "../Camera/OrbitCamera.h"

namespace NebulaApp
{
    class KeyboardPoller
    {
    public:
        // Klavye ve ilk XInput denetleyicisi. enabled = false: hiçbir girdi yok (pencere arkada veya metin kutusu odakta).
        void Poll(Nebula::ScriptInputState& out, bool enabled);

        // İlk denetleyicinin titreşim motorları [0, 1] (XInputSetState); değer değişmedikçe çağrı yapılmaz.
        void Vibrate(float low, float high);

    private:
        void PollGamepad(Nebula::ScriptInputState& out, bool enabled);
        bool m_previous[256] = {};
        bool m_padPrevious[16] = {};
        int m_vibration[2] = { 0, 0 };
        int m_padRetry = 0;          // bağlı değilken her karede sorgulamamak için (XInputGetState bağlı olmayan yuvada yavaştır)
    };

    // WASD / oklar + Boşluk (ImGui tuş durumu) ve varsa gamepad sol çubuk + A. Hareket yönü kameraya göre:
    // ileri = bakış yönünün yatay izdüşümü.
    Nebula::GameInput ReadPlayerInput(const OrbitCamera& camera, const Nebula::ScriptInputState* pad = nullptr);
}
