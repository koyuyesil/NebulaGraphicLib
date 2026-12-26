#include "CabinCrew.h"

#include "CabinWalk.h"
#include "VehicleController.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>

namespace Nebula
{
    namespace CabinCrew
    {
        namespace
        {
            constexpr float Rad = 0.017453292519943295f;
            const CabinSeat* SeatOf(const CabinComponent& c)
            {
                return c.seat >= 0 && c.seat < static_cast<int>(c.seats.size()) ? &c.seats[static_cast<size_t>(c.seat)] : nullptr;
            }
        }

        void Advance(CabinComponent& c, float dt)
        {
            const float h = std::clamp(dt, 0.0f, 0.1f);
            const CabinSeat* seat = SeatOf(c);
            CabinCrewState& s = c.crew;
            if (!s.initialized)
            {
                s = CabinCrewState{};
                s.sit = seat ? 1.0f : 0.0f;
                s.headingDeg = seat ? seat->yawDeg : c.headYawDeg;
                s.poseSeat = std::max(c.seat, 0);
                s.initialized = true;
            }
            if (seat) s.poseSeat = c.seat;
            s.sit += ((seat ? 1.0f : 0.0f) - s.sit) * (1.0f - std::exp(-7.0f * h));
            const float speed = std::sqrt(c.velocity[0] * c.velocity[0] + c.velocity[1] * c.velocity[1]);
            const float goal = seat ? seat->yawDeg : c.headYawDeg;
            const float off = std::remainder(goal - s.headingDeg, 360.0f);
            if (seat || speed > 0.15f || (!c.thirdPerson && std::fabs(off) > 45.0f)) s.turning = true;
            if (std::fabs(off) < 2.0f || (c.thirdPerson && !seat && speed <= 0.15f)) s.turning = false;
            if (s.turning) s.headingDeg = std::remainder(s.headingDeg + off * (1.0f - std::exp(-8.0f * h)), 360.0f);
            if (!seat) s.phase = Humanoid::WalkCycle(s.phase, speed, CabinWalk::WalkSpeed, h);
            s.breath = std::fmod(s.breath + 1.5f * h, 6.2831853f);   // ~14 nefes/dk
        }

        Stance MakeStance(const CabinComponent& c)
        {
            Stance out;
            const CabinCrewState& s = c.crew;
            const float a = s.headingDeg * Rad, sn = std::sin(a), cs = std::cos(a);   // ön = (−sin, cos), sağ = (cos, sin) (kabin: sağ, ileri)
            out.headingDeg = s.headingDeg;
            out.origin[0] = c.eye[0] + sn * Humanoid::EyeAhead;
            out.origin[1] = c.floor;
            out.origin[2] = c.eye[2] - cs * Humanoid::EyeAhead;
            Humanoid::Input& in = out.input;
            in.sit = s.sit;
            in.phase = s.phase;
            in.breath = s.breath;
            in.eyeHeight = c.eye[1] - c.floor;
            in.travel[0] = (c.velocity[0] * cs + c.velocity[1] * sn) / CabinWalk::WalkSpeed;
            in.travel[1] = (-c.velocity[0] * sn + c.velocity[1] * cs) / CabinWalk::WalkSpeed;
            // Kamera pilotun önüne dolaşınca baş omzun ötesine dönmez: 80°'den sonra öne geri gelir.
            const float look = std::remainder(c.headYawDeg - s.headingDeg, 360.0f), beyond = std::fabs(look) - 80.0f;
            const float follow = beyond <= 0.0f ? 1.0f : std::max(0.0f, 1.0f - beyond / 40.0f);
            in.headYawDeg = std::copysign(std::min(std::fabs(look), 80.0f), look) * follow;
            in.headPitchDeg = c.headPitchDeg * follow;
            if (s.poseSeat > 0)
            {
                // Kaptan koltuğunda eller kolçakta; oyunlu koltukta kumandada, ötekilerde dizlerde.
                const bool console = s.poseSeat < static_cast<int>(c.seats.size()) && c.seats[static_cast<size_t>(s.poseSeat)].consoleFovDeg > 0.0f;
                const float hip = in.eyeHeight - 0.66f;
                in.grip = console ? 1.0f : 0.0f;
                for (int i = 0; i < 2; ++i)
                {
                    const float sx = i == 0 ? -1.0f : 1.0f;
                    in.handsSeated[i][0] = sx * (console ? 0.105f : 0.17f);
                    in.handsSeated[i][1] = hip + (console ? 0.27f : 0.16f);
                    in.handsSeated[i][2] = console ? -0.27f : -0.32f;
                }
            }
            return out;
        }

