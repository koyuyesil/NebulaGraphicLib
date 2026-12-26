#include "Humanoid.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Nebula
{
    namespace
    {
        const char* const PartNames[static_cast<int>(BodyPart::Count)] = { "hips", "chest", "head", "upperarm_l", "upperarm_r", "forearm_l", "forearm_r",
            "hand_l", "hand_r", "thigh_l", "thigh_r", "shin_l", "shin_r", "foot_l", "foot_r", "handheld" };
    }
    const char* BodyPartName(BodyPart p) { return p >= BodyPart::Hips && p < BodyPart::Count ? PartNames[static_cast<int>(p)] : ""; }
    bool BodyPartFromName(const std::string& name, BodyPart& out)
    {
        for (int i = 0; i < static_cast<int>(BodyPart::Count); ++i)
            if (name == PartNames[i]) { out = static_cast<BodyPart>(i); return true; }
        return false;
    }

    namespace Humanoid
    {
        namespace
        {
            constexpr float Pi = 3.14159265358979f, Rad = Pi / 180.0f;
            float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
            float Mix(float a, float b, float t) { return a + (b - a) * t; }

            void RotX(float a, float m[9]) { const float c = std::cos(a), s = std::sin(a); const float r[9] = { 1, 0, 0, 0, c, -s, 0, s, c }; std::memcpy(m, r, sizeof r); }
            void RotY(float a, float m[9]) { const float c = std::cos(a), s = std::sin(a); const float r[9] = { c, 0, s, 0, 1, 0, -s, 0, c }; std::memcpy(m, r, sizeof r); }
            void Mul(const float a[9], const float b[9], float out[9])
            {
                float r[9];
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j) r[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
                std::memcpy(out, r, sizeof r);
            }
            // out = p.x + p.R · v
            void At(const Pose& p, float x, float y, float z, float out[3])
            {
                for (int k = 0; k < 3; ++k) out[k] = p.x[k] + p.R[k * 3] * x + p.R[k * 3 + 1] * y + p.R[k * 3 + 2] * z;
            }
            // Uzuv parçası: −Y kökten uca, ±Z bükülme yönünün dik bileşeni (diz için ön = −Z, dirsek için arka = +Z).
            void Limb(const float from[3], const float to[3], const float back[3], Pose& out)
            {
                float y[3] = { from[0] - to[0], from[1] - to[1], from[2] - to[2] };
                const float l = std::sqrt(Dot(y, y));
                if (l > 1e-6f) for (float& c : y) c /= l;
                else { y[0] = 0; y[1] = 1; y[2] = 0; }
                float z[3];
                const float d = Dot(back, y);
                for (int k = 0; k < 3; ++k) z[k] = back[k] - d * y[k];
                float n = std::sqrt(Dot(z, z));
                if (n < 1e-4f)
                {
                    const float alt[3] = { 0, y[1] > 0 ? 0.0f : 1.0f, 1 };
                    const float e = Dot(alt, y);
                    for (int k = 0; k < 3; ++k) z[k] = alt[k] - e * y[k];
                    n = std::max(1e-6f, std::sqrt(Dot(z, z)));
                }
                for (float& c : z) c /= n;
                const float x[3] = { y[1] * z[2] - y[2] * z[1], y[2] * z[0] - y[0] * z[2], y[0] * z[1] - y[1] * z[0] };
                for (int k = 0; k < 3; ++k) { out.R[k * 3] = x[k]; out.R[k * 3 + 1] = y[k]; out.R[k * 3 + 2] = z[k]; out.x[k] = from[k]; }
            }
        }

        float WalkCycle(float phase, float speed, float maxSpeed, float dt)
        {
            if (speed <= 0.0f || maxSpeed <= 0.0f || dt <= 0.0f) return phase;
            const float stride = StrideCycle * std::sqrt(std::clamp(speed / maxSpeed, 0.05f, 1.0f));
            const float p = phase + speed * dt / stride;
            return p - std::floor(p);
        }

        void FootPath(float phase, float stride, float& ahead, float& lift)
        {
            constexpr float Stance = 0.6f;
            const float u = phase - std::floor(phase), reach = 0.5f * Stance * stride;
            if (u < Stance) { ahead = reach * (1.0f - 2.0f * u / Stance); lift = 0.0f; return; }
            const float s = (u - Stance) / (1.0f - Stance);
            ahead = reach * (2.0f * s * s * (3.0f - 2.0f * s) - 1.0f);
            lift = 0.13f * stride * std::sin(Pi * s) * std::sin(Pi * s);
        }

        void SolveLimb(const float root[3], const float target[3], float upper, float lower, const float pole[3], float middle[3], float end[3])
        {
            float d[3] = { target[0] - root[0], target[1] - root[1], target[2] - root[2] };
            const float raw = std::sqrt(Dot(d, d));
            if (raw > 1e-6f) for (float& c : d) c /= raw;
            else { d[0] = 0; d[1] = -1; d[2] = 0; }
            const float l = std::clamp(raw, std::fabs(upper - lower) + 1e-3f, upper + lower - 1e-4f);
            // Kosinüs teoremi: orta eklemin kök–uç doğrusu üzerindeki izi a, doğrudan uzaklığı h.
            const float a = (upper * upper - lower * lower + l * l) / (2.0f * l);
            const float h = std::sqrt(std::max(0.0f, upper * upper - a * a));
            float p[3];
            const float along = Dot(pole, d);
            for (int k = 0; k < 3; ++k) p[k] = pole[k] - along * d[k];
            const float n = std::sqrt(Dot(p, p));
            for (int k = 0; k < 3; ++k)
            {
                middle[k] = root[k] + a * d[k] + (n > 1e-6f ? h * p[k] / n : 0.0f);
                end[k] = root[k] + l * d[k];
            }
        }

        void Solve(const Input& in, Skeleton& out)
        {
            auto& part = out.part;
            const float sit = std::clamp(in.sit, 0.0f, 1.0f), stand = 1.0f - sit;
            float side = in.travel[0], ahead = in.travel[1];
            const float pace = std::sqrt(side * side + ahead * ahead), w = std::min(1.0f, pace);
            if (pace > 1e-6f) { side /= pace; ahead /= pace; }
            const float walk = stand * std::min(1.0f, w / 0.15f);   // yavaşlarken ayaklar yan yana gelir
            const float stride = StrideCycle * std::sqrt(std::clamp(w, 0.05f, 1.0f));
            const float swing = 2.0f * Pi * in.phase;

            // Kalça: ayaktayken yürüyüşte alçalır, iki ayağın da bastığı anda en alçaktır (bacak boyu adıma yetsin); otururken gözden aşağı inilerek bulunur (gövde hafif öne eğik).
            const float lean = -(3.0f * walk * ahead + 8.0f * sit) * Rad;
            Pose& hips = part[static_cast<int>(BodyPart::Hips)];
            Pose& chest = part[static_cast<int>(BodyPart::Chest)];
            Pose& head = part[static_cast<int>(BodyPart::Head)];
            const float spine = Waist + NeckAboveWaist + EyeAboveNeck;
            const float c = std::cos(lean), s = std::sin(lean);
            const float seated[3] = { 0.0f, in.eyeHeight - spine * c - EyeAhead * s, -EyeAhead - spine * s + EyeAhead * c };
            const float upright[3] = { 0.012f * walk * std::sin(swing), HipHeight - walk * stride * (0.056f + 0.011f * std::cos(2.0f * swing - 0.2f * Pi)), 0.0f };
            for (int k = 0; k < 3; ++k) hips.x[k] = Mix(upright[k], seated[k], sit);
            float yaw[9], pitch[9];
            RotY(6.0f * Rad * walk * ahead * std::sin(swing), yaw);
            RotX(-5.0f * Rad * sit, pitch);
            Mul(yaw, pitch, hips.R);

            // Gövde: kalçaya ters burulur (omuzlar), nefesle 0,6° oynar.
            RotY(-5.0f * Rad * walk * ahead * std::sin(swing), yaw);
            RotX(lean + 0.6f * Rad * std::sin(in.breath), pitch);
            Mul(yaw, pitch, chest.R);
            for (int k = 0; k < 3; ++k) chest.x[k] = hips.x[k];
            chest.x[1] += Waist;

            // Baş: boyunda; sapma ve yunuslama gövdenin yönüne göre.
            At(chest, 0.0f, NeckAboveWaist, 0.0f, head.x);
            RotY(std::clamp(in.headYawDeg, -80.0f, 80.0f) * Rad, yaw);
            RotX(std::clamp(in.headPitchDeg, -50.0f, 50.0f) * Rad, pitch);
            Mul(yaw, pitch, head.R);

            for (int i = 0; i < 2; ++i)   // 0 sol, 1 sağ
            {
                const float sx = i == 0 ? -1.0f : 1.0f;
                const float phase = in.phase + (i == 0 ? 0.0f : 0.5f);
                // Bacak
                float hip[3], fwd, lift, knee[3], ankle[3];
                for (int k = 0; k < 3; ++k) hip[k] = hips.x[k] + hips.R[k * 3] * sx * HipHalf;
                FootPath(phase, stride, fwd, lift);
                const float standing[3] = { sx * 0.105f + side * fwd * walk, Ankle + lift * walk, -ahead * fwd * walk };
                const float sitting[3] = { sx * 0.15f, Ankle, hips.x[2] - 0.46f };
                float target[3];
                for (int k = 0; k < 3; ++k) target[k] = Mix(standing[k], sitting[k], sit);
                const float kneePole[3] = { sx * (0.08f + 0.10f * sit), 0.0f, -1.0f }, shinBack[3] = { 0.0f, 0.0f, 1.0f };
                SolveLimb(hip, target, Thigh, Shin, kneePole, knee, ankle);
                const float legBack[3] = { -kneePole[0], -sit, 1.0f };   // otururken uyluğun önü yukarı bakar
                Limb(hip, knee, legBack, part[static_cast<int>(BodyPart::ThighLeft) + i]);
                Limb(knee, ankle, shinBack, part[static_cast<int>(BodyPart::ShinLeft) + i]);
                Pose& foot = part[static_cast<int>(BodyPart::FootLeft) + i];
                RotY(-sx * 7.0f * Rad, yaw);
                RotX(-ahead * walk * 2.2f * lift / std::max(stride, 0.1f), pitch);   // salınımda burun aşağı
                Mul(yaw, pitch, foot.R);
                for (int k = 0; k < 3; ++k) foot.x[k] = ankle[k];

                // Kol: yürürken karşı bacakla birlikte sallanır; otururken verilen yere uzanır.
                float shoulder[3], elbow[3], wrist[3];
                At(chest, sx * ShoulderHalf, ShoulderAboveWaist, 0.0f, shoulder);
                const float armSwing = -0.30f * walk * std::sqrt(w) * std::cos(2.0f * Pi * phase);
                const float relaxed[3] = { shoulder[0] + sx * 0.075f, shoulder[1] - 0.505f + 0.05f * std::fabs(armSwing), shoulder[2] - 0.075f - 0.55f * armSwing * ahead };
                for (int k = 0; k < 3; ++k) target[k] = Mix(relaxed[k], in.handsSeated[i][k], sit);
                const float elbowPole[3] = { sx * 0.45f, -0.35f * sit, 1.0f };
                SolveLimb(shoulder, target, UpperArm, Forearm, elbowPole, elbow, wrist);
                Limb(shoulder, elbow, elbowPole, part[static_cast<int>(BodyPart::UpperArmLeft) + i]);
                Pose& forearm = part[static_cast<int>(BodyPart::ForearmLeft) + i];
                Limb(elbow, wrist, elbowPole, forearm);
                Pose& hand = part[static_cast<int>(BodyPart::HandLeft) + i];
                hand = forearm;
                for (int k = 0; k < 3; ++k) hand.x[k] = wrist[k];
                if (const float grip = std::clamp(in.grip, 0.0f, 1.0f) * sit; grip > 0.0f)
                {
                    // Parmaklar öne, başparmak yukarı. Yönler karıştırılıp yeniden dikleştirilir.
                    const float held[3] = { -sx * 0.12f, -0.30f, -0.95f }, down[3] = { 0.0f, -1.0f, 0.0f };
                    float tip[3], back[3];
                    for (int k = 0; k < 3; ++k)
                    {
                        tip[k] = wrist[k] + Mix(-forearm.R[k * 3 + 1], held[k], grip);
                        back[k] = Mix(forearm.R[k * 3 + 2], down[k], grip);
                    }
                    Limb(wrist, tip, back, hand);
                }
            }
            // Eldeki nesne: iki bileğin ortasının önünde, üst yüzü yüze eğik.
            Pose& held = part[static_cast<int>(BodyPart::Handheld)];
            const Pose& l = part[static_cast<int>(BodyPart::HandLeft)];
            const Pose& r = part[static_cast<int>(BodyPart::HandRight)];
            float a[3], b[3];
            At(l, 0.0f, -0.075f, -0.012f, a);
            At(r, 0.0f, -0.075f, -0.012f, b);
            for (int k = 0; k < 3; ++k) held.x[k] = 0.5f * (a[k] + b[k]);
            RotX(22.0f * Rad, held.R);
        }
    }
}
