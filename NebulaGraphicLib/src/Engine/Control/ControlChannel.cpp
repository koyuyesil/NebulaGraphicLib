#include "ControlChannel.h"

#include <cmath>

namespace Nebula
{
    const char* ControlSourceName(ControlSource source)
    {
        switch (source)
        {
        case ControlSource::Human: return "İnsan";
        case ControlSource::Script: return "Betik";
        case ControlSource::Autonomy: return "Otonomi";
        case ControlSource::External: return "Dış yapay zekâ";
        default: return "?";
        }
    }

    bool VehicleCommand::HasTranslate(float deadzone) const
    {
        for (float t : translate) if (std::fabs(t) > deadzone) return true;
        return false;
    }
    bool VehicleCommand::HasRotate(float deadzone) const
    {
        for (float r : rotate) if (std::fabs(r) > deadzone) return true;
        return false;
    }
    bool VehicleCommand::HasDiscrete() const
    {
        return attitudeMode >= 0 || cycleTarget != 0 || separateStage || makePlan || clearPlan || startRendezvous
            || stopRendezvous || timeWarpStep != 0 || fineControl >= 0 || selectWeapon >= 0 || cycleWeapon != 0 || aimAssist >= 0
            || abilities != 0 || flightAssist >= 0 || cabinUse || cabinLights >= 0 || rescue != 0;
    }

    void ControlChannel::Reset()
    {
        for (int i = 0; i < SourceCount; ++i) { m_commands[i] = VehicleCommand{}; m_has[i] = false; }
        m_controller = ControlSource::Human;
        m_record.clear();
    }

    void ControlChannel::Submit(ControlSource source, const VehicleCommand& command)
    {
        const int i = static_cast<int>(source);
        if (i < 0 || i >= SourceCount) return;
        m_commands[i] = command;
        m_has[i] = true;
    }

    VehicleCommand ControlChannel::Resolve(bool* humanOverride)
    {
        constexpr float Deadzone = 0.05f;
        const int human = static_cast<int>(ControlSource::Human);
        const int ctrl = static_cast<int>(m_controller);
        VehicleCommand out = m_has[ctrl] ? m_commands[ctrl] : VehicleCommand{};
        // Ayrık istekleri sıfırla, sonra bütün kaynaklardan (insan en son: çakışmada geçerli) birleştir.
        out.attitudeMode = -1; out.cycleTarget = 0; out.separateStage = false; out.makePlan = out.clearPlan = false;
        out.startRendezvous = out.stopRendezvous = false; out.timeWarpStep = 0; out.fineControl = -1;
        out.selectWeapon = -1; out.cycleWeapon = 0; out.aimAssist = -1; out.abilities = 0; out.flightAssist = -1;
        out.cabinUse = false; out.cabinLights = -1; out.rescue = 0;
        // Yön komutu yalnız etkin denetleyiciden (sürekli girdi gibi); insan elle dönme verirse geçersiz.
        bool overridden[7] = {};
        if (ctrl != human && m_has[human])
        {
            const VehicleCommand& h = m_commands[human];
            if (h.throttle > 0.0f) { out.throttle = h.throttle; out.burnTime = h.burnTime; overridden[0] = true; }
            for (int k = 0; k < 3; ++k)
            {
                if (std::fabs(h.translate[k]) > Deadzone) { out.translate[k] = h.translate[k]; out.burnTime = h.burnTime; overridden[1 + k] = true; }
                if (std::fabs(h.rotate[k]) > Deadzone) { out.rotate[k] = h.rotate[k]; overridden[4 + k] = true; }
            }
            for (int k = 0; k < 2; ++k)
                if (std::fabs(h.cabinMove[k]) > Deadzone) out.cabinMove[k] = h.cabinMove[k];
            if (std::fabs(h.cabinPad) > Deadzone) out.cabinPad = h.cabinPad;
        }
        auto mergeDiscrete = [&](const VehicleCommand& c) {
            if (c.attitudeMode >= 0) out.attitudeMode = c.attitudeMode;
            if (c.cycleTarget != 0) out.cycleTarget = c.cycleTarget;
            if (c.timeWarpStep != 0) out.timeWarpStep = c.timeWarpStep;
            if (c.fineControl >= 0) out.fineControl = c.fineControl;
            if (c.selectWeapon >= 0) out.selectWeapon = c.selectWeapon;
            if (c.cycleWeapon != 0) out.cycleWeapon = c.cycleWeapon;
            if (c.aimAssist >= 0) out.aimAssist = c.aimAssist;
            out.abilities |= c.abilities;
            if (c.flightAssist >= 0) out.flightAssist = c.flightAssist;
            out.cabinUse = out.cabinUse || c.cabinUse;
            if (c.cabinLights >= 0) out.cabinLights = c.cabinLights;
            if (c.rescue != 0) out.rescue = c.rescue;
            out.cabinButton = out.cabinButton || c.cabinButton;
            out.fire = out.fire || c.fire;   // ateş: herhangi bir kaynak isterse
            out.separateStage = out.separateStage || c.separateStage;
            out.makePlan = out.makePlan || c.makePlan;
            out.clearPlan = out.clearPlan || c.clearPlan;
            out.startRendezvous = out.startRendezvous || c.startRendezvous;
            out.stopRendezvous = out.stopRendezvous || c.stopRendezvous;
        };
        for (int i = 0; i < SourceCount; ++i) if (i != human && m_has[i]) mergeDiscrete(m_commands[i]);
        if (m_has[human]) mergeDiscrete(m_commands[human]);
        if (humanOverride) for (int i = 0; i < 7; ++i) humanOverride[i] = overridden[i];
        for (int i = 0; i < SourceCount; ++i) m_has[i] = false;
        if (recording) m_record.push_back(out);
        return out;
    }
}
