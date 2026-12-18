#include "VehicleDynamics.h"

#include <algorithm>
#include <cmath>

namespace Nebula::VehicleDynamics
{
    namespace
    {
        constexpr double G0 = 9.80665;          // m/s² (standart yerçekimi; Isp tanımı)
        constexpr float Deadzone = 0.05f;
        constexpr int SubSteps = 4;

        void QuatMul(const double a[4], const double b[4], double r[4])
        {
            r[0] = a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3];
            r[1] = a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2];
            r[2] = a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1];
            r[3] = a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0];
        }
        float Clamp1(float v) { return v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v); }
    }

    double StartFuel(const VehicleSpec& spec)
    {
        double f = spec.fuel;
        for (const StageSpec& s : spec.stages) f += s.fuel;
        return f;
    }

    VehicleState Initial(const VehicleSpec& spec, const double bodyToWorld[9])
    {
        VehicleState s;
        s.fuel = spec.fuel;
        s.stageFuel.resize(spec.stages.size());
        for (size_t i = 0; i < spec.stages.size(); ++i) s.stageFuel[i] = spec.stages[i].fuel;
        if (bodyToWorld) SetBodyToWorld(s, bodyToWorld);
        return s;
    }

    double TotalMass(const VehicleSpec& spec, const VehicleState& state)
    {
        double m = spec.dryMass + state.fuel + state.attachedMass;
        for (size_t i = state.firstAttached; i < spec.stages.size(); ++i) m += spec.stages[i].dryMass + state.stageFuel[i];
        return m;
    }

    double TotalFuel(const VehicleSpec& spec, const VehicleState& state)
    {
        double f = state.fuel;
        for (size_t i = state.firstAttached; i < spec.stages.size(); ++i) f += state.stageFuel[i];
        return f;
    }

    double DeltaV(const VehicleSpec& spec, const VehicleState& state)
    {
        // Ardışık katlar: her kat yanarken üstündeki her şeyi taşır, sonra kuru kütlesiyle bırakılır.
        double dv = 0.0;
        double above = spec.dryMass + state.fuel;
        for (size_t i = spec.stages.size(); i-- > static_cast<size_t>(state.firstAttached);)
        {
            const StageSpec& st = spec.stages[i];
            const double m0 = above + st.dryMass + state.stageFuel[i];
            if (state.stageFuel[i] > 0.0 && st.isp > 0.0) dv += st.isp * G0 * std::log(m0 / (m0 - state.stageFuel[i]));
            above = m0;
        }
        if (state.fuel > 0.0 && spec.isp > 0.0) dv += spec.isp * G0 * std::log((spec.dryMass + state.fuel) / spec.dryMass);
        return dv;
    }

    namespace
    {
        // Etkin zincir: [firstAttached, last]; last ilk paralel olmayan kat (ya da son kat).
        int ChainEnd(const VehicleSpec& spec, const VehicleState& state)
        {
            const int n = static_cast<int>(spec.stages.size());
            int i = state.firstAttached;
            if (i >= n) return -1;
            while (i + 1 < n && spec.stages[i].parallel) ++i;
            return i;
        }
        double StageFuel(const VehicleState& state, int i)
        {
            return i < static_cast<int>(state.stageFuel.size()) ? state.stageFuel[i] : 0.0;
        }
        // Katın itkisi dış basınçta (Sutton & Biblarz Denk. 3-21), boşken 0.
        // Katın boşluk itkisi şimdiki yakıtta (azalan itkili katta yanan kütle oranına doğrusal).
        double VacuumThrust(const StageSpec& st, double fuel)
        {
            if (st.thrustEnd <= 0.0 || st.fuel <= 0.0) return st.thrust;
            const double burned = std::clamp(1.0 - fuel / st.fuel, 0.0, 1.0);
            return st.thrust + (st.thrustEnd - st.thrust) * burned;
        }
        double StageThrust(const StageSpec& st, double fuel, double pa)
        {
            if (fuel <= 0.0 || st.thrust <= 0.0) return 0.0;
            const double vac = VacuumThrust(st, fuel);
            if (st.seaLevelThrust <= 0.0) return vac;
            const double exitArea = (st.thrust - st.seaLevelThrust) / 101325.0;
            return std::max(0.0, vac - pa * exitArea);
        }
    }

    int SustainerStage(const VehicleSpec& spec, const VehicleState& state) { return ChainEnd(spec, state); }

    double EngineThrust(const VehicleSpec& spec, const VehicleState& state, double ambientPressure)
    {
        const int last = ChainEnd(spec, state);
        if (last < 0) return state.fuel > 0.0 ? spec.thrust : 0.0;
        double f = 0.0;
        for (int i = state.firstAttached; i <= last; ++i) f += StageThrust(spec.stages[i], StageFuel(state, i), ambientPressure);
        return f;
    }

    double EngineMassFlow(const VehicleSpec& spec, const VehicleState& state)
    {
        const int last = ChainEnd(spec, state);
        if (last < 0) return state.fuel > 0.0 && spec.isp > 0.0 ? spec.thrust / (spec.isp * G0) : 0.0;
        double m = 0.0;
        for (int i = state.firstAttached; i <= last; ++i)
        {
            const StageSpec& st = spec.stages[i];
            if (StageFuel(state, i) > 0.0 && st.isp > 0.0) m += VacuumThrust(st, StageFuel(state, i)) / (st.isp * G0);
        }
        return m;
    }

    double MainAccel(const VehicleSpec& spec, const VehicleState& state)
    {
        VehicleState s = state;
        while (s.firstAttached < static_cast<int>(spec.stages.size()) && s.stageFuel[s.firstAttached] <= 0.0
               && spec.stages[s.firstAttached].thrust > 0.0) ++s.firstAttached;
        return EngineThrust(spec, s) / TotalMass(spec, s);
    }

    double ControlTorque(const VehicleSpec& spec, const VehicleState& state)
    {
        double t = spec.maxTorque;
        for (size_t i = state.firstAttached; i < spec.stages.size(); ++i) t += spec.stages[i].controlTorque;
        return t;
    }

    void Inertia(const VehicleSpec& spec, const VehicleState& state, double inertia[3])
    {
        const double m = TotalMass(spec, state) - state.attachedMass;
        double h = spec.height;
        for (size_t i = state.firstAttached; i < spec.stages.size(); ++i) h += spec.stages[i].length;
        const double r = spec.radius;
        inertia[0] = inertia[2] = m * (3.0 * r * r + h * h) / 12.0;
        inertia[1] = m * r * r / 2.0;
        for (int k = 0; k < 3; ++k) inertia[k] += state.attachedInertia[k];
    }

    void BodyToWorld(const VehicleState& state, double m[9])
    {
        const double w = state.q[0], x = state.q[1], y = state.q[2], z = state.q[3];
        m[0] = 1 - 2 * (y * y + z * z); m[1] = 2 * (x * y - w * z);     m[2] = 2 * (x * z + w * y);
        m[3] = 2 * (x * y + w * z);     m[4] = 1 - 2 * (x * x + z * z); m[5] = 2 * (y * z - w * x);
        m[6] = 2 * (x * z - w * y);     m[7] = 2 * (y * z + w * x);     m[8] = 1 - 2 * (x * x + y * y);
    }

    void SetBodyToWorld(VehicleState& state, const double m[9])
    {
        // Dönme matrisinden kuaterniyon (Shepperd 1978): sayısal olarak en büyük köşegen terimiyle.
        const double tr = m[0] + m[4] + m[8];
        double q[4];
        if (tr > 0.0)
        {
            const double s = std::sqrt(tr + 1.0) * 2.0;
            q[0] = 0.25 * s; q[1] = (m[7] - m[5]) / s; q[2] = (m[2] - m[6]) / s; q[3] = (m[3] - m[1]) / s;
        }
        else if (m[0] > m[4] && m[0] > m[8])
        {
            const double s = std::sqrt(1.0 + m[0] - m[4] - m[8]) * 2.0;
            q[0] = (m[7] - m[5]) / s; q[1] = 0.25 * s; q[2] = (m[1] + m[3]) / s; q[3] = (m[2] + m[6]) / s;
        }
        else if (m[4] > m[8])
        {
            const double s = std::sqrt(1.0 + m[4] - m[0] - m[8]) * 2.0;
            q[0] = (m[2] - m[6]) / s; q[1] = (m[1] + m[3]) / s; q[2] = 0.25 * s; q[3] = (m[5] + m[7]) / s;
        }
        else
        {
            const double s = std::sqrt(1.0 + m[8] - m[0] - m[4]) * 2.0;
            q[0] = (m[3] - m[1]) / s; q[1] = (m[2] + m[6]) / s; q[2] = (m[5] + m[7]) / s; q[3] = 0.25 * s;
        }
        const double n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        for (int k = 0; k < 4; ++k) state.q[k] = q[k] / n;
    }

    int Separate(const VehicleSpec& spec, VehicleState& state, int* count)
    {
        if (count) *count = 0;
        const int n = static_cast<int>(spec.stages.size());
        if (state.firstAttached >= n) return -1;
        const int first = state.firstAttached;
        int k = 1;
        while (spec.stages[first + k - 1].withNext && first + k < n) ++k;
        state.firstAttached += k;
        if (count) *count = k;
        return first;
    }

    VehicleStepResult Step(const VehicleSpec& spec, VehicleState& state, const VehicleCommand& command,
        const double* autoTorque, double dt, bool infiniteFuel, double ambientPressure)
    {
        VehicleStepResult out;
        if (state.stageFuel.size() != spec.stages.size()) state.stageFuel.resize(spec.stages.size(), 0.0);
        if (dt <= 0.0) return out;
        if (command.separateStage) out.separated = Separate(spec, state, &out.separatedCount);

        float throttle = std::clamp(command.throttle, 0.0f, 1.0f);
        float translate[3], u[3];
        for (int k = 0; k < 3; ++k) { translate[k] = Clamp1(command.translate[k]); u[k] = Clamp1(command.rotate[k]); }
        const double tl = std::sqrt(double(translate[0]) * translate[0] + double(translate[1]) * translate[1] + double(translate[2]) * translate[2]);
        if (tl > 1.0) for (float& t : translate) t = float(t / tl);

        // Otomatik yönelim: elle girilmeyen eksenlerde sürekli komut PWPF darbelerine (açık/kapalı RCS) çevrilir.
        if (autoTorque)
        {
            const Pwpf::Settings settings;
            for (int k = 0; k < 3; ++k)
            {
                const int pulse = Pwpf::Step(settings, state.pwpf[k], autoTorque[k], dt);
                if (std::fabs(u[k]) < Deadzone) u[k] = float(pulse);
            }
        }
        if (state.fuel <= 0.0 && !infiniteFuel)
        {
            // Aracın kendi yakıtı bitince RCS çalışmaz; katın motoru kendi yakıtıyla çalışabilir.
            translate[0] = translate[1] = translate[2] = 0.0f;
            u[0] = u[1] = u[2] = 0.0f;
        }
        float rcsLoad = std::fabs(u[0]) + std::fabs(u[1]) + std::fabs(u[2]);

        // ---- Dönme: Euler denklemi, alt adımlarla ----
        double inertia[3];
        Inertia(spec, state, inertia);
        const double torque = ControlTorque(spec, state);
        const double h = dt / SubSteps;
        for (int s = 0; s < SubSteps; ++s)
        {
            const double* w = state.omega;
            const double L[3] = { inertia[0] * w[0], inertia[1] * w[1], inertia[2] * w[2] };
            const double gyro[3] = { w[1] * L[2] - w[2] * L[1], w[2] * L[0] - w[0] * L[2], w[0] * L[1] - w[1] * L[0] };
            for (int k = 0; k < 3; ++k) state.omega[k] += h * (u[k] * torque - gyro[k]) / inertia[k];
            const double wx = state.omega[0], wy = state.omega[1], wz = state.omega[2];
            const double rate = std::sqrt(wx * wx + wy * wy + wz * wz);
            if (rate > 0.0)
            {
                const double half = 0.5 * rate * h, sn = std::sin(half) / rate;
                const double dq[4] = { std::cos(half), wx * sn, wy * sn, wz * sn };
                double r[4];
                QuatMul(state.q, dq, r);
                const double n = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3]);
                for (int k = 0; k < 4; ++k) state.q[k] = r[k] / n;
            }
        }

        // ---- İtki ve yakıt ----
        const int nStages = static_cast<int>(spec.stages.size());
        const double engine = EngineThrust(spec, state, ambientPressure);
        const double mainThrust = throttle * engine;
        const double tt = spec.translateThrust;
        double R[9];
        BodyToWorld(state, R);
        const double fb[3] = { translate[0] * tt, mainThrust + translate[1] * tt, translate[2] * tt };
        for (int i = 0; i < 3; ++i) out.force[i] = R[i * 3] * fb[0] + R[i * 3 + 1] * fb[1] + R[i * 3 + 2] * fb[2];
        {
            const int last = ChainEnd(spec, state);
            if (last >= 0)
            {
                // Her etkin motor kendi yakıtını boşluk itkisinin kütle akışıyla harcar. Sonsuz yakıt (geliştirici modu) katları
                // kapsamaz: katların yanma süresi, kütle azalışı ve ayrılma anları uçuşun kendisidir (fırlatma aracı).
                for (int i = state.firstAttached; i <= last; ++i)
                {
                    const StageSpec& st = spec.stages[i];
                    if (st.thrust <= 0.0 || st.isp <= 0.0 || state.stageFuel[i] <= 0.0) continue;
                    state.stageFuel[i] = std::max(0.0, state.stageFuel[i] - throttle * VacuumThrust(st, state.stageFuel[i]) / (st.isp * G0) * dt);
                }
            }
            else if (!infiniteFuel) state.fuel -= mainThrust / (spec.isp * G0) * dt;
        }
        if (!infiniteFuel)
        {
            const double rcsThrust = std::sqrt(double(translate[0]) * translate[0] + double(translate[1]) * translate[1]
                + double(translate[2]) * translate[2]) * tt + rcsLoad * 2.0 * spec.rcsThruster;
            state.fuel -= rcsThrust / (spec.rcsIsp * G0) * dt;
            if (state.fuel < 0.0) state.fuel = 0.0;
        }
        if (spec.autoStage && out.separated < 0 && state.firstAttached < nStages && state.stageFuel[state.firstAttached] <= 0.0)
            out.separated = Separate(spec, state, &out.separatedCount);

        state.throttle = engine > 0.0 ? throttle : 0.0f;
        state.rcsLoad = rcsLoad;
        for (int k = 0; k < 3; ++k) { state.translate[k] = translate[k]; state.rotate[k] = u[k]; }
        return out;
    }
}
