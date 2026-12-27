#include "EntryTargeting.h"

#include "BurnCutoff.h"
#include "OblatePrediction.h"
#include "PilotAssist.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846, Deg = 180.0 / Pi;

        double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        double Len(const double a[3]) { return std::sqrt(Dot(a, a)); }
        void Cross(const double a[3], const double b[3], double o[3])
        {
            o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
        }

        // Gerçek anomaliden ortalama anomali (eliptik: Curtis Denk. 3.10b, 3.14; hiperbolik: Denk. 3.42, 3.40).
        double MeanAnomaly(double nu, double e)
        {
            if (e < 1.0)
            {
                const double E = 2.0 * std::atan(std::sqrt((1.0 - e) / (1.0 + e)) * std::tan(0.5 * nu));
                return E - e * std::sin(E);
            }
            const double F = 2.0 * std::atanh(std::sqrt((e - 1.0) / (e + 1.0)) * std::tan(0.5 * nu));
            return e * std::sinh(F) - F;
        }
    }

    const char* EntryPhaseName(EntryPhase phase)
    {
        switch (phase)
        {
        case EntryPhase::Idle: return "bekliyor";
        case EntryPhase::Coast: return "süzülüş";
        case EntryPhase::Orient: return "düzeltme yönelimi";
        case EntryPhase::Burn: return "düzeltme yanması";
        case EntryPhase::AwaitSeparation: return "ayrılma bekleniyor";
        case EntryPhase::RaiseOrient: return "ince ayar yönelimi";
        case EntryPhase::RaiseBurn: return "ince ayar (kapsül iticileri)";
        case EntryPhase::Done: return "girişe hazır";
        case EntryPhase::Failed: return "başarısız";
        default: return "";
        }
    }

    EntryPrediction EntryTargeting::Predict(const double r[3], const double v[3], double mu, double rEI)
    {
        EntryPrediction p;
        const double rn = Len(r), v2 = Dot(v, v);
        double h[3];
        Cross(r, v, h);
        const double hn = Len(h);
        const double energy = 0.5 * v2 - mu / rn;
        // Dışmerkezlik vektörü (Curtis Denk. 2.40)
        double vh[3], ev[3];
        Cross(v, h, vh);
        for (int k = 0; k < 3; ++k) ev[k] = vh[k] / mu - r[k] / rn;
        const double e = Len(ev);
        const double pSemi = hn * hn / mu;
        p.perigeeRadius = pSemi / (1.0 + e);
        if (p.perigeeRadius >= rEI || rn <= rEI || e < 1e-9) return p;
        // EI'de: v_EI² = 2(ε + μ/r), cos γ = h/(r v)
        const double vEI = std::sqrt(2.0 * (energy + mu / rEI));
        p.speed = vEI;
        p.fpaDeg = -std::acos(std::clamp(hn / (rEI * vEI), -1.0, 1.0)) * Deg;
        // Gerçek anomaliler: şimdi ve EI (içe giden kol, ν ∈ (−π, 0))
        double nu = std::acos(std::clamp(Dot(ev, r) / (e * rn), -1.0, 1.0));
        if (Dot(r, v) < 0.0) nu = -nu;
        const double nuEI = -std::acos(std::clamp((pSemi / rEI - 1.0) / e, -1.0, 1.0));
        double dt = 0.0;
        if (e < 1.0)
        {
            const double a = -mu / (2.0 * energy), n = std::sqrt(mu / (a * a * a));
            double dM = MeanAnomaly(nuEI, e) - MeanAnomaly(nu, e);
            if (dM < 0.0) dM += 2.0 * Pi;
            dt = dM / n;
        }
        else
        {
            if (nu > 0.0) return p;   // hiperbolde dışa gidiyor: giriş yok
            const double a = mu / (2.0 * energy), n = std::sqrt(mu / (a * a * a));
            dt = (MeanAnomaly(nuEI, e) - MeanAnomaly(nu, e)) / n;
            if (dt < 0.0) return p;
        }
        p.timeToInterface = dt;
        p.entry = true;
        return p;
    }

    void EntryTargeting::Start(const EntryProgram& program)
    {
        m_program = program;
        m_status = EntryStatus{};
        m_status.phase = EntryPhase::Coast;
        m_lastTime = -1.0;
    }

    VehicleCommand EntryTargeting::Update(const VehicleObservation& o)
    {
        VehicleCommand c;
        if (!Active() || !o.hasInertial || o.centerGm <= 0.0) return c;
        const double rEI = m_program.referenceRadius + m_program.interfaceAltitude;
        EntryPrediction pr = Predict(o.inertialPosition, o.inertialVelocity, o.centerGm, rEI);
        if (pr.entry && OblatePrediction::Available(o))
        {
            Orbital::CartesianState x;
            double time = 0.0;
            if (OblatePrediction::AtRadius(o, rEI, pr.timeToInterface, time, x))
            {
                pr.timeToInterface = time;
                pr.speed = Len(x.v);
                pr.fpaDeg = std::asin(std::clamp(Dot(x.r, x.v) / (Len(x.r) * pr.speed), -1.0, 1.0)) * Deg;
            }
        }
        m_status.prediction = pr;
        const double dt = m_lastTime >= 0.0 ? std::max(0.0, o.time - m_lastTime) : 0.0;
        m_lastTime = o.time;

        // Yerel yatay (yörünge düzleminde, hareket yönüne): ĥ × r̂, sahne ekseninde
        double horizontal[3];
        {
            double h[3], u[3], hu[3], ru[3];
            Cross(o.inertialPosition, o.inertialVelocity, h);
            const double hn = Len(h), rn = Len(o.inertialPosition);
            for (int k = 0; k < 3; ++k) { hu[k] = h[k] / hn; ru[k] = o.inertialPosition[k] / rn; }
            Cross(hu, ru, u);
            for (int i = 0; i < 3; ++i)
                horizontal[i] = o.sceneFromInertial[i * 3] * u[0] + o.sceneFromInertial[i * 3 + 1] * u[1] + o.sceneFromInertial[i * 3 + 2] * u[2];
        }
        // Hedefe göre işaret: çok dik (γ < hedef) ya da giriş yok → ileri/geri yatay
        const double errorDeg = pr.entry ? pr.fpaDeg - m_program.targetFpaDeg : 1e9;
        auto wantSign = [&]() { return (!pr.entry || errorDeg > 0.0) ? -1.0 : 1.0; };
        auto point = [&](double sign) {
            c.hasDirection = true;
            for (int k = 0; k < 3; ++k) c.direction[k] = float(sign * horizontal[k]);
        };
        auto reached = [&](double sign) { return sign > 0.0 ? (!pr.entry || pr.fpaDeg >= m_program.targetFpaDeg) : (pr.entry && pr.fpaDeg <= m_program.targetFpaDeg); };
        const bool engine = o.engineThrust > 0.0 && o.engineMassFlow > 0.0;
        auto thrust = [&](double sign) {
            point(sign);
            if (engine) c.throttle = 1.0f;
            else c.translate[1] = 1.0f;   // gövde +Y (burun) yönünde öteleme iticileri
            m_status.correctionDv += (engine ? o.engineThrust : 0.0) / std::max(o.mass, 1.0) * dt;
        };
        // Giriş açısının itkiyle değişim hızı: hızı küçük bir Δv ile değiştirip iki cisim öngörüsünün farkı.
        double remaining = -1.0;
        if (pr.entry && (m_status.phase == EntryPhase::Burn || m_status.phase == EntryPhase::RaiseBurn))
        {
            constexpr double Step = 0.05;   // s
            double accel[3], v[3];
            BurnCutoff::Acceleration(o, engine ? o.engineThrust / std::max(o.mass, 1.0) : o.rcsAccel, accel);
            for (int k = 0; k < 3; ++k) v[k] = o.inertialVelocity[k] + accel[k] * Step;
            const EntryPrediction from = Predict(o.inertialPosition, o.inertialVelocity, o.centerGm, rEI), to = Predict(o.inertialPosition, v, o.centerGm, rEI);
            if (from.entry && to.entry) remaining = BurnCutoff::TimeToGo(pr.fpaDeg, m_program.targetFpaDeg, (to.fpaDeg - from.fpaDeg) / Step);
        }
        auto slowWarp = [&](double timeToEvent) {
            if (o.timeWarp > 1.0 && timeToEvent < o.timeWarp * 2.0 + 30.0) c.timeWarpStep = -1;
        };
        auto hold = [&]() { c.throttle = 0.0f; c.attitudeMode = static_cast<int>(AttitudeMode::Coast); };

        switch (m_status.phase)
        {
        case EntryPhase::Coast:
        case EntryPhase::Orient:
        {
            const double toBurn = m_program.correctionTime - o.time;
            slowWarp(toBurn);
            if (toBurn <= 0.0)
            {
                if (pr.entry && std::fabs(errorDeg) < 0.01) { m_status.phase = EntryPhase::AwaitSeparation; return c; }
                m_sign = wantSign();
                m_status.phase = EntryPhase::Burn;
                thrust(m_sign);
            }
            else if (toBurn < m_program.leadTime)
            {
                m_status.phase = EntryPhase::Orient;
                point(wantSign());
            }
            return c;
        }
        case EntryPhase::Burn:
        case EntryPhase::RaiseBurn:
        {
            if (o.timeWarp > 1.0) c.timeWarpStep = -1;
            if (reached(m_sign) || BurnCutoff::Complete(remaining))
            {
                hold();
                ++m_status.corrections;
                m_status.phase = m_status.phase == EntryPhase::Burn ? EntryPhase::AwaitSeparation : EntryPhase::Done;
                return c;
            }
            if (!engine && m_status.phase == EntryPhase::Burn && !m_status.separated)
            {
                m_status.phase = EntryPhase::Failed;   // ana motor yok ya da yakıt bitti
                return c;
            }
            thrust(m_sign);
            c.burnTime = remaining;
            return c;
        }
        case EntryPhase::AwaitSeparation:
        {
            if (!pr.entry) { m_status.phase = EntryPhase::Failed; return c; }
            if (!m_status.separated)
            {
                slowWarp(pr.timeToInterface - m_program.separationLead);
                if (pr.timeToInterface <= m_program.separationLead)
                {
                    c.separateStage = true;
                    m_status.separated = true;
                }
                return c;
            }
            const double toRaise = pr.timeToInterface - m_program.raiseLead;
            slowWarp(toRaise);
            if (toRaise < m_program.leadTime)
            {
                if (std::fabs(errorDeg) < m_program.raiseThresholdDeg) { m_status.phase = EntryPhase::Done; hold(); return c; }
                m_status.phase = EntryPhase::RaiseOrient;
            }
            return c;
        }
        case EntryPhase::RaiseOrient:
        {
            if (o.timeWarp > 1.0) c.timeWarpStep = -1;
            const double sign = wantSign();
            if (pr.timeToInterface <= m_program.raiseLead)
            {
                m_sign = sign;
                m_status.phase = EntryPhase::RaiseBurn;
                thrust(m_sign);
            }
            else point(sign);
            return c;
        }
        default:
            return c;
        }
    }
}
