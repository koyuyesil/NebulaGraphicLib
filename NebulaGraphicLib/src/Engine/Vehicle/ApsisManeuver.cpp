#include "ApsisManeuver.h"

#include "BurnCutoff.h"
#include "OblatePrediction.h"
#include "PilotAssist.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;

        double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        double Len(const double a[3]) { return std::sqrt(Dot(a, a)); }
        void Cross(const double a[3], const double b[3], double o[3])
        {
            o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
        }

        struct Orbit
        {
            bool bound = false;
            double a = 0.0, e = 0.0, n = 0.0;   // yarı büyük eksen, dışmerkezlik, ortalama hareket
            double M = 0.0;                     // ortalama anomali [0, 2π)
            double periVelocity[3] = { 0, 0, 0 };   // yerberideki hızın birim yönü: ĥ × ê (eylemsiz)
        };

        // Eylemsiz durumdan öğeler (Curtis Algoritma 4.2) ve ortalama anomali (Curtis Denk. 3.10b, 3.14).
        Orbit Elements(const double r[3], const double v[3], double mu)
        {
            Orbit o;
            const double rn = Len(r), v2 = Dot(v, v);
            const double energy = 0.5 * v2 - mu / rn;
            if (energy >= 0.0) return o;
            o.a = -mu / (2.0 * energy);
            double h[3], vh[3], ev[3];
            Cross(r, v, h);
            Cross(v, h, vh);
            for (int k = 0; k < 3; ++k) ev[k] = vh[k] / mu - r[k] / rn;
            o.e = Len(ev);
            if (o.e > 1e-6)
            {
                double hu[3], eu[3];
                const double hn = Len(h);
                for (int k = 0; k < 3; ++k) { hu[k] = h[k] / hn; eu[k] = ev[k] / o.e; }
                Cross(hu, eu, o.periVelocity);
            }
            else
            {
                const double vn = std::sqrt(v2);
                for (int k = 0; k < 3; ++k) o.periVelocity[k] = v[k] / vn;
            }
            o.n = std::sqrt(mu / (o.a * o.a * o.a));
            double nu = 0.0;
            if (o.e > 1e-9)
            {
                nu = std::acos(std::clamp(Dot(ev, r) / (o.e * rn), -1.0, 1.0));
                if (Dot(r, v) < 0.0) nu = 2.0 * Pi - nu;
            }
            const double E = 2.0 * std::atan(std::sqrt((1.0 - o.e) / (1.0 + o.e)) * std::tan(0.5 * nu));
            double M = E - o.e * std::sin(E);
            M = std::fmod(M + 4.0 * Pi, 2.0 * Pi);
            o.M = M;
            o.bound = true;
            return o;
        }
    }

    const char* ManeuverPhaseName(ManeuverPhase phase)
    {
        switch (phase)
        {
        case ManeuverPhase::Idle: return "bekliyor";
        case ManeuverPhase::Coast: return "süzülüş";
        case ManeuverPhase::Orient: return "yanma yönelimi";
        case ManeuverPhase::Burn: return "yanma";
        case ManeuverPhase::Separation: return "kat ayırma bekleniyor";
        case ManeuverPhase::Done: return "tamamlandı";
        case ManeuverPhase::Failed: return "başarısız";
        default: return "";
        }
    }

    void ApsisManeuver::Start(const ManeuverProgram& program, double time)
    {
        (void)time;
        m_program = program;
        m_status = ManeuverStatus{};
        m_holdValid = false;
        m_status.phase = program.burns.empty() ? (program.separateAtEnd ? ManeuverPhase::Separation : ManeuverPhase::Done) : ManeuverPhase::Coast;
        m_separateAt = time + program.separationDelay;
        m_announceCoast = m_status.phase == ManeuverPhase::Coast;
    }

    VehicleCommand ApsisManeuver::Update(const VehicleObservation& o)
    {
        VehicleCommand c;
        if (!Active() || !o.hasInertial || o.centerGm <= 0.0) return c;
        // Program tırmanışın ardından başlayabilir: önceki güdümün yön komutu bırakılır, süzülüş yönelimine geçilir.
        if (m_announceCoast) { c.attitudeMode = static_cast<int>(AttitudeMode::Coast); m_announceCoast = false; }
        const double mu = o.centerGm;
        const Orbit orb = Elements(o.inertialPosition, o.inertialVelocity, mu);
        if (orb.bound)
        {
            m_status.periapsisAltitude = orb.a * (1.0 - orb.e) - m_program.referenceRadius;
            m_status.apoapsisAltitude = orb.a * (1.0 + orb.e) - m_program.referenceRadius;
        }
        // Apsisteki hızın yönü (eylemsiz sabit) sahne ekseninde: yerberide ĥ × ê, yerötede tersi. Yanma boyunca başlangıçtaki
        // yön tutulur (yanma yörüngeyi döndürmez ama ê yanmayla az da olsa döner; sabit tutmak simetriyi korur).
        auto point = [&](double sign) {
            if (!m_holdValid)
            {
                const double s = m_program.burns[static_cast<size_t>(m_status.burn)].atApoapsis ? -1.0 : 1.0;
                for (int k = 0; k < 3; ++k) m_hold[k] = s * orb.periVelocity[k];
                m_holdValid = true;
            }
            c.hasDirection = true;
            for (int i = 0; i < 3; ++i)
                c.direction[i] = float(sign * (o.sceneFromInertial[i * 3] * m_hold[0] + o.sceneFromInertial[i * 3 + 1] * m_hold[1] + o.sceneFromInertial[i * 3 + 2] * m_hold[2]));
        };
        auto slowWarp = [&]() {
            if (o.timeWarp > 1.0 && m_status.timeToBurn < o.timeWarp * 2.0 + 30.0) c.timeWarpStep = -1;
        };

        if (m_status.phase == ManeuverPhase::Separation)
        {
            if (o.time >= m_separateAt)
            {
                c.separateStage = true;
                c.attitudeMode = static_cast<int>(AttitudeMode::Coast);   // yanmalar arası süzülüş (tanımsız araçta Hold)
                m_status.phase = ManeuverPhase::Done;
            }
            return c;
        }
        if (!orb.bound) { m_status.phase = ManeuverPhase::Failed; return c; }

        const ApsisBurn& burn = m_program.burns[static_cast<size_t>(m_status.burn)];
        const double rb = burn.atApoapsis ? orb.a * (1.0 + orb.e) : orb.a * (1.0 - orb.e);
        const double rt = m_program.referenceRadius + burn.targetAltitude;
        const double aNew = 0.5 * (rb + rt);
        const double dv = std::sqrt(mu * (2.0 / rb - 1.0 / aNew)) - std::sqrt(mu * (2.0 / rb - 1.0 / orb.a));
        const double sign = m_status.phase == ManeuverPhase::Burn ? m_burnSign : (dv >= 0.0 ? 1.0 : -1.0);
        const double opposite = (burn.atApoapsis ? orb.a * (1.0 - orb.e) : orb.a * (1.0 + orb.e)) - m_program.referenceRadius;

        if (m_status.phase == ManeuverPhase::Burn)
        {
            double altitude = opposite, radius = 0.0;
            if (OblatePrediction::Available(o) && OblatePrediction::ApsisRadius(o, !burn.atApoapsis, 1.2 * 2.0 * Pi / orb.n, radius))
                altitude = radius - m_program.referenceRadius;
            // Karşı apsisin itkiyle değişim hızı: hızı küçük bir Δv ile değiştirip öğelerin farkı (J2 kayması iki değerde aynı).
            double remaining = -1.0;
            {
                constexpr double Step = 0.05;   // s
                double accel[3], v[3];
                BurnCutoff::Acceleration(o, o.engineThrust / std::max(o.mass, 1.0), accel);
                for (int k = 0; k < 3; ++k) v[k] = o.inertialVelocity[k] + accel[k] * Step;
                const Orbit next = Elements(o.inertialPosition, v, mu);
                if (next.bound)
                {
                    const double moved = next.a * (burn.atApoapsis ? 1.0 - next.e : 1.0 + next.e) - m_program.referenceRadius;
                    remaining = BurnCutoff::TimeToGo(altitude, burn.targetAltitude, (moved - opposite) / Step);
                }
            }
            const bool reached = BurnCutoff::Complete(remaining)
                || (sign > 0.0 ? altitude >= burn.targetAltitude : altitude <= burn.targetAltitude);
            if (reached || o.engineThrust <= 0.0)
            {
                c.throttle = 0.0f;
                c.attitudeMode = static_cast<int>(AttitudeMode::Coast);
                if (!reached) { m_status.phase = ManeuverPhase::Failed; return c; }
                ++m_status.completedBurns;
                m_holdValid = false;
                ++m_status.burn;
                if (m_status.burn >= static_cast<int>(m_program.burns.size()))
                {
                    m_status.phase = m_program.separateAtEnd ? ManeuverPhase::Separation : ManeuverPhase::Done;
                    m_separateAt = (m_cutoffAt >= 0.0 ? std::min(o.time, m_cutoffAt) : o.time) + m_program.separationDelay;
                }
                else m_status.phase = ManeuverPhase::Coast;
                return c;
            }
            c.throttle = 1.0f;
            c.burnTime = remaining;
            m_cutoffAt = remaining >= 0.0 ? o.time + remaining : -1.0;
            point(sign);
            return c;
        }

        // Süzülüş: apsise kalan süre, Δv, yanma süresi ve başlangıç
        const double targetM = burn.atApoapsis ? Pi : 2.0 * Pi;
        const double toApsis = std::fmod(targetM - orb.M + 2.0 * Pi, 2.0 * Pi) / orb.n;
        const double flow = o.engineMassFlow, thrust = o.engineThrust;
        if (thrust <= 0.0 || flow <= 0.0) { m_status.phase = ManeuverPhase::Failed; return c; }
        const double ve = thrust / flow;
        const double duration = o.mass * (1.0 - std::exp(-std::fabs(dv) / ve)) / flow;
        m_status.deltaV = dv;
        m_status.burnDuration = duration;
        m_status.timeToBurn = toApsis - 0.5 * duration;
        // Apsis yanma süresinin yarısından yakınsa (yanma hemen başlar; geç kalınan pay kesme ölçütüyle karşılanır).
        const double period = 2.0 * Pi / orb.n;
        if (m_status.timeToBurn <= 0.0 && toApsis < 0.5 * period)
        {
            m_status.phase = ManeuverPhase::Burn;
            m_burnSign = sign;
            m_cutoffAt = -1.0;
            c.throttle = 1.0f;
            point(sign);
            return c;
        }
        if (m_status.timeToBurn < 0.0) m_status.timeToBurn += period;
        slowWarp();
        if (m_status.timeToBurn < m_program.leadTime)
        {
            m_status.phase = ManeuverPhase::Orient;
            point(sign);
        }
        else
        {
            m_status.phase = ManeuverPhase::Coast;
            m_holdValid = false;
        }
        return c;
    }
}
