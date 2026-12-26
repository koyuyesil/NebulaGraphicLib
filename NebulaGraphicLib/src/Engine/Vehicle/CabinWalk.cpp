#include "CabinWalk.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace CabinWalk
    {
        namespace
        {
            bool Normalize(float v[3])
            {
                const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
                if (l < 1e-6f) return false;
                for (int k = 0; k < 3; ++k) v[k] /= l;
                return true;
            }

            // Göz hedefi: oturuyorsa koltuğun gözü, ayaktaysa zemin noktası + göz yüksekliği.
            void EyeGoal(const CabinComponent& c, float out[3])
            {
                if (c.seat >= 0 && c.seat < static_cast<int>(c.seats.size()))
                    for (int k = 0; k < 3; ++k) out[k] = c.seats[static_cast<size_t>(c.seat)].eye[k];
                else { out[0] = c.position[0]; out[1] = c.floor + c.eyeHeight; out[2] = c.position[1]; }
            }
        }

        void Axes(const CockpitComponent& ck, float right[3], float up[3], float forward[3])
        {
            for (int k = 0; k < 3; ++k) { forward[k] = ck.forward[k]; up[k] = ck.up[k]; }
            if (!Normalize(forward)) { forward[0] = 0.0f; forward[1] = 0.0f; forward[2] = -1.0f; }
            const float d = up[0] * forward[0] + up[1] * forward[1] + up[2] * forward[2];
            for (int k = 0; k < 3; ++k) up[k] -= d * forward[k];
            if (!Normalize(up))
            {
                // Yukarı ileriye koşut verilmiş: ileriye en dik gövde ekseninden kur.
                const int axis = std::fabs(forward[1]) < 0.9f ? 1 : 0;
                for (int k = 0; k < 3; ++k) up[k] = (k == axis ? 1.0f : 0.0f) - forward[axis] * forward[k];
                (void)Normalize(up);
            }
            right[0] = forward[1] * up[2] - forward[2] * up[1];
            right[1] = forward[2] * up[0] - forward[0] * up[2];
            right[2] = forward[0] * up[1] - forward[1] * up[0];
        }

        void ToBody(const CockpitComponent& ck, const float cabin[3], float body[3])
        {
            float r[3], u[3], f[3];
            Axes(ck, r, u, f);
            for (int k = 0; k < 3; ++k) body[k] = cabin[0] * r[k] + cabin[1] * u[k] + cabin[2] * f[k];
        }

        void Reset(CabinComponent& c)
        {
            c.seat = c.seats.empty() ? -1 : 0;
            c.velocity[0] = c.velocity[1] = 0.0f;
            c.position[0] = c.position[1] = 0.0f;
            if (!c.seats.empty()) { c.position[0] = c.seats[0].stand[0]; c.position[1] = c.seats[0].stand[1]; }
            EyeGoal(c, c.eye);
            c.initialized = true;
        }

        bool Walkable(const CabinComponent& c, float right, float forward)
        {
            for (const CabinArea& a : c.areas)
                if (right >= a.min[0] && right <= a.max[0] && forward >= a.min[1] && forward <= a.max[1]) return true;
            return false;
        }

        int SeatInReach(const CabinComponent& c)
        {
            if (c.seat >= 0) return -1;
            int best = -1;
            float nearest = UseReach;
            for (size_t i = 0; i < c.seats.size(); ++i)
            {
                const float dr = c.seats[i].stand[0] - c.position[0], df = c.seats[i].stand[1] - c.position[1];
                const float d = std::sqrt(dr * dr + df * df);
                if (d <= nearest) { nearest = d; best = static_cast<int>(i); }
            }
            return best;
        }

        bool Update(CabinComponent& c, const VehicleCommand& command, float dt)
        {
            if (!c.initialized) Reset(c);
            bool changed = false;
            if (command.cabinLights == 2) c.lightMode = (c.lightMode + 1) % static_cast<int>(CabinLightMode::Count);
            else if (command.cabinLights >= 10 && command.cabinLights < 10 + static_cast<int>(CabinLightMode::Count)) c.lightMode = command.cabinLights - 10;
            if (command.cabinUse && !c.areas.empty())
            {
                if (c.seat >= 0)
                {
                    const CabinSeat& s = c.seats[static_cast<size_t>(c.seat)];
                    c.position[0] = s.stand[0]; c.position[1] = s.stand[1];
                    c.velocity[0] = c.velocity[1] = 0.0f;
                    c.seat = -1;
                    changed = true;
                }
                else if (const int seat = SeatInReach(c); seat >= 0) { c.seat = seat; changed = true; }
            }
            const float h = std::clamp(dt, 0.0f, 0.1f);
            if (c.seat < 0)
            {
                float move[2] = { command.cabinMove[0], command.cabinMove[1] };
                const float l = std::sqrt(move[0] * move[0] + move[1] * move[1]);
                if (l > 1.0f) { move[0] /= l; move[1] /= l; }
                const float k = 1.0f - std::exp(-10.0f * h);
                for (int i = 0; i < 2; ++i)
                {
                    c.velocity[i] += (move[i] * WalkSpeed - c.velocity[i]) * k;
                    float next[2] = { c.position[0], c.position[1] };
                    next[i] += c.velocity[i] * h;
                    if (Walkable(c, next[0], next[1])) c.position[i] = next[i];
                    else c.velocity[i] = 0.0f;
                }
            }
            float goal[3];
            EyeGoal(c, goal);
            const float ease = 1.0f - std::exp(-9.0f * h);
            for (int i = 0; i < 3; ++i) c.eye[i] += (goal[i] - c.eye[i]) * ease;
            return changed;
        }

        void UpdateGame(CabinComponent& c, const VehicleCommand& command, double dt)
        {
            c.game.events = 0;
            bool playable = false;
            for (const CabinSeat& s : c.seats) playable = playable || s.consoleFovDeg > 0.0f;
            if (!playable) return;
            PaddleGame::Input in;
            in.present = AtConsole(c);
            if (in.present) { in.move = std::clamp(command.cabinPad, -1.0f, 1.0f); in.button = command.cabinButton; }
            c.game.Update(in, dt);
        }

        float CameraReach(const CabinComponent& c, const float from[3], const float back[3], float reach)
        {
            // Işının kutudan çıkışı (dilim yöntemi; Ericson 2005, §5.3.3).
            float t = std::max(0.0f, reach);
            for (int k = 0; k < 3; ++k)
            {
                if (from[k] <= c.roomMin[k] || from[k] >= c.roomMax[k]) return 0.0f;
                if (back[k] > 1e-6f) t = std::min(t, (c.roomMax[k] - from[k]) / back[k]);
                else if (back[k] < -1e-6f) t = std::min(t, (c.roomMin[k] - from[k]) / back[k]);
            }
            if (c.roomCorner > 0.0f)
                for (int i = 0; i < 4; ++i)
                {
                    const float sr = i & 1 ? 1.0f : -1.0f, su = i & 2 ? 1.0f : -1.0f;
                    const float gap = c.roomCorner - (sr * from[0] + su * from[1]), rate = sr * back[0] + su * back[1];
                    if (gap <= 0.0f) return 0.0f;
                    if (rate > 1e-6f) t = std::min(t, gap / rate);
                }
            return t;
        }
    }
}