        void Update(Scene& scene, float dt)
        {
            struct Crew { bool present = false, handheld = false; Humanoid::Skeleton bones; double R[9] = {}; double x[3] = {}; };
            std::unordered_map<std::string, Crew> crews;
            for (Entity& e : scene.Entities())
            {
                if (!e.crewPart) continue;
                auto it = crews.find(e.crewPart->vehicle);
                if (it == crews.end())
                {
                    Crew crew;
                    for (Entity& v : scene.Entities())
                    {
                        if (v.name != e.crewPart->vehicle || !v.cabin || !v.cockpit) continue;
                        CabinComponent& c = *v.cabin;
                        if (!c.initialized) CabinWalk::Reset(c);
                        Advance(c, dt);
                        const Stance st = MakeStance(c);
                        Humanoid::Solve(st.input, crew.bones);
                        crew.present = v.active;
                        const CabinSeat* seat = SeatOf(c);
                        crew.handheld = seat && seat->consoleFovDeg > 0.0f && c.crew.sit > 0.6f;
                        // Karakter → kabin → gövde → dünya. Karakterin sağı, yukarısı ve arkası gövde ekseninde:
                        float r[3], u[3], f[3], o[3];
                        CabinWalk::Axes(*v.cockpit, r, u, f);
                        CabinWalk::ToBody(*v.cockpit, st.origin, o);
                        const float a = st.headingDeg * Rad, sn = std::sin(a), cs = std::cos(a);
                        double body[9], V[9];
                        for (int k = 0; k < 3; ++k)
                        {
                            body[k * 3] = cs * r[k] + sn * f[k];
                            body[k * 3 + 1] = u[k];
                            body[k * 3 + 2] = sn * r[k] - cs * f[k];
                        }
                        RotationMatrix(v.transform, V);
                        for (int i = 0; i < 3; ++i)
                        {
                            for (int j = 0; j < 3; ++j) crew.R[i * 3 + j] = V[i * 3] * body[j] + V[i * 3 + 1] * body[3 + j] + V[i * 3 + 2] * body[6 + j];
                            crew.x[i] = V[i * 3] * o[0] + V[i * 3 + 1] * o[1] + V[i * 3 + 2] * o[2];
                        }
                        crew.x[0] += v.transform.position.x; crew.x[1] += v.transform.position.y; crew.x[2] += v.transform.position.z;
                        break;
                    }
                    it = crews.emplace(e.crewPart->vehicle, crew).first;
                }
                const Crew& crew = it->second;
                const BodyPart part = e.crewPart->part;
                bool visible = crew.present && (part != BodyPart::Handheld || crew.handheld);
                if (part == BodyPart::Head && visible)
                    for (const Entity& v : scene.Entities())
                        if (v.cabin && v.name == e.crewPart->vehicle) { visible = !v.cabin->headHidden; break; }
                if (e.meshRenderer) e.meshRenderer->visible = visible;
                if (!crew.present) continue;
                const Humanoid::Pose& p = crew.bones.part[static_cast<int>(part)];
                double R[9], x[3];
                for (int i = 0; i < 3; ++i)
                {
                    for (int j = 0; j < 3; ++j) R[i * 3 + j] = crew.R[i * 3] * p.R[j] + crew.R[i * 3 + 1] * p.R[3 + j] + crew.R[i * 3 + 2] * p.R[6 + j];
                    x[i] = crew.x[i] + crew.R[i * 3] * p.x[0] + crew.R[i * 3 + 1] * p.x[1] + crew.R[i * 3 + 2] * p.x[2];
                }
                e.transform.position = Geometry::DVec3{ x[0], x[1], x[2] };
                e.transform.rotationDeg = VehicleController::EulerZYX(R);
            }
        }
    }
}
