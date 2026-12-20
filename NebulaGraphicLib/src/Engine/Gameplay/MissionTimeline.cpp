#include "MissionTimeline.h"

#include "../Vehicle/Appendages.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace
    {
        const Entity* Named(const Scene& scene, const std::string& name)
        {
            for (const Entity& e : scene.Entities())
                if (e.name == name) return &e;
            return nullptr;
        }

        bool StageSeparated(const Scene& scene, const std::string& name)
        {
            for (const Entity& e : scene.Entities())
            {
                if (!e.vehicle) continue;
                // Katlar sırayla atılır: sırası bağlı ilk kattan önce olan kat ayrılmıştır (ayırma motoru olsun olmasın).
                const auto& stages = e.vehicle->spec.stages;
                for (size_t i = 0; i < stages.size(); ++i)
                    if (stages[i].entity == name && int(i) < e.vehicle->state.firstAttached) return true;
            }
            return false;
        }
    }

    void MissionTimeline::SetEvents(std::vector<TimelineEvent> events)
    {
        std::stable_sort(events.begin(), events.end(), [](const TimelineEvent& a, const TimelineEvent& b) { return a.plannedMet < b.plannedMet; });
        m_events = std::move(events);
        m_lastMet = -1e30;
    }

    void MissionTimeline::Reset()
    {
        for (TimelineEvent& e : m_events)
        {
            e.status = TimelineEvent::Status::Pending;
            e.actualMet = -1.0;
            e.peak = e.peakMet = 0.0;
            e.armed = false;
        }
        m_lastMet = -1e30;
    }

    double MissionTimeline::Tolerance(double plannedMet)
    {
        return std::clamp(0.03 * std::fabs(plannedMet), 5.0, 120.0);
    }

    double MissionTimeline::Met(const Scene& scene, double sceneTime) const
    {
        return (scene.environment.epochJd - m_launchJd) * 86400.0 + sceneTime;
    }

    void MissionTimeline::Update(const Scene& scene, double sceneTime)
    {
        if (!Valid()) return;
        const double met = Met(scene, sceneTime);
        // Sahne baştan açıldı (MET geri gitti): bu MET'ten sonraki olaylar yeniden beklenir; öncekiler sahnenin kurgusunda
        // gerçekleşmiş sayılır (bölüm sahnesi kendinden önceki aşamaları geçmiş olarak başlar).
        if (met + 1.0 < m_lastMet || m_lastMet < -1e29)
        {
            for (TimelineEvent& e : m_events)
            {
                e.peak = e.peakMet = 0.0;
                e.armed = false;
                if (e.plannedMet < met) { e.status = TimelineEvent::Status::Done; e.actualMet = e.plannedMet; }
                else { e.status = TimelineEvent::Status::Pending; e.actualMet = -1.0; }
            }
        }
        m_lastMet = met;
        for (TimelineEvent& e : m_events)
        {
            if (e.status != TimelineEvent::Status::Pending && e.status != TimelineEvent::Status::Missed) continue;
            const double tol = Tolerance(e.plannedMet);
            const size_t colon = e.detect.find(':');
            const std::string kind = colon == std::string::npos ? e.detect : e.detect.substr(0, colon);
            const std::string arg = colon == std::string::npos ? std::string() : e.detect.substr(colon + 1);
            bool hit = false;
            double when = met;
            if (kind.empty()) hit = met >= e.plannedMet;
            else if (kind == "separation") hit = StageSeparated(scene, arg);
            else if (kind == "liftoff" || kind == "maxq" || kind == "cutoff")
            {
                const Entity* v = Named(scene, arg);
                if (v && v->vehicle)
                {
                    const VehicleComponent& vc = *v->vehicle;
                    if (kind == "liftoff") hit = met >= -1.0 && vc.air.valid && vc.air.airspeed > 2.0;
                    else if (kind == "maxq")
                    {
                        const double q = vc.air.valid ? vc.air.dynamicPressure : 0.0;
                        if (q > e.peak) { e.peak = q; e.peakMet = met; }
                        if (e.peak > 1000.0 && q < 0.97 * e.peak) { hit = true; when = e.peakMet; }
                    }
                    else
                    {
                        if (met > 60.0 && vc.state.throttle > 0.5f) e.armed = true;
                        if (e.armed && vc.state.throttle <= 0.0f) hit = true;
                    }
                }
            }
            else if (kind == "deploy" || kind == "deploystart")
            {
                const Entity* a = Named(scene, arg);
                if (a && a->appendage)
                {
                    const double f = Appendages::DeployFraction(*a->appendage, sceneTime);
                    hit = kind == "deploy" ? f >= 1.0 : f > 0.0;
                }
            }
            if (hit)
            {
                e.actualMet = kind.empty() ? e.plannedMet : when;
                e.status = std::fabs(e.actualMet - e.plannedMet) <= tol ? TimelineEvent::Status::Done : TimelineEvent::Status::Off;
            }
            else if (!kind.empty() && met > e.plannedMet + tol) e.status = TimelineEvent::Status::Missed;
        }
    }
}
