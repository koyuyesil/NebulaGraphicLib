#include "AutonomyTimeline.h"

#include "../Physics/Ephemeris.h"

#include <algorithm>

namespace Nebula
{
    namespace
    {
        std::string BurnName(const ApsisBurn& b, const ManeuverStatus& s)
        {
            if (b.fixedImpulse) return "kurtarma yanması";
            if (b.atTime >= 0.0) return "yol düzeltmesi";
            if (b.flybyBody >= 0) return std::string(Ephemeris::Info(static_cast<Ephemeris::Body>(b.flybyBody)).name) + " geçişi yanması";
            return std::string(b.atApoapsis ? "yerberi " : "yeröte ") + (s.deltaV >= 0.0 ? "yükseltme" : "alçaltma");
        }
    }

    void AutonomyTimeline::UpdateManeuver(MissionTimeline& timeline, const AutonomyTimelineInput& in)
    {
        const ManeuverStatus& s = in.maneuver->Status();
        const ManeuverProgram& program = in.maneuver->Program();
        const bool restarted = s.completedBurns < m_completed || (m_phase == ManeuverPhase::Idle && s.phase != ManeuverPhase::Idle)
            || ((m_phase == ManeuverPhase::Done || m_phase == ManeuverPhase::Failed) && in.maneuver->Active());
        if (restarted) { timeline.DropPendingTasks("yanma"); ++m_program; m_completed = 0; }
        const auto key = [&](int burn, const char* step) { return "yanma" + std::to_string(m_program) + "." + std::to_string(burn) + step; };
        for (; m_completed < s.completedBurns; ++m_completed)
        {
            // Çok kısa yanma iki güncelleme arasında başlayıp bitebilir: adımlar sırayla kapanır.
            for (const char* step : { ".yön", ".ateş", ".kes" }) timeline.CompleteTask(key(m_completed, step), in.met);
            timeline.Ignition(in.met);
        }
        m_phase = s.phase;
        if (s.phase == ManeuverPhase::Failed) { timeline.DropPendingTasks("yanma"); return; }
        if (!in.maneuver->Active() || s.burn >= static_cast<int>(program.burns.size())) return;
        const std::string name = BurnName(program.burns[static_cast<size_t>(s.burn)], s);
        if (s.phase == ManeuverPhase::Burn)
        {
            timeline.CompleteTask(key(s.burn, ".yön"), in.met);
            timeline.CompleteTask(key(s.burn, ".ateş"), in.met);
            timeline.Ignition(in.met);
            if (s.burnRemaining >= 0.0) timeline.PlanTask(key(s.burn, ".kes"), "Motor kesme", in.met + s.burnRemaining);
        }
        else if (s.burnDuration > 0.0 && (s.phase == ManeuverPhase::Coast || s.phase == ManeuverPhase::Orient))
        {
            const double ignition = in.met + s.timeToBurn;
            if (s.phase == ManeuverPhase::Orient) timeline.CompleteTask(key(s.burn, ".yön"), in.met);
            timeline.PlanTask(key(s.burn, ".yön"), "Yanma yönelimi", ignition - program.leadTime);
            if (!timeline.IgnitionPlanned(ignition)) timeline.PlanTask(key(s.burn, ".ateş"), "Ateşleme: " + name, ignition);
            timeline.PlanTask(key(s.burn, ".kes"), "Motor kesme", ignition + s.burnDuration);
        }
    }

    void AutonomyTimeline::UpdateEntry(MissionTimeline& timeline, const AutonomyTimelineInput& in)
    {
        const EntryStatus& s = in.entry->Status();
        const EntryProgram& p = in.entry->Program();
        if (s.phase == EntryPhase::Idle) return;
        if (s.phase == EntryPhase::Failed) { timeline.DropPendingTasks("giriş"); return; }
        const bool afterCorrection = s.phase >= EntryPhase::AwaitSeparation;
        if (afterCorrection || s.corrections > 0) timeline.CompleteTask("giriş.düzeltme", in.met);
        else timeline.PlanTask("giriş.düzeltme", "Dönüş düzeltme yanması", in.met - in.time + p.correctionTime);
        if (!s.prediction.entry) return;
        const double interface = in.met + s.prediction.timeToInterface;
        if (s.separated) timeline.CompleteTask("giriş.ayrılma", in.met);
        else timeline.PlanTask("giriş.ayrılma", "Servis modülü ayrılması", interface - p.separationLead);
        if (s.phase >= EntryPhase::RaiseBurn) timeline.CompleteTask("giriş.ince", in.met);
        else timeline.PlanTask("giriş.ince", "Giriş açısı ince ayarı", interface - p.raiseLead);
        timeline.PlanTask("giriş.arayüz", "Atmosfere giriş", interface);
    }

    void AutonomyTimeline::Update(MissionTimeline& timeline, const AutonomyTimelineInput& in)
    {
        if (!timeline.Valid()) return;
        if (in.maneuver) UpdateManeuver(timeline, in);
        if (in.entry) UpdateEntry(timeline, in);
        // Kuyruk Güneş'e: süzülüş kipi etkinken açı büyükse dönüş sürüyor demektir.
        const std::string turn = "güneş" + std::to_string(m_turn);
        if (!in.sunTail) { if (m_turning) { timeline.DropPendingTasks("güneş"); m_turning = false; } return; }
        if (in.tailAngleDeg > AlignedDeg)
        {
            m_turning = true;
            timeline.PlanTask(turn, "Kuyruk Güneş'e · paneller izliyor", in.met + in.tailAngleDeg / std::max(in.turnRateDeg, 1e-3));
        }
        else if (m_turning)
        {
            timeline.CompleteTask(turn, in.met);
            m_turning = false;
            ++m_turn;
        }
    }
}
