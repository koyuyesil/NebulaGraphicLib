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

    namespace
    {
        // Yönlendirilebilir motoru olmayan bağlı katların soyut denetim torku.
        double StageTorque(const VehicleSpec& spec, const VehicleState& state)
        {
            double t = 0.0;
            for (size_t i = state.firstAttached; i < spec.stages.size(); ++i)
                if (spec.stages[i].engines.empty()) t += spec.stages[i].controlTorque;
            return t;
        }
    }

    void CenterOfMass(const VehicleSpec& spec, const VehicleState& state, double c[3])
    {
        // Parçacık sisteminin kütle merkezi Σ mᵢ rᵢ / Σ mᵢ (Goldstein §1.2); araç (ve kenetli yük) kökende.
        double m = spec.dryMass + state.fuel + state.attachedMass;
        double s[3] = { 0, 0, 0 };
        for (size_t i = state.firstAttached; i < spec.stages.size(); ++i)
        {
            const StageSpec& st = spec.stages[i];
            const double mi = st.dryMass + StageFuel(state, int(i));
            s[0] += mi * st.side[0]; s[1] -= mi * st.offset; s[2] += mi * st.side[1];
            m += mi;
        }
        for (int k = 0; k < 3; ++k) c[k] = m > 0.0 ? s[k] / m : 0.0;
    }

    void GimbalEngines(const VehicleSpec& spec, const VehicleState& state, double ambientPressure, float throttle,
        std::vector<Actuators::GimbalEngine>& engines, std::vector<std::pair<int, int>>* owner)
    {
        engines.clear();
        if (owner) owner->clear();
        const int last = ChainEnd(spec, state);
        if (last < 0) return;
        double cm[3];
        CenterOfMass(spec, state, cm);
        const double g = throttle > 0.0f ? throttle : 1.0;
        for (int i = state.firstAttached; i <= last; ++i)
        {
            const StageSpec& st = spec.stages[i];
            const double thrust = StageThrust(st, StageFuel(state, i), ambientPressure);
            if (st.engines.empty() || thrust <= 0.0) continue;
            for (size_t j = 0; j < st.engines.size(); ++j)
            {
                const EngineMount& em = st.engines[j];
                Actuators::GimbalEngine e;
                e.position[0] = st.side[0] + em.position[0] - cm[0];
                e.position[1] = -st.offset + em.position[1] - cm[1];
                e.position[2] = st.side[1] + em.position[2] - cm[2];
                e.maxAngle[0] = em.maxAngle[0]; e.maxAngle[1] = em.maxAngle[1];
                e.thrust = g * thrust / double(st.engines.size());
                engines.push_back(e);
                if (owner) owner->push_back({ i, int(j) });
            }
        }
    }

    double RcsTorque(const VehicleSpec& spec, int axis)
    {
        if (spec.rcs.Empty()) return spec.maxTorque;
        const double cap = spec.rcs.Capability().torque[axis], limit = spec.rcsTorqueLimit[axis];
        return limit > 0.0 ? std::min(cap, limit) : cap;
    }

    void ControlTorqueAxes(const VehicleSpec& spec, const VehicleState& state, double torque[3], double ambientPressure)
    {
        const double stage = StageTorque(spec, state);
        std::vector<Actuators::GimbalEngine> engines;
        GimbalEngines(spec, state, ambientPressure, state.throttle, engines);
        double gimbal[3] = { 0, 0, 0 };
        if (!engines.empty()) Actuators::GimbalCapability(engines, gimbal);
        // Motorlar yönlendirirken RCS dönme için kullanılmaz (Step).
        for (int k = 0; k < 3; ++k)
            torque[k] = (engines.empty() ? RcsTorque(spec, k) : 0.0) + gimbal[k] + stage;
    }

    void TranslateThrustAxes(const VehicleSpec& spec, double thrust[3])
    {
        for (int k = 0; k < 3; ++k) thrust[k] = spec.rcs.Empty() ? spec.translateThrust : spec.rcs.Capability().force[k];
    }

    double ControlTorque(const VehicleSpec& spec, const VehicleState& state)
    {
        double t[3];
        ControlTorqueAxes(spec, state, t);
        return std::min({ t[0], t[1], t[2] });
    }

    void Inertia(const VehicleSpec& spec, const VehicleState& state, double inertia[3])
    {
        const double m = TotalMass(spec, state) - state.attachedMass - state.appendageMass;
        double h = spec.height;
        for (size_t i = state.firstAttached; i < spec.stages.size(); ++i) h += spec.stages[i].length;
        const double r = spec.radius;
        inertia[0] = inertia[2] = m * (3.0 * r * r + h * h) / 12.0;
        inertia[1] = m * r * r / 2.0;
        for (int k = 0; k < 3; ++k) inertia[k] += state.attachedInertia[k] + state.appendageInertia[k * 4];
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

        // Yönlendirilebilir motorlar (TVC): yanan bağlı katların motorları. Etkinse dönme komutu sürekli torka çevrilir
        // (motor açısı sürekli değişir; PWPF yalnız açık/kapalı RCS içindir) ve RCS dönme için kullanılmaz.
        std::vector<Actuators::GimbalEngine> gimbals;
        std::vector<std::pair<int, int>> gimbalOwner;
        GimbalEngines(spec, state, ambientPressure, throttle, gimbals, &gimbalOwner);
        const bool tvc = !gimbals.empty() && throttle > 0.0f;
        if (autoTorque && tvc)
        {
            for (int k = 0; k < 3; ++k)
                if (std::fabs(u[k]) < Deadzone) u[k] = float(std::clamp(autoTorque[k], -1.0, 1.0));
        }
        // Otomatik yönelim: elle girilmeyen eksenlerde sürekli komut PWPF darbelerine (açık/kapalı RCS) çevrilir.
        else if (autoTorque)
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
            // Aracın kendi yakıtı bitince RCS çalışmaz; katın motoru kendi yakıtıyla çalışabilir (TVC dönmeyi sürdürür).
            translate[0] = translate[1] = translate[2] = 0.0f;
            if (!tvc) u[0] = u[1] = u[2] = 0.0f;
        }
        // Motor açıları: istenen tork u × kapasite, dağıtım (Physics/Actuators), yalpa hızı sınırı. Yanmayan katların motorları
        // sıfıra döner (SRB lüleleri ayrılmadan önce "null" konumuna alınır; AAS 25-122).
        if (state.gimbal.size() != spec.stages.size()) state.gimbal.resize(spec.stages.size());
        for (size_t i = 0; i < spec.stages.size(); ++i) state.gimbal[i].resize(2 * spec.stages[i].engines.size(), 0.0);
        std::vector<double> target(2 * gimbals.size(), 0.0);
        if (tvc)
        {
            double cap[3], want[3];
            Actuators::GimbalCapability(gimbals, cap);
            for (int k = 0; k < 3; ++k) want[k] = u[k] * cap[k];
            Actuators::AllocateGimbals(gimbals, want, target);
        }
        {
            std::vector<double> next(2 * gimbals.size(), 0.0);
            std::vector<std::vector<char>> driven(spec.stages.size());
            for (size_t i = 0; i < spec.stages.size(); ++i) driven[i].assign(spec.stages[i].engines.size(), 0);
            for (size_t e = 0; e < gimbals.size(); ++e)
            {
                const auto [si, ej] = gimbalOwner[e];
                driven[si][ej] = 1;
                const EngineMount& em = spec.stages[si].engines[ej];
                for (int a = 0; a < 2; ++a)
                {
                    double& cur = state.gimbal[si][2 * ej + a];
                    const double step = em.maxRate > 0.0 ? em.maxRate * dt : 1e9;
                    cur = std::clamp(cur + std::clamp(target[2 * e + a] - cur, -step, step), -em.maxAngle[a], em.maxAngle[a]);
                    next[2 * e + a] = cur;
                }
            }
            for (size_t i = 0; i < spec.stages.size(); ++i)
                for (size_t j = 0; j < spec.stages[i].engines.size(); ++j)
                    if (!driven[i][j])
                        for (int a = 0; a < 2; ++a)
                        {
                            double& cur = state.gimbal[i][2 * j + a];
                            const double rate = spec.stages[i].engines[j].maxRate;
                            const double step = rate > 0.0 ? rate * dt : 1e9;
                            cur -= std::clamp(cur, -step, step);
                        }
            target.swap(next);
        }
        const Actuators::Wrench engineWrench = tvc ? Actuators::EvaluateGimbals(gimbals, target) : Actuators::Wrench{};
        double gimbalThrust = 0.0;
        if (tvc) for (const Actuators::GimbalEngine& g : gimbals) gimbalThrust += g.thrust;
        float rcsLoad = tvc ? 0.0f : std::fabs(u[0]) + std::fabs(u[1]) + std::fabs(u[2]);

        // ---- RCS: eyleyicilerden kuvvet ve tork (Physics/Actuators) ya da soyut eksen modeli ----
        double tau[3], rcsForce[3], rcsFlow = 0.0;
        const double stageTorque = StageTorque(spec, state);
        if (!spec.rcs.Empty())
        {
            double wanted[6] = { translate[0], translate[1], translate[2], tvc ? 0.0 : u[0], tvc ? 0.0 : u[1], tvc ? 0.0 : u[2] };
            for (int k = 0; k < 3; ++k)   // istek kapasitenin oranıdır
                if (const double cap = spec.rcs.Capability().torque[k]; spec.rcsTorqueLimit[k] > 0.0 && cap > spec.rcsTorqueLimit[k])
                    wanted[3 + k] *= spec.rcsTorqueLimit[k] / cap;
            state.rcsLevels = spec.rcs.Allocate(wanted);
            const Actuators::Wrench w = Actuators::Evaluate(spec.rcs.Items(), state.rcsLevels);
            for (int k = 0; k < 3; ++k) { tau[k] = w.torque[k] + u[k] * stageTorque + engineWrench.torque[k]; rcsForce[k] = w.force[k]; }
            rcsFlow = Actuators::MassFlow(spec.rcs.Items(), state.rcsLevels);
        }
        else
        {
            state.rcsLevels.clear();
            const double tt = spec.translateThrust;
            for (int k = 0; k < 3; ++k)
            {
                tau[k] = u[k] * ((tvc ? 0.0 : spec.maxTorque) + stageTorque) + engineWrench.torque[k];
                rcsForce[k] = translate[k] * tt;
            }
            const double rcsThrust = std::sqrt(double(translate[0]) * translate[0] + double(translate[1]) * translate[1]
                + double(translate[2]) * translate[2]) * tt + rcsLoad * 2.0 * spec.rcsThruster;
            rcsFlow = spec.rcsIsp > 0.0 ? rcsThrust / (spec.rcsIsp * G0) : 0.0;
        }

        // ---- Dönme: Euler denklemi, alt adımlarla ----
        double inertia[3];
        Inertia(spec, state, inertia);
        const double h = dt / SubSteps;
        // Hareketli eklentiler varsa tam tensör: I = silindir (köşegen) + eklentiler; I ω̇ = τ − İ ω − ḣ − ω × (I ω + h).
        const bool moving = state.appendageMass > 0.0;
        double I[9] = { inertia[0], 0, 0, 0, inertia[1], 0, 0, 0, inertia[2] }, Iinv[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        if (moving)
        {
            for (int k = 0; k < 9; ++k) if (k % 4 != 0) I[k] += state.appendageInertia[k];
            const double c00 = I[4] * I[8] - I[5] * I[7], c01 = I[5] * I[6] - I[3] * I[8], c02 = I[3] * I[7] - I[4] * I[6];
            const double det = I[0] * c00 + I[1] * c01 + I[2] * c02;
            const double sdet = det != 0.0 ? 1.0 / det : 0.0;
            Iinv[0] = c00 * sdet; Iinv[1] = (I[2] * I[7] - I[1] * I[8]) * sdet; Iinv[2] = (I[1] * I[5] - I[2] * I[4]) * sdet;
            Iinv[3] = c01 * sdet; Iinv[4] = (I[0] * I[8] - I[2] * I[6]) * sdet; Iinv[5] = (I[2] * I[3] - I[0] * I[5]) * sdet;
            Iinv[6] = c02 * sdet; Iinv[7] = (I[1] * I[6] - I[0] * I[7]) * sdet; Iinv[8] = (I[0] * I[4] - I[1] * I[3]) * sdet;
        }
        for (int s = 0; s < SubSteps; ++s)
        {
            const double* w = state.omega;
            if (moving)
            {
                double H[3], Idw[3];
                for (int k = 0; k < 3; ++k)
                {
                    H[k] = I[k * 3] * w[0] + I[k * 3 + 1] * w[1] + I[k * 3 + 2] * w[2] + state.appendageMomentum[k];
                    const double* Id = state.appendageInertiaRate;
                    Idw[k] = Id[k * 3] * w[0] + Id[k * 3 + 1] * w[1] + Id[k * 3 + 2] * w[2];
                }
                const double gyro[3] = { w[1] * H[2] - w[2] * H[1], w[2] * H[0] - w[0] * H[2], w[0] * H[1] - w[1] * H[0] };
                double net[3];
                for (int k = 0; k < 3; ++k) net[k] = tau[k] - Idw[k] - state.appendageMomentumRate[k] - gyro[k];
                double dw[3];
                for (int k = 0; k < 3; ++k) dw[k] = Iinv[k * 3] * net[0] + Iinv[k * 3 + 1] * net[1] + Iinv[k * 3 + 2] * net[2];
                for (int k = 0; k < 3; ++k) state.omega[k] += h * dw[k];
            }
            else
            {
                const double L[3] = { inertia[0] * w[0], inertia[1] * w[1], inertia[2] * w[2] };
                const double gyro[3] = { w[1] * L[2] - w[2] * L[1], w[2] * L[0] - w[0] * L[2], w[0] * L[1] - w[1] * L[0] };
                for (int k = 0; k < 3; ++k) state.omega[k] += h * (tau[k] - gyro[k]) / inertia[k];
            }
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
        double R[9];
        BodyToWorld(state, R);
        // Yönlendirilen motorların kuvveti tam yönüyle, diğer motorlar +Y.
        const double fb[3] = { rcsForce[0] + engineWrench.force[0], mainThrust - gimbalThrust + rcsForce[1] + engineWrench.force[1],
            rcsForce[2] + engineWrench.force[2] };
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
            state.fuel -= rcsFlow * dt;
            if (state.fuel < 0.0) state.fuel = 0.0;
        }
        if (spec.autoStage && out.separated < 0 && state.firstAttached < nStages && state.stageFuel[state.firstAttached] <= 0.0)
            out.separated = Separate(spec, state, &out.separatedCount);

        state.throttle = engine > 0.0 ? throttle : 0.0f;
        state.rcsLoad = rcsLoad;
        for (int k = 0; k < 3; ++k) { state.translate[k] = translate[k]; state.rotate[k] = u[k]; }
        return out;
    }

    // ---- Ayrılmış katın serbest uçuşu -------------------------------------------------------------------------------
    // Aerodinamik: ince gövde kuramı + viskoz çapraz akış (Allen & Perkins, NACA TR 1048, 1951; Nielsen, "Missile
    // Aerodynamics", böl. 3–4). Gövde şeritlere bölünür; her şeritte yerel hava hızı v + ω × r (dönme sönümü buradan
    // gelir), çapraz bileşen w için dF = −½ ρ C_dc D ds |w| w. Burun: Munk normal kuvveti N = ρ A |w| u (C_Nα = 2,
    // taban alanına göre), koninin basınç merkezi uçtan 2/3 burun boyunda (Barrowman 1967). Eksenel: −½ ρ C_A A |u| u.
    // Kanatsız gövdede basınç merkezi ağırlık merkezinin önünde kalır: kat kararsızdır ve hava yoğunsa takla atar.
    // C_dc ve C_A sabit (Mach etkisi yok; onaylı sabit C_D yaklaşımı).
    bool HasFreeFlight(const StageSpec& st) { return st.sepThrust > 0.0 || st.bodyDiameter > 0.0; }

    void FreeStageInertia(const StageSpec& st, double mass, double inertia[3])
    {
        // Düzgün dolu silindir: eksen (Y) ½ m r², enine m (L²/12 + r²/4).
        const double r = 0.5 * std::max(st.bodyDiameter, 0.5), L = std::max(st.bodyLength, 1.0);
        inertia[1] = 0.5 * mass * r * r;
        inertia[0] = inertia[2] = mass * (L * L / 12.0 + r * r / 4.0);
    }

    void FreeStageInertiaTensor(const StageSpec& st, double mass, double I[9], double inverse[9])
    {
        const double* t = st.inertia;
        if (t[0] > 0.0 && t[1] > 0.0 && t[2] > 0.0)
        {
            const double m[9] = { t[0], t[3], t[4], t[3], t[1], t[5], t[4], t[5], t[2] };
            for (int k = 0; k < 9; ++k) I[k] = m[k];
        }
        else
        {
            double d[3];
            FreeStageInertia(st, mass, d);
            for (int k = 0; k < 9; ++k) I[k] = 0.0;
            I[0] = d[0]; I[4] = d[1]; I[8] = d[2];
        }
        // Ters: ek matris / determinant (simetrik pozitif tanımlı).
        const double c00 = I[4] * I[8] - I[5] * I[7], c01 = I[5] * I[6] - I[3] * I[8], c02 = I[3] * I[7] - I[4] * I[6];
        const double det = I[0] * c00 + I[1] * c01 + I[2] * c02;
        const double s = det != 0.0 ? 1.0 / det : 0.0;
        inverse[0] = c00 * s; inverse[1] = (I[2] * I[7] - I[1] * I[8]) * s; inverse[2] = (I[1] * I[5] - I[2] * I[4]) * s;
        inverse[3] = c01 * s; inverse[4] = (I[0] * I[8] - I[2] * I[6]) * s; inverse[5] = (I[2] * I[3] - I[0] * I[5]) * s;
        inverse[6] = c02 * s; inverse[7] = (I[1] * I[6] - I[0] * I[7]) * s; inverse[8] = (I[0] * I[4] - I[1] * I[3]) * s;
    }

    FreeStageState ReleaseStage(const StageSpec& st, int index, const VehicleState& vehicle)
    {
        FreeStageState s;
        s.stage = index;
        for (int k = 0; k < 4; ++k) s.q[k] = vehicle.q[k];
        for (int k = 0; k < 3; ++k) s.omega[k] = vehicle.omega[k];
        s.burnLeft = st.sepDuration;
        const double sn = std::hypot(st.side[0], st.side[1]);
        if (sn > 0.0) { s.sepDir[0] = st.side[0] / sn; s.sepDir[2] = st.side[1] / sn; }
        else
        {
            const double axial = st.offset < 0.0 ? 1.0 : -1.0;
            s.sepDir[0] = std::sin(st.sepTilt);
            s.sepDir[1] = axial * std::cos(st.sepTilt);
        }
        return s;
    }

    void FreeStageStep(const StageSpec& st, FreeStageState& s, double mass, const double airVelocity[3], double density,
        double h, double force[3])
    {
        double I[9], Iinv[9];
        FreeStageInertiaTensor(st, mass, I, Iinv);
        double F[3] = { 0, 0, 0 }, T[3] = { 0, 0, 0 };   // gövde ekseninde
        auto addAt = [&](double y, const double f[3]) {
            for (int k = 0; k < 3; ++k) F[k] += f[k];
            T[0] += y * f[2]; T[2] -= y * f[0];          // r = (0, y, 0): r × f
        };
        double R[9];
        {
            VehicleState tmp; for (int k = 0; k < 4; ++k) tmp.q[k] = s.q[k];
            BodyToWorld(tmp, R);
        }
        // Ayırma motorları (adımın yanma payı kadar ortalama itki).
        if (s.burnLeft > 0.0 && st.sepThrust > 0.0)
        {
            const double frac = std::min(s.burnLeft, h) / h;
            const double half = 0.5 * st.sepThrust * frac;
            const double f[3] = { s.sepDir[0] * half, s.sepDir[1] * half, s.sepDir[2] * half };
            addAt(st.sepPoint + st.sepArm, f);
            addAt(st.sepPoint - st.sepArm, f);
            s.burnLeft -= h;
        }
        // Aerodinamik.
        if (density > 0.0 && st.bodyDiameter > 0.0 && st.bodyLength > 0.0)
        {
            double vb[3];   // gövde ekseninde hava hızı (Rᵀ v)
            for (int k = 0; k < 3; ++k) vb[k] = R[k] * airVelocity[0] + R[3 + k] * airVelocity[1] + R[6 + k] * airVelocity[2];
            const double D = st.bodyDiameter, L = st.bodyLength, A = 0.25 * 3.14159265358979323846 * D * D;
            constexpr int Strips = 12;
            const double ds = L / Strips;
            for (int i = 0; i < Strips; ++i)
            {
                const double y = -0.5 * L + (i + 0.5) * ds;
                const double wx = vb[0] + s.omega[1] * 0.0 - s.omega[2] * y;   // v + ω × (0, y, 0)
                const double wz = vb[2] + s.omega[0] * y;
                const double wn = std::hypot(wx, wz);
                const double k = -0.5 * density * st.crossflowCd * D * ds * wn;
                const double f[3] = { k * wx, 0.0, k * wz };
                addAt(y, f);
            }
            const double u = vb[1];
            const double wn = std::hypot(vb[0], vb[2]);
            if (wn > 1e-9)
            {
                const double yn = 0.5 * L - (2.0 / 3.0) * st.noseLength;
                const double n = density * A * wn * u;
                const double f[3] = { -n * vb[0] / wn, 0.0, -n * vb[2] / wn };
                addAt(yn, f);
            }
            const double fa[3] = { 0.0, -0.5 * density * st.axialCd * A * std::abs(u) * u, 0.0 };
            addAt(0.0, fa);
        }
        for (int k = 0; k < 3; ++k) force[k] = R[k * 3] * F[0] + R[k * 3 + 1] * F[1] + R[k * 3 + 2] * F[2];
        // Euler denklemleri I ω̇ = T − ω × I ω, ara adımlarda; yönelim ω ile döner (gövde ekseni).
        constexpr int Sub = 8;
        const double hs = h / Sub;
        for (int j = 0; j < Sub; ++j)
        {
            const double* w = s.omega;
            double Iw[3];
            for (int k = 0; k < 3; ++k) Iw[k] = I[k * 3] * w[0] + I[k * 3 + 1] * w[1] + I[k * 3 + 2] * w[2];
            const double gyro[3] = { w[1] * Iw[2] - w[2] * Iw[1], w[2] * Iw[0] - w[0] * Iw[2], w[0] * Iw[1] - w[1] * Iw[0] };
            const double net[3] = { T[0] - gyro[0], T[1] - gyro[1], T[2] - gyro[2] };
            double dw[3];
            for (int k = 0; k < 3; ++k) dw[k] = Iinv[k * 3] * net[0] + Iinv[k * 3 + 1] * net[1] + Iinv[k * 3 + 2] * net[2];
            for (int k = 0; k < 3; ++k) s.omega[k] += hs * dw[k];
            const double wn = std::sqrt(s.omega[0] * s.omega[0] + s.omega[1] * s.omega[1] + s.omega[2] * s.omega[2]);
            if (wn > 1e-12)
            {
                const double half = 0.5 * wn * hs, sn = std::sin(half) / wn;
                const double dq[4] = { std::cos(half), s.omega[0] * sn, s.omega[1] * sn, s.omega[2] * sn };
                double r[4];
                QuatMul(s.q, dq, r);
                const double n = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3]);
                for (int k = 0; k < 4; ++k) s.q[k] = r[k] / n;
            }
        }
    }
}
