#include "PilotAssist.h"

#include "../Math/CelestialMath.h"
#include "../Orbital/Kepler.h"
#include "../Orbital/Lambert.h"
#include "../Physics/CelestialFrame.h"
#include "../Physics/Ephemeris.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        double Dot(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        double Len(const double* a) { return std::sqrt(Dot(a, a)); }
        void Cross(const double* a, const double* b, double* o)
        {
            o[0] = a[1] * b[2] - a[2] * b[1];
            o[1] = a[2] * b[0] - a[0] * b[2];
            o[2] = a[0] * b[1] - a[1] * b[0];
        }
        bool Unit(const double* a, double* o, double minLength = 1e-9)
        {
            const double l = Len(a);
            if (l <= minLength) return false;
            for (int k = 0; k < 3; ++k) o[k] = a[k] / l;
            return true;
        }

        // Klavye (Windows sanal tuş kodları)
        constexpr int KeyTab = 0x09, KeyShift = 0x10, KeyP = 0x50, KeyT = 0x54, KeyO = 0x4F;
        constexpr AttitudeMode DigitModes[10] = {   // '0'..'9'
            AttitudeMode::Maneuver, AttitudeMode::Prograde, AttitudeMode::Retrograde, AttitudeMode::Normal, AttitudeMode::AntiNormal,
            AttitudeMode::RadialOut, AttitudeMode::RadialIn, AttitudeMode::Target, AttitudeMode::AntiTarget, AttitudeMode::KillRelative };

        double Mu(const Entity& center) { return Scene::GravitationalConstant * center.rigidBody->mass; }

        void ApplyTranspose(const double m[9], const double v[3], double o[3])
        {
            for (int k = 0; k < 3; ++k) o[k] = m[k] * v[0] + m[3 + k] * v[1] + m[6 + k] * v[2];
        }
    }

    const char* AttitudeModeName(AttitudeMode mode)
    {
        switch (mode)
        {
        case AttitudeMode::Manual: return "elle";
        case AttitudeMode::Hold: return "SAS (dönmeyi durdur)";
        case AttitudeMode::Prograde: return "ileri";
        case AttitudeMode::Retrograde: return "geri";
        case AttitudeMode::Normal: return "normal";
        case AttitudeMode::AntiNormal: return "ters normal";
        case AttitudeMode::RadialOut: return "radyal dışa";
        case AttitudeMode::RadialIn: return "radyal içe";
        case AttitudeMode::Target: return "hedefe";
        case AttitudeMode::AntiTarget: return "hedeften";
        case AttitudeMode::KillRelative: return "göreli hızı sıfırla";
        case AttitudeMode::Maneuver: return "manevra (plan Δv)";
        default: return "";
        }
    }

    void AttitudeControl(const AttitudeControlInput& in, double u[3])
    {
        constexpr double Tau = 1.5;       // s: küçük açılarda yönelim hatasının zaman sabiti
        constexpr double RateTau = 0.25;  // s: hız döngüsünün zaman sabiti
        double wd[3] = { 0.0, 0.0, 0.0 };
        if (in.hasDirection)
        {
            const double* R = in.bodyToWorld;
            double a[3], d[3], e[3];
            for (int k = 0; k < 3; ++k) a[k] = R[k * 3] * in.axis[0] + R[k * 3 + 1] * in.axis[1] + R[k * 3 + 2] * in.axis[2];
            if (Unit(in.direction, d) && Unit(a, a))
            {
                Cross(a, d, e);
                const double s = Len(e), c = Dot(a, d);
                const double theta = std::atan2(s, c);
                double eb[3] = { 0.0, 0.0, 0.0 };
                bool haveAxis = false;
                if (s > 1e-9)
                {
                    for (int k = 0; k < 3; ++k) e[k] /= s;
                    ApplyTranspose(R, e, eb);
                    haveAxis = true;
                }
                else if (c < 0.0)
                {
                    // Tam ters yön: itki eksenine dik herhangi bir eksen.
                    const double ref[3] = { std::fabs(in.axis[0]) < 0.9 ? 1.0 : 0.0, std::fabs(in.axis[0]) < 0.9 ? 0.0 : 1.0, 0.0 };
                    Cross(in.axis, ref, eb);
                    haveAxis = Unit(eb, eb);
                }
                if (haveAxis)
                {
                    double alpha = HUGE_VAL;
                    for (int k = 0; k < 3; ++k) alpha = std::min(alpha, in.maxTorque[k] / std::max(in.inertia[k], 1e-9));
                    alpha *= 0.5;   // ivme payı (eksenler arası bölünme ve sönüm için)
                    const double mag = std::min({ in.maxRate, theta / Tau, std::sqrt(2.0 * alpha * theta) });
                    for (int k = 0; k < 3; ++k) wd[k] = mag * eb[k];
                }
            }
        }
        for (int k = 0; k < 3; ++k)
        {
            const double cmd = in.inertia[k] * (wd[k] - in.omega[k]) / (RateTau * std::max(in.maxTorque[k], 1e-9));
            u[k] = std::clamp(cmd, -1.0, 1.0);
        }
    }

    void PilotAssist::Reset()
    {
        target = InvalidEntity;
        mode = AttitudeMode::Hold;
        m_relative = RelativeState{};
        m_orbit = OrbitSummary{};
        m_plan = TransferPlan{};
        m_notice.clear();
        m_stateValid = false;
        m_guidance.Stop();
    }

    bool PilotAssist::StartRendezvous(double time)
    {
        if (target == InvalidEntity) { m_notice = "otonom yaklaşma: önce hedef seçin (Tab)"; return false; }
        if (m_plan.phase != PlanPhase::None) ClearPlan();
        m_guidance.Start(time);
        mode = AttitudeMode::Target;
        m_notice.clear();
        return true;
    }

    void PilotAssist::StopRendezvous()
    {
        if (m_guidance.Active()) mode = AttitudeMode::Hold;
        m_guidance.Stop();
    }

    bool PilotAssist::RendezvousCommand(double out[3]) const
    {
        const RendezvousStatus& s = m_guidance.Status();
        for (int k = 0; k < 3; ++k) out[k] = s.velocityToGain[k];
        return m_guidance.Active() && (out[0] != 0.0 || out[1] != 0.0 || out[2] != 0.0);
    }

    void PilotAssist::SetMode(AttitudeMode m)
    {
        mode = m;
        m_notice.clear();
    }

    void PilotAssist::ManualOverride()
    {
        if (mode != AttitudeMode::Manual && mode != AttitudeMode::Hold) mode = AttitudeMode::Hold;
    }

    void PilotAssist::HandleInput(const Scene& scene, const ScriptInputState& keys, double time)
    {
        const bool shift = keys.down[KeyShift];
        if (keys.pressed[KeyTab]) CycleTarget(scene, shift ? -1 : 1);
        if (keys.pressed[KeyT]) SetMode(mode == AttitudeMode::Manual ? AttitudeMode::Hold : AttitudeMode::Manual);
        for (int d = 0; d < 10; ++d)
            if (keys.pressed[0x30 + d]) SetMode(mode == DigitModes[d] ? AttitudeMode::Hold : DigitModes[d]);
        if (keys.pressed[KeyO])
        {
            if (m_guidance.Active()) StopRendezvous();
            else StartRendezvous(time);
        }
        if (keys.pressed[KeyP])
        {
            if (shift) ClearPlan();
            else MakePlan(scene, time);
        }
    }

    void PilotAssist::CycleTarget(const Scene& scene, int direction)
    {
        // Adaylar: işaretli etkin nesneler (araç hariç), araca uzaklığa göre sıralı; sonda "hedef yok".
        const Entity* self = scene.Find(vehicle);
        struct Candidate { EntityId id; double distance; };
        std::vector<Candidate> list;
        for (const Entity& e : scene.Entities())
        {
            if (!e.active || !e.marker || e.id == vehicle) continue;
            double d = 0.0;
            if (self)
            {
                const double dx = e.transform.position.x - self->transform.position.x, dy = e.transform.position.y - self->transform.position.y,
                    dz = e.transform.position.z - self->transform.position.z;
                d = std::sqrt(dx * dx + dy * dy + dz * dz);
            }
            list.push_back({ e.id, d });
        }
        std::stable_sort(list.begin(), list.end(), [](const Candidate& a, const Candidate& b) { return a.distance < b.distance; });
        const int n = static_cast<int>(list.size()) + 1;   // + "hedef yok"
        int current = n - 1;
        for (int i = 0; i < static_cast<int>(list.size()); ++i) if (list[i].id == target) current = i;
        const int next = ((current + direction) % n + n) % n;
        target = next == n - 1 ? InvalidEntity : list[static_cast<size_t>(next)].id;
        if (m_plan.phase != PlanPhase::None) ClearPlan();
        if (m_guidance.Active()) StopRendezvous();
        m_notice.clear();
    }

    bool PilotAssist::VehicleState(const Scene& scene, double jd, double r[3], double v[3]) const
    {
        const Entity* self = scene.Find(vehicle);
        return self && self->active && CelestialFrame::LocalState(scene, *self, jd, r, v);
    }

    void PilotAssist::Update(const Scene& scene, double time)
    {
        const double jd = CelestialFrame::JulianDate(scene.environment, time);
        m_stateValid = VehicleState(scene, jd, m_r, m_vSurface);
        m_orbit = OrbitSummary{};
        m_relative = RelativeState{};
        m_geometry = RendezvousGeometry{};
        const Entity* center = CelestialFrame::FindCenter(scene);
        if (!m_stateValid || !center) { if (m_plan.phase != PlanPhase::None) ClearPlan(); return; }
        const CelestialFrame::FrameState f = CelestialFrame::FrameAt(scene.environment, jd);

        double orbitPole[3] = { 0.0, 1.0, 0.0 };   // baskın cismin dönme kutbu (sahne eksenleri)
        // Yörünge özeti: etki alanının sahibi etrafında iki cisim (yamalı konik; Dünya merkezli sahnede Ay'a yakınken Ay)
        {
            const std::vector<CelestialFrame::Attractor> list = CelestialFrame::Attractors(scene, jd);
            CelestialFrame::OrbitState os;
            if (!CelestialFrame::OrbitStateAt(scene, list, f, m_r, m_vSurface, os))
            {
                if (m_plan.phase != PlanPhase::None) ClearPlan();
                m_stateValid = false;
                return;
            }
            const int index = os.index;
            const CelestialFrame::Attractor& a = list[static_cast<size_t>(index)];
            for (int k = 0; k < 3; ++k) { m_rOrbit[k] = os.r[k]; m_vInertialLocal[k] = os.v[k]; }
            const double mu = a.gm, radius = a.radius;
            double rp = 0.0, ra = 0.0, e = 0.0;
            Kepler::Apsides(mu, m_rOrbit, m_vInertialLocal, rp, ra, e);
            m_orbit.valid = true;
            m_orbit.body = a.entity ? a.entity->name : std::string();
            m_orbit.bodyEntity = a.entity ? a.entity->id : InvalidEntity;
            m_orbit.altitude = Len(m_rOrbit) - radius;
            for (int k = 0; k < 3; ++k) m_orbit.bodyCenter[k] = os.attractorPosition[k];
            m_orbit.bodyRadius = radius;
            {
                // Eğim: açısal momentum ile cismin dönme kutbu arasındaki açı (Curtis Alg. 4.2, i = acos(h_K / |h|)).
                double h[3];
                double* pole = orbitPole;
                Cross(m_rOrbit, m_vInertialLocal, h);
                if (scene.environment.celestialFrame && a.body >= 0)
                {
                    double poleRa = 0.0, dec = 0.0, w = 0.0;
                    Ephemeris::Orientation(static_cast<Ephemeris::Body>(a.body), jd, poleRa, dec, w);
                    const double d2r = Pi / 180.0;
                    const double pe[3] = { std::cos(dec * d2r) * std::cos(poleRa * d2r), std::cos(dec * d2r) * std::sin(poleRa * d2r), std::sin(dec * d2r) };
                    for (int k = 0; k < 3; ++k) pole[k] = f.toLocal[k * 3] * pe[0] + f.toLocal[k * 3 + 1] * pe[1] + f.toLocal[k * 3 + 2] * pe[2];
                }
                const double hl = Len(h);
                m_orbit.inclinationDeg = hl > 0.0 ? std::acos(std::clamp(Dot(h, pole) / hl, -1.0, 1.0)) * 180.0 / Pi : 0.0;
            }
            m_orbit.periapsisAltitude = rp - radius;
            m_orbit.apoapsisAltitude = ra == HUGE_VAL ? HUGE_VAL : ra - radius;
            m_orbit.eccentricity = e;
            m_orbit.orbitalSpeed = Len(m_vInertialLocal);
            m_orbit.surfaceSpeed = Len(m_vSurface);
            m_orbit.surfaceFrame = index == 0 && m_orbit.altitude < SurfaceFrameAltitude;   // yüzey hızı yalnız merkezde tanımlı
        }

        // Hedefe göre (eylemsiz göreli hız: v_t − v + ω × Δr)
        if (const Entity* t = scene.Find(target); t && t->active)
        {
            double rt[3], vt[3];
            if (CelestialFrame::LocalState(scene, *t, jd, rt, vt))
            {
                RelativeState& s = m_relative;
                for (int k = 0; k < 3; ++k) s.r[k] = rt[k] - m_r[k];
                double wd[3];
                Cross(f.omega, s.r, wd);
                for (int k = 0; k < 3; ++k) s.v[k] = vt[k] - m_vSurface[k] + wd[k];
                s.valid = true;
                s.distance = Len(s.r);
                s.speed = Len(s.v);
                s.closingSpeed = s.distance > 0.0 ? -Dot(s.r, s.v) / s.distance : 0.0;
                const double v2 = Dot(s.v, s.v);
                s.closestTime = v2 > 1e-12 ? std::max(0.0, -Dot(s.r, s.v) / v2) : 0.0;
                double c[3];
                for (int k = 0; k < 3; ++k) c[k] = s.r[k] + s.v[k] * s.closestTime;
                s.closestDistance = Len(c);
            }
        }
        else target = InvalidEntity;
        UpdatePlan(scene, time);

        // Buluşma geometrisi ve otonom yaklaşma: araç ve hedef aynı baskın çekiciye göre (eylemsiz hız, sahne eksenleri)
        m_geometry = RendezvousGeometry{};
        const Entity* tgt = target != InvalidEntity ? scene.Find(target) : nullptr;
        double rt[3], vt[3];
        CelestialFrame::OrbitState oc, ot;
        bool sameBody = false;
        if (tgt && tgt->active && CelestialFrame::LocalState(scene, *tgt, jd, rt, vt))
        {
            const std::vector<CelestialFrame::Attractor> list = CelestialFrame::Attractors(scene, jd);
            sameBody = CelestialFrame::OrbitStateAt(scene, list, f, m_r, m_vSurface, oc) && CelestialFrame::OrbitStateAt(scene, list, f, rt, vt, ot)
                && oc.index == ot.index;
            // Buluşma yalnız yörüngedeki hedefle anlamlıdır: hedefin oskülatör yörüngesi yüzeye değmemeli (yerberi > yarıçap).
            // Yüzeydeki bir pist ya da balistik bir araç için LVLH ve yörünge karşılaştırması anlamsızdır.
            if (sameBody)
            {
                double rp = 0.0, ra = 0.0, e = 0.0;
                Kepler::Apsides(ot.gm, ot.r, ot.v, rp, ra, e);
                sameBody = rp > ot.radius;
            }
        }
        if (sameBody)
        {
            RendezvousGeometry& g = m_geometry;
            RelativeMotion::Frame lf;
            if (RelativeMotion::Relative(ot.r, ot.v, oc.r, oc.v, g.lvlh) && RelativeMotion::LvlhFrame(ot.r, ot.v, lf)
                && RelativeMotion::Compare(oc.gm, ot.r, ot.v, oc.r, oc.v, g.compare))
            {
                g.valid = true;
                for (int k = 0; k < 9; ++k) g.axes[k] = lf.Q[k];
                g.meanMotion = lf.omega;
                double rp = 0.0, ra = 0.0, e = 0.0;
                Kepler::Apsides(oc.gm, ot.r, ot.v, rp, ra, e);
                g.targetPeriapsisAltitude = rp - oc.radius;
                g.targetApoapsisAltitude = ra == HUGE_VAL ? HUGE_VAL : ra - oc.radius;
                double h[3];
                Cross(ot.r, ot.v, h);
                const double hl = Len(h);
                g.targetInclinationDeg = hl > 0.0 ? std::acos(std::clamp(Dot(h, orbitPole) / hl, -1.0, 1.0)) * 180.0 / Pi : 0.0;
                auto sma = [&](const double r[3], const double v[3]) {
                    const double energy = Dot(v, v) / 2.0 - oc.gm / Len(r);
                    return energy < 0.0 ? -oc.gm / (2.0 * energy) : HUGE_VAL;
                };
                g.targetSemiMajorAxis = sma(ot.r, ot.v);
                g.semiMajorAxis = sma(oc.r, oc.v);
            }
        }
        if (m_guidance.Active())
        {
            if (!sameBody)
            {
                StopRendezvous();
                m_notice = "otonom yaklaşma durdu: hedef yok, yörüngede değil ya da başka cismin etki alanında";
            }
            else
            {
                const RendezvousStatus& s = m_guidance.Update(oc.gm, ot.r, ot.v, oc.r, oc.v, time);
                if (s.phase == RendezvousPhase::Docked || s.phase == RendezvousPhase::Failed)
                {
                    m_notice = std::string("otonom yaklaşma: ") + s.message;
                    if (s.phase == RendezvousPhase::Docked) mode = AttitudeMode::Hold;
                }
            }
        }
    }

    bool PilotAssist::VelocityDirection(double dir[3]) const
    {
        if (!m_stateValid) return false;
        return Unit(m_orbit.surfaceFrame ? m_vSurface : m_vInertialLocal, dir, 0.05);
    }

    bool PilotAssist::ReferenceDirection(const Scene& scene, double time, double dir[3]) const
    {
        (void)scene; (void)time;
        if (!m_stateValid) return false;
        double h[3];
        switch (mode)
        {
        case AttitudeMode::Prograde: return VelocityDirection(dir);
        case AttitudeMode::Retrograde:
            if (!VelocityDirection(dir)) return false;
            for (int k = 0; k < 3; ++k) dir[k] = -dir[k];
            return true;
        case AttitudeMode::Normal:
        case AttitudeMode::AntiNormal:
            Cross(m_rOrbit, m_vInertialLocal, h);
            if (!Unit(h, dir)) return false;
            if (mode == AttitudeMode::AntiNormal) for (int k = 0; k < 3; ++k) dir[k] = -dir[k];
            return true;
        case AttitudeMode::RadialOut:
        case AttitudeMode::RadialIn:
            if (!Unit(m_rOrbit, dir)) return false;
            if (mode == AttitudeMode::RadialIn) for (int k = 0; k < 3; ++k) dir[k] = -dir[k];
            return true;
        case AttitudeMode::Target:
        case AttitudeMode::AntiTarget:
            if (!m_relative.valid || !Unit(m_relative.r, dir)) return false;
            if (mode == AttitudeMode::AntiTarget) for (int k = 0; k < 3; ++k) dir[k] = -dir[k];
            return true;
        case AttitudeMode::KillRelative:
            return m_relative.valid && Unit(m_relative.v, dir, 0.01);
        case AttitudeMode::Maneuver:
            return m_plan.phase != PlanPhase::None && Unit(m_plan.dv, dir, 0.01);
        default:
            return false;
        }
    }

    void PilotAssist::ClearPlan()
    {
        m_plan = TransferPlan{};
        if (mode == AttitudeMode::Maneuver) mode = AttitudeMode::Hold;
    }

    bool PilotAssist::MakePlan(const Scene& scene, double time)
    {
        ClearPlan();
        const Entity* center = CelestialFrame::FindCenter(scene);
        const Entity* t = scene.Find(target);
        if (!center || !t || !m_stateValid) { m_notice = "Plan için hedef seçin (Tab)."; return false; }
        const double mu = Mu(*center);
        const double jd = CelestialFrame::JulianDate(scene.environment, time);
        const CelestialFrame::FrameState f = CelestialFrame::FrameAt(scene.environment, jd);
        double rt[3], vt[3];
        if (!CelestialFrame::LocalState(scene, *t, jd, rt, vt)) return false;
        Kepler::State c, s;
        CelestialFrame::LocalToInertial(f, m_r, m_vSurface, c.r, c.v);
        CelestialFrame::LocalToInertial(f, rt, vt, s.r, s.v);
        double rp = 0.0, ra = 0.0, e = 0.0;
        Kepler::Apsides(mu, s.r, s.v, rp, ra, e);
        if (e >= 1.0) { m_notice = "Hedef bu cismin etrafında yörüngede değil: plan yok."; return false; }
        const double a = 0.5 * (rp + ra);
        const double period = 2.0 * Pi * std::sqrt(a * a * a / mu);
        const double minRadius = CelestialFrame::SurfaceBound(*center) + 2000.0;
        double normal[3];
        Cross(c.r, c.v, normal);
        if (Len(normal) < 1e-6) Cross(s.r, s.v, normal);

        double bestCost = HUGE_VAL, bestTof = 0.0;
        for (int i = 1; i <= 200; ++i)
        {
            const double tof = period * (0.005 * i);
            Kepler::State arrive;
            if (!Kepler::Propagate(mu, s, tof, arrive)) continue;
            double v1[3], v2[3];
            if (!Lambert::Solve(mu, c.r, arrive.r, tof, normal, v1, v2)) continue;
            // Yol boyunca yüzeye çarpma denetimi
            bool clear = true;
            Kepler::State k0;
            for (int m = 0; m < 3; ++m) { k0.r[m] = c.r[m]; k0.v[m] = v1[m]; }
            for (int j = 1; j < 32 && clear; ++j)
            {
                Kepler::State p;
                if (!Kepler::Propagate(mu, k0, tof * j / 32.0, p) || Len(p.r) < minRadius) clear = false;
            }
            if (!clear) continue;
            double d1[3], d2[3];
            for (int m = 0; m < 3; ++m) { d1[m] = v1[m] - c.v[m]; d2[m] = arrive.v[m] - v2[m]; }
            const double cost = Len(d1) + Len(d2);
            if (cost < bestCost) { bestCost = cost; bestTof = tof; }
        }
        if (bestTof <= 0.0) { m_notice = "Uygun aktarım bulunamadı (yüzeye çarpıyor ya da tek turda erişilemiyor)."; return false; }
        {
            Kepler::State arrive;
            double v1[3], v2[3];
            if (!Kepler::Propagate(mu, s, bestTof, arrive) || !Lambert::Solve(mu, c.r, arrive.r, bestTof, normal, v1, v2)) return false;
            m_plan.idealEpoch = time;
            for (int k = 0; k < 3; ++k) { m_plan.idealR[k] = c.r[k]; m_plan.idealV[k] = v1[k]; }
            // Tünel genişliği problemin ölçeğinden: başlangıç ile varış noktası arasındaki doğru uzaklık (yol boyu değil;
            // bir turluk evreleme aktarımında yol çok uzundur ama hedeflenen sapma küçüktür).
            const double chord[3] = { arrive.r[0] - c.r[0], arrive.r[1] - c.r[1], arrive.r[2] - c.r[2] };
            m_plan.tubeHalfWidth = tube.HalfWidth(Len(chord));
        }
        m_plan.phase = PlanPhase::Transfer;
        m_plan.arrivalTime = time + bestTof;
        m_notice.clear();
        UpdatePlan(scene, time);
        return true;
    }

    void PilotAssist::UpdatePlan(const Scene& scene, double time)
    {
        if (m_plan.phase == PlanPhase::None) return;
        if (!m_relative.valid) { ClearPlan(); return; }
        const double remaining = m_plan.arrivalTime - time;
        if (m_plan.phase == PlanPhase::Approach || m_relative.distance < ApproachDistance || remaining < 1.0)
        {
            // Yanaşma: göreli hızı sıfırla (hedefe doğru yaklaşma hızı oyuncunun elinde).
            m_plan.phase = PlanPhase::Approach;
            for (int k = 0; k < 3; ++k) { m_plan.dv[k] = m_relative.v[k]; m_plan.arrivalDv[k] = 0.0; }
            m_plan.route.clear();
            m_plan.predicted.clear();
            m_plan.predictedInside.clear();
            m_plan.frames.clear();
            m_plan.vehicleOffset = RouteTube::Offset{};
            return;
        }
        const Entity* center = CelestialFrame::FindCenter(scene);
        const Entity* t = scene.Find(target);
        if (!center || !t) { ClearPlan(); return; }
        const double mu = Mu(*center);
        const SceneEnvironment& env = scene.environment;
        const double jd = CelestialFrame::JulianDate(env, time);
        const CelestialFrame::FrameState f = CelestialFrame::FrameAt(env, jd);
        double rt[3], vt[3];
        if (!CelestialFrame::LocalState(scene, *t, jd, rt, vt)) return;
        Kepler::State c, s, arrive;
        CelestialFrame::LocalToInertial(f, m_r, m_vSurface, c.r, c.v);
        CelestialFrame::LocalToInertial(f, rt, vt, s.r, s.v);
        if (!Kepler::Propagate(mu, s, remaining, arrive)) return;
        double normal[3], v1[3], v2[3];
        Cross(c.r, c.v, normal);
        if (Len(normal) < 1e-6) Cross(s.r, s.v, normal);
        if (!Lambert::Solve(mu, c.r, arrive.r, remaining, normal, v1, v2)) return;   // önceki Δv kalır
        double dvi[3], dva[3];
        for (int k = 0; k < 3; ++k) { dvi[k] = v1[k] - c.v[k]; dva[k] = arrive.v[k] - v2[k]; }
        CelestialMath::Apply(f.toLocal, dvi, m_plan.dv);
        const double jdArrive = jd + remaining / 86400.0;
        const CelestialFrame::FrameState fa = CelestialFrame::OrientationAt(env, jdArrive);
        CelestialMath::Apply(fa.toLocal, dva, m_plan.arrivalDv);
        // Önerilen yol: dondurulmuş iki cisim yayı, plan anından varışa (araç yol boyunca hep tünelin içinde kalır; geride
        // kalan kısım da çizilir). Sapma yolu: şimdiki durumdan itkisiz, şimdiden varışa. Her örnek kendi anındaki sahne
        // eksenlerinde. Tünel: önerilen yolun dönmesi en az çerçeveleri, u ekseni başlangıçta radyal (yukarı).
        const Geometry::DVec3 cp = center->transform.position;
        constexpr int Samples = 96;
        m_plan.route.clear();
        m_plan.predicted.clear();
        m_plan.predictedInside.clear();
        Kepler::State ideal0;
        for (int k = 0; k < 3; ++k) { ideal0.r[k] = m_plan.idealR[k]; ideal0.v[k] = m_plan.idealV[k]; }
        const double span = m_plan.arrivalTime - m_plan.idealEpoch;
        for (int j = 0; j <= Samples; ++j)
        {
            double l[3];
            const double ti = span * j / Samples;   // plan anından
            Kepler::State p;
            if (!Kepler::Propagate(mu, ideal0, ti, p)) break;
            const CelestialFrame::FrameState fi = CelestialFrame::OrientationAt(env, jd + (m_plan.idealEpoch + ti - time) / 86400.0);
            CelestialMath::Apply(fi.toLocal, p.r, l);
            m_plan.route.push_back(Geometry::DVec3{ cp.x + l[0], cp.y + l[1], cp.z + l[2] });
            const double dt = remaining * j / Samples;   // şimdiden
            Kepler::State q;
            if (!Kepler::Propagate(mu, c, dt, q)) break;
            const CelestialFrame::FrameState fj = CelestialFrame::OrientationAt(env, jd + dt / 86400.0);
            CelestialMath::Apply(fj.toLocal, q.r, l);
            m_plan.predicted.push_back(Geometry::DVec3{ cp.x + l[0], cp.y + l[1], cp.z + l[2] });
        }
        m_plan.frames.clear();
        if (!m_plan.route.empty())
        {
            const Geometry::DVec3 up{ m_plan.route[0].x - cp.x, m_plan.route[0].y - cp.y, m_plan.route[0].z - cp.z };
            m_plan.frames = RouteTube::Frames(m_plan.route, up);
        }
        for (const Geometry::DVec3& q : m_plan.predicted)
            m_plan.predictedInside.push_back(RouteTube::Inside(RouteTube::Project(m_plan.frames, q), m_plan.tubeHalfWidth) ? 1 : 0);
        m_plan.vehicleOffset = m_plan.predicted.empty() ? RouteTube::Offset{} : RouteTube::Project(m_plan.frames, m_plan.predicted[0]);
        double la[3];
        CelestialMath::Apply(fa.toLocal, arrive.r, la);
        m_plan.arrivalPoint = Geometry::DVec3{ cp.x + la[0], cp.y + la[1], cp.z + la[2] };
    }
}
