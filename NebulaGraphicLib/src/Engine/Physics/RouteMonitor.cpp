#include "RouteMonitor.h"

#include "../Vehicle/VehicleDynamics.h"
#include "CelestialFrame.h"
#include "Ephemeris.h"

#include <cmath>
#include <cstdio>

namespace Nebula
{
    namespace
    {
        // Programdaki hedefli geçiş: en son yakın geçiş yanması ya da düzeltmesi.
        const ApsisBurn* FlybyGoal(const Entity& craft)
        {
            if (!craft.vehicle || !craft.vehicle->maneuvers) return nullptr;
            const std::vector<ApsisBurn>& burns = craft.vehicle->maneuvers->burns;
            for (auto it = burns.rbegin(); it != burns.rend(); ++it)
                if (it->flybyBody >= 0 && !it->fixedImpulse) return &*it;
            return nullptr;
        }
        std::string Kilometres(double m)
        {
            std::string t = std::to_string(std::llround(std::fabs(m) / 1000.0));
            for (int i = int(t.size()) - 3; i > 0; i -= 3) t.insert(size_t(i), " ");
            return t + " km";
        }
        std::string BodyName(int body) { return Ephemeris::Info(static_cast<Ephemeris::Body>(body)).name; }
    }

    void RouteMonitor::Abandon()
    {
        m_done = true;
        m_status = RouteStatus{};
    }

    bool RouteMonitor::Update(const Scene& scene, const Entity& craft, double time, double h, double timeWarp, const ForecastImpulse& impulse, bool pending)
    {
        const ApsisBurn* goal = FlybyGoal(craft);
        if (m_done || !goal || !craft.vehicle || !scene.environment.celestialFrame) return false;
        const double* F = craft.vehicle->appliedForce;
        const double accel = std::sqrt(F[0] * F[0] + F[1] * F[1] + F[2] * F[2]) / std::max(1.0, VehicleDynamics::TotalMass(craft.vehicle->spec, craft.vehicle->state));
        m_pushed += accel * h;
        m_quiet = accel > 1e-4 ? 0.0 : m_quiet + h;
        if (m_status.passes && time > m_status.closestTime) { Abandon(); return false; }
        if (pending || m_quiet < SettleTime) return false;
        constexpr double Disturbed = 0.02;   // m/s: bundan küçük itki yolu ReportStep kadar değiştirmez (Ay yolunda ~1 m/s ≈ yüzlerce km)
        if (time < m_next && m_pushed < Disturbed) return false;
        m_next = time + CheckPeriod * std::max(1.0, timeWarp);
        m_pushed = 0.0;
        ++m_checks;
        m_status.tracked = true;
        m_status.body = goal->flybyBody;
        m_status.targetAltitude = goal->targetAltitude;
        m_status.checkedAt = time;
        Judge(ForecastTrajectory(scene, craft, time, impulse), time);
        return true;
    }

    void RouteMonitor::Judge(const TrajectoryForecast& f, double time)
    {
        RouteStatus& s = m_status;
        const std::string pass = BodyName(s.body) + " geçişi";
        const bool found = f.valid && f.bodyIndex == s.body;
        s.planned = f.planned;
        s.impact = found && f.closestDistance <= f.bodyRadius;
        s.passes = found && !s.impact;
        s.returns = s.passes && f.returns;
        s.altitude = found ? f.closestDistance - f.bodyRadius : 0.0;
        s.closestTime = found ? f.closestTime : 0.0;
        s.returnAltitude = s.returns ? f.returnPeriapsis - f.centerRadius : 0.0;
        if (s.passes && f.closestPassed) { Abandon(); return; }
        (void)time;
        if (!s.passes)
        {
            if (!m_failed) Notify(pass + (s.impact ? " başarısız: yol yüzeye çarpıyor." : " başarısız: yol artık yanından geçmiyor."), true);
            m_failed = true;
            return;
        }
        if (m_failed) { Notify(pass + " yeniden olanaklı: irtifa " + Kilometres(s.altitude) + ".", false); m_reported = 0.0; }
        m_failed = false;
        if (!s.returns)
        {
            if (!m_noReturn) Notify(pass + ": geçişten sonra dönüş yok.", true);
            m_noReturn = true;
            return;
        }
        m_noReturn = false;
        if (s.planned) return;
        const double deviation = s.altitude - s.targetAltitude;
        if (std::fabs(deviation) < ReportStep)
        {
            if (m_reported != 0.0) Notify(pass + " yeniden hedefte: irtifa " + Kilometres(s.altitude) + ".", false);
            m_reported = 0.0;
        }
        else if (std::fabs(deviation - m_reported) >= ReportStep)
        {
            Notify(pass + ": hedeflenen yörüngeden " + Kilometres(deviation) + " sapma. İrtifa " + Kilometres(s.altitude) + " olacak (hedef "
                + Kilometres(s.targetAltitude) + ").", true);
            m_reported = deviation;
        }
    }

    std::vector<Orbital::RescueOption> PlanRescue(const Scene& scene, const Entity& craft, double time)
    {
        std::vector<Orbital::RescueOption> none;
        if (!craft.vehicle || !craft.rigidBody || !scene.environment.celestialFrame) return none;
        const double jd = CelestialFrame::JulianDate(scene.environment, time);
        const std::vector<CelestialFrame::Attractor> list = CelestialFrame::Attractors(scene, jd);
        if (list.empty() || list[0].body != static_cast<int>(Ephemeris::Body::Earth)) return none;
        Orbital::CartesianState s;
        if (!InertialState(scene, craft, jd, s)) return none;
        Orbital::RescueRequest q;
        q.centerGm = list[0].gm;
        q.availableDv = VehicleDynamics::DeltaV(craft.vehicle->spec, craft.vehicle->state);
        if (const ApsisBurn* goal = FlybyGoal(craft))
        {
            q.flyby = static_cast<Ephemeris::Body>(goal->flybyBody);
            q.closestAltitude = goal->targetAltitude;
        }
        return Orbital::PlanRescue(ScenePropagator(scene, list), jd, s, q);
    }
}
