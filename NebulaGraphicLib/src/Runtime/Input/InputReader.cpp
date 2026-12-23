#include "InputReader.h"

#include "imgui.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <Xinput.h>
#pragma comment(lib, "xinput.lib")
#endif

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    void KeyboardPoller::Poll(Nebula::ScriptInputState& out, bool enabled)
    {
        for (int vk = 1; vk < 256; ++vk)
        {
#if defined(_WIN32)
            const bool down = enabled && (GetAsyncKeyState(vk) & 0x8000) != 0;
#else
            const bool down = false;
            (void)enabled;
#endif
            out.down[vk] = down;
            out.pressed[vk] = down && !m_previous[vk];
            m_previous[vk] = down;
        }
        PollGamepad(out, enabled);
    }

    namespace
    {
        // Çubuk ölü bölgesi: dairesel; ölü bölge dışı [0, 1]'e yeniden ölçeklenir
        // (Microsoft, "Getting Started With XInput", Dead zone bölümü).
        void Stick(short rawX, short rawY, int deadZone, float& x, float& y)
        {
            const float fx = static_cast<float>(rawX), fy = static_cast<float>(rawY);
            const float magnitude = std::sqrt(fx * fx + fy * fy);
            if (magnitude <= static_cast<float>(deadZone)) { x = y = 0.0f; return; }
            const float scaled = std::min((magnitude - deadZone) / (32767.0f - deadZone), 1.0f);
            x = fx / magnitude * scaled;
            y = fy / magnitude * scaled;
        }
    }

    void KeyboardPoller::Vibrate(float low, float high)
    {
        const int l = int(std::clamp(low, 0.0f, 1.0f) * 32.0f), h = int(std::clamp(high, 0.0f, 1.0f) * 32.0f);
        if (l == m_vibration[0] && h == m_vibration[1]) return;
        m_vibration[0] = l; m_vibration[1] = h;
#if defined(_WIN32)
        if (m_padRetry > 0) return;   // denetleyici bağlı değil
        XINPUT_VIBRATION v{};
        v.wLeftMotorSpeed = WORD(std::min(65535, l * 2048));
        v.wRightMotorSpeed = WORD(std::min(65535, h * 2048));
        XInputSetState(0, &v);
#endif
    }

    void KeyboardPoller::PollGamepad(Nebula::ScriptInputState& out, bool enabled)
    {
        out.padConnected = false;
        std::fill(std::begin(out.padAxes), std::end(out.padAxes), 0.0f);
        bool down[16] = {};
#if defined(_WIN32)
        if (m_padRetry > 0) --m_padRetry;
        else
        {
            XINPUT_STATE state{};
            if (XInputGetState(0, &state) == ERROR_SUCCESS)
            {
                out.padConnected = true;
                if (enabled)
                {
                    const XINPUT_GAMEPAD& g = state.Gamepad;
                    Stick(g.sThumbLX, g.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE, out.padAxes[0], out.padAxes[1]);
                    Stick(g.sThumbRX, g.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE, out.padAxes[2], out.padAxes[3]);
                    auto trigger = [](BYTE v) {
                        return v <= XINPUT_GAMEPAD_TRIGGER_THRESHOLD ? 0.0f : (v - XINPUT_GAMEPAD_TRIGGER_THRESHOLD) / (255.0f - XINPUT_GAMEPAD_TRIGGER_THRESHOLD);
                    };
                    out.padAxes[4] = trigger(g.bLeftTrigger);
                    out.padAxes[5] = trigger(g.bRightTrigger);
                    // Düzen: NebulaScript.h Pad (A, B, X, Y, LB, RB, Back, Start, LS, RS, D-pad ↑ ↓ ← →)
                    static const WORD masks[14] = { XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
                        XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START,
                        XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB, XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN,
                        XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT };
                    for (int b = 0; b < 14; ++b) down[b] = (g.wButtons & masks[b]) != 0;
                }
            }
            else m_padRetry = 60;   // bağlı değil: ~1 s sonra yeniden dene
        }
#else
        (void)enabled;
#endif
        for (int b = 0; b < 16; ++b)
        {
            out.padDown[b] = down[b];
            out.padPressed[b] = down[b] && !m_padPrevious[b];
            m_padPrevious[b] = down[b];
        }
    }

    Nebula::GameInput ReadPlayerInput(const OrbitCamera& camera, const Nebula::ScriptInputState* pad)
    {
        Nebula::GameInput input;
        float forward = 0.0f, strafe = 0.0f;
        if (ImGui::IsKeyDown(ImGuiKey_W) || ImGui::IsKeyDown(ImGuiKey_UpArrow)) forward += 1.0f;
        if (ImGui::IsKeyDown(ImGuiKey_S) || ImGui::IsKeyDown(ImGuiKey_DownArrow)) forward -= 1.0f;
        if (ImGui::IsKeyDown(ImGuiKey_D) || ImGui::IsKeyDown(ImGuiKey_RightArrow)) strafe += 1.0f;
        if (ImGui::IsKeyDown(ImGuiKey_A) || ImGui::IsKeyDown(ImGuiKey_LeftArrow)) strafe -= 1.0f;
        if (pad && pad->padConnected)
        {
            forward += pad->padAxes[1];
            strafe += pad->padAxes[0];
        }
        Vec3 look = camera.Offset() * -1.0f;
        look.y = 0.0f;
        if (Length(look) < 1e-4f) look = { 0.0f, 0.0f, -1.0f };
        look = Normalize(look);
        const Vec3 side{ -look.z, 0.0f, look.x };
        input.moveX = look.x * forward + side.x * strafe;
        input.moveZ = look.z * forward + side.z * strafe;
        input.jumpPressed = ImGui::IsKeyPressed(ImGuiKey_Space, false) || (pad && pad->padPressed[0]);
        return input;
    }
}
