#include "RendezvousGuidance.h"

#include "../Orbital/RelativeMotion.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Nebula
{
    const char* RendezvousPhaseName(RendezvousPhase phase)
    {
        switch (phase)
        {
        case RendezvousPhase::Off: return "kapalı";
        case RendezvousPhase::Transfer: return "aktarım (CW)";
        case RendezvousPhase::Glideslope: return "kayma eğimi";
        case RendezvousPhase::Final: return "son yaklaşma";
        case RendezvousPhase::Docked: return "kenetlendi";
        case RendezvousPhase::Failed: return "başarısız";
        }
        return "";
    }

    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        double Len(const double a[3]) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }
    }

    void RendezvousGuidance::Start(double time)
    {
        m_status = RendezvousStatus{};
        m_status.phase = RendezvousPhase::Transfer;
        m_segmentStart = time;
        m_arrival = -1.0;   // ilk güncellemede kurulur
        m_hasFrozen = false;
        m_pulse = 0;
    }

    void RendezvousGuidance::Stop()
    {
        m_status = RendezvousStatus{};
    }

    void RendezvousGuidance::BeginTransfer(double n, double range, double time)
    {
        // Uçuş süresi: yarım turun %80'i ile çeyrek tur arası, uzaklıkla ölçekli (Δv ile süre arası uzlaşma)
        const double period = 2.0 * Pi / n;
        const double tof = std::clamp(range / 3.0, 0.15 * period, 0.4 * period);
        m_segmentStart = time;
        m_arrival = time + tof;
        m_hasFrozen = false;
        m_status.waypoint[0] = 0.0;
        m_status.waypoint[1] = -settings.holdDistance;
        m_status.waypoint[2] = 0.0;
    }

    bool RendezvousGuidance::BeginGlideslope(double time)
    {
        const double rho0 = settings.holdDistance - settings.contactDistance;
        const double d0 = -std::fabs(settings.glideslopeStartRate), dT = -std::fabs(settings.glideslopeEndRate);
        if (rho0 <= 0.0 || settings.glideslopePulses < 1) return false;
        m_glideA = (d0 - dT) / rho0;                         // < 0
        const double total = std::log(dT / d0) / m_glideA;   // Hablani denk. (T = ln(ρ̇_T/ρ̇0)/a)
        m_glidePulseDt = total / settings.glideslopePulses;
        m_glideStartRange = rho0;
        m_glideStartTime = time;
        m_pulse = 0;
        m_segmentStart = time;
        m_arrival = time + m_glidePulseDt;
        m_hasFrozen = false;
        m_status.phase = RendezvousPhase::Glideslope;
        return true;
    }

    const RendezvousStatus& RendezvousGuidance::Update(double mu, const double rT[3], const double vT[3], const double rC[3],
        const double vC[3], double time)
    {
        RendezvousStatus& s = m_status;
        for (double& k : s.velocityToGain) k = 0.0;
        if (s.phase == RendezvousPhase::Off || s.phase == RendezvousPhase::Docked || s.phase == RendezvousPhase::Failed) return s;

        RelativeMotion::State rel;
        RelativeMotion::Frame frame;
        if (!RelativeMotion::Relative(rT, vT, rC, vC, rel) || !RelativeMotion::LvlhFrame(rT, vT, frame) || mu <= 0.0)
        {
            s.phase = RendezvousPhase::Failed;
            s.message = "göreli durum hesaplanamadı";
            return s;
        }
        for (int k = 0; k < 3; ++k) { s.relative[k] = rel.r[k]; s.relativeVelocity[k] = rel.v[k]; }
        s.range = Len(rel.r);
        s.rangeRate = s.range > 0.0 ? (rel.r[0] * rel.v[0] + rel.r[1] * rel.v[1] + rel.r[2] * rel.v[2]) / s.range : 0.0;
        // CW için ortalama hareket: hedefin yörüngesinin a'sından (dairesel varsayımda n = Ω)
        const double n = frame.omega;
        if (!(n > 0.0)) { s.phase = RendezvousPhase::Failed; s.message = "hedef yörüngede değil"; return s; }

        if (s.phase == RendezvousPhase::Transfer && m_arrival < 0.0)
        {
            if (s.range < settings.holdDistance * 1.2 && rel.r[1] < 0.0 && std::fabs(rel.r[0]) < 0.3 * s.range && std::fabs(rel.r[2]) < 0.3 * s.range)
                BeginGlideslope(time);
            else
                BeginTransfer(n, s.range, time);
        }

        double desired[3] = { 0, 0, 0 };   // LVLH istenen hız
        bool haveDesired = false;
        auto solve = [&](const double wp[3]) {
            const double remaining = m_arrival - time;
            const double segment = std::max(1.0, m_arrival - m_segmentStart);
            if (remaining > 0.2 * segment || !m_hasFrozen)
            {
                double v0p[3], vf[3];
                if (remaining > 1.0 && RelativeMotion::CwTwoImpulse(n, rel, wp, remaining, v0p, vf))
                {
                    if (remaining > 0.2 * segment)
                    {
                        for (int k = 0; k < 3; ++k) m_frozen[k] = v0p[k];
                        m_hasFrozen = true;
                    }
                    else if (!m_hasFrozen)
                    {
                        for (int k = 0; k < 3; ++k) m_frozen[k] = v0p[k];
                        m_hasFrozen = true;
                    }
                }
            }
            if (m_hasFrozen)
            {
                // dondurulmuş hedef hız, CW ile şimdiki ana taşınır (itkisiz yolda istenen hız da değişir)
                for (int k = 0; k < 3; ++k) desired[k] = m_frozen[k];
                haveDesired = remaining > 0.2 * segment;
            }
            s.timeToWaypoint = std::max(0.0, remaining);
            for (int k = 0; k < 3; ++k) s.waypoint[k] = wp[k];
        };

        switch (s.phase)
        {
        case RendezvousPhase::Transfer:
        {
            const double wp[3] = { 0.0, -settings.holdDistance, 0.0 };
            solve(wp);
            s.message = "bekleme noktasına (V-bar −" + std::to_string(int(settings.holdDistance)) + " m)";
            if (time >= m_arrival)
            {
                const double d[3] = { rel.r[0] - wp[0], rel.r[1] - wp[1], rel.r[2] - wp[2] };
                if (Len(d) < 0.25 * settings.holdDistance) BeginGlideslope(time);
                else BeginTransfer(n, s.range, time);   // ıska büyük: yeniden aktarım
            }
            break;
        }
        case RendezvousPhase::Glideslope:
        {
            // ara nokta k+1: ρ_{k+1} = ρ0 e^{a t} + (ρ̇_T/a)(e^{a t} − 1), t = (k+1) Δt
            const double dT = -std::fabs(settings.glideslopeEndRate);
            const double t = (m_pulse + 1) * m_glidePulseDt, e = std::exp(m_glideA * t);
            const double rho = m_glideStartRange * e + (dT / m_glideA) * (e - 1.0);
            const double wp[3] = { 0.0, -(settings.contactDistance + std::max(0.0, rho)), 0.0 };
            solve(wp);
            char buf[96];
            std::snprintf(buf, sizeof buf, "kayma eğimi itki %d/%d", m_pulse + 1, settings.glideslopePulses);
            s.message = buf;
            if (time >= m_arrival)
            {
                ++m_pulse;
                if (m_pulse >= settings.glideslopePulses) { s.phase = RendezvousPhase::Final; m_hasFrozen = false; }
                else { m_segmentStart = time; m_arrival = time + m_glidePulseDt; m_hasFrozen = false; }
            }
            break;
        }
        case RendezvousPhase::Final:
        {
            // Sabit kapanma hızı ρ̇_T ile V-bar boyunca; yanal hız, yanal sapmayı τ = 20 s'de sıfırlayacak biçimde
            const double tau = 20.0;
            desired[0] = -rel.r[0] / tau;
            desired[2] = -rel.r[2] / tau;
            desired[1] = std::fabs(settings.glideslopeEndRate);   // −V-bar'dan hedefe doğru (+y)
            haveDesired = true;
            s.timeToWaypoint = std::max(0.0, (-rel.r[1] - settings.contactDistance) / std::fabs(settings.glideslopeEndRate));
            s.waypoint[0] = s.waypoint[2] = 0.0;
            s.waypoint[1] = -settings.contactDistance;
            s.message = "son yaklaşma";
            const double lateral = std::hypot(rel.r[0], rel.r[2]);
            if (-rel.r[1] <= settings.contactDistance)
            {
                const double closing = -s.rangeRate;
                if (closing <= settings.dockSpeedLimit && lateral <= settings.dockLateralLimit)
                {
                    s.phase = RendezvousPhase::Docked;
                    s.message = "kenetlendi";
                }
                else
                {
                    s.phase = RendezvousPhase::Failed;
                    char buf[128];
                    std::snprintf(buf, sizeof buf, "temas sınır dışı: kapanma %.2f m/s, yanal %.2f m", closing, lateral);
                    s.message = buf;
                }
                return s;
            }
            break;
        }
        default:
            break;
        }

        if (haveDesired)
        {
            double gainL[3];
            for (int k = 0; k < 3; ++k) gainL[k] = desired[k] - rel.v[k];
            if (Len(gainL) > settings.deadband)
            {
                RelativeMotion::LvlhToInertial(frame, gainL, s.velocityToGain);
            }
        }
        return s;
    }
}
