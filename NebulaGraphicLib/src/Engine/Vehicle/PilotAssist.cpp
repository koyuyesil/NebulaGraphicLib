#include "PilotAssist.h"

#include "../Math/CelestialMath.h"
#include "../Math/Geodesy.h"
#include "../Orbital/Kepler.h"
#include "../Orbital/Lambert.h"
#include "../Orbital/OrbitSelection.h"
#include "../Control/KeyLayout.h"
#include "../Orbital/PatchedConic.h"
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
        case AttitudeMode::Hold: return "SAS (yönelimi tut)";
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
        case AttitudeMode::Direction: return "komut yönü (güdüm)";
        case AttitudeMode::Coast: return "süzülüş: kuyruk Güneş'e";
        default: return "";
        }
    }

    const char* AttitudeModeDescription(AttitudeMode mode)
    {
        switch (mode)
        {
        case AttitudeMode::Manual: return "Otomatik yönelim kapalı: araç yalnız elle verilen dönme komutuyla döner, bırakınca dönmesini sürdürür.";
        case AttitudeMode::Hold: return "Dönmeyi iticilerle sönümler, yavaşlayınca o anki yönelimi yıldızlara göre (eylemsiz) sabit tutar. Yörüngede araç Dünya'ya göre turda bir kez döner görünür.";
        case AttitudeMode::Prograde: return "Burun (itki ekseni) yörünge hızı yönünde; yuvarlanma serbest.";
        case AttitudeMode::Retrograde: return "Burun yörünge hızının tersinde (yavaşlama yanması).";
        case AttitudeMode::Normal: return "Burun yörünge düzleminin normalinde (r × v): eğim değiştirme.";
        case AttitudeMode::AntiNormal: return "Burun yörünge normalinin tersinde.";
        case AttitudeMode::RadialOut: return "Burun yerel düşeyde, merkezden dışa.";
        case AttitudeMode::RadialIn: return "Burun merkeze doğru.";
        case AttitudeMode::Target: return "Burun seçili hedefe.";
        case AttitudeMode::AntiTarget: return "Burun seçili hedefin tersine.";
        case AttitudeMode::KillRelative: return "Burun göreli hızı sıfırlayacak yönde.";
        case AttitudeMode::Maneuver: return "Burun planlanan Δv yönünde.";
        case AttitudeMode::Direction: return "Güdüm ya da betik komutunun yönüne (yanma yönü) döner.";
        case AttitudeMode::Coast: return "Yanmalar arası süzülüş yönelimi: kuyruk Güneş'e, eylemsiz (ısıl denge ve güç; NASA Orion yörünge denetimi raporu). Yalnız ölü bant aşılınca itici ateşlenir.";
        default: return "";
        }
    }

    double RateLoopTime(double inertia, double torque)
    {
        constexpr double Slow = 0.25, Fast = 0.05, ModulatorDeadzone = 0.1, ResidualRate = 0.01;
        return torque > 0.0 ? std::clamp(ResidualRate * inertia / (ModulatorDeadzone * torque), Fast, Slow) : Slow;
    }

    void AttitudeControl(const AttitudeControlInput& in, double u[3])
    {
        constexpr double Tau = 1.5;       // s: küçük açılarda yönelim hatasının zaman sabiti
        double wd[3] = { 0.0, 0.0, 0.0 };
        auto rateFor = [&](double theta) {
            double alpha = HUGE_VAL;
            for (int k = 0; k < 3; ++k) alpha = std::min(alpha, in.maxTorque[k] / std::max(in.inertia[k], 1e-9));
            alpha *= 0.5;   // ivme payı (eksenler arası bölünme ve sönüm için)
            return std::min({ in.maxRate, theta / Tau, std::sqrt(2.0 * alpha * theta) });
        };
        if (in.hasReference)
        {
            // Hata dönmesi gövdede: E = Rᵀ R_ref; φ = θ ê, θ = acos((iz E − 1)/2), ê ∝ (E32 − E23, E13 − E31, E21 − E12)
            // (dönme matrisinin logaritması; θ → π'de köşegenden).
            const double* R = in.bodyToWorld;
            const double* F = in.reference;
            double E[9];
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) E[i * 3 + j] = R[i] * F[j] + R[3 + i] * F[3 + j] + R[6 + i] * F[6 + j];
            const double c = std::clamp((E[0] + E[4] + E[8] - 1.0) * 0.5, -1.0, 1.0);
            const double theta = std::acos(c);
            double v[3] = { E[7] - E[5], E[2] - E[6], E[3] - E[1] }, eb[3];
            bool haveAxis = Unit(v, eb, 1e-12);
            if (theta > 3.0)
            {
                // sin θ ≈ 0: eksen (E + I)/2'nin en büyük sütunundan, yön işareti v'den.
                int m = 0;
                for (int k = 1; k < 3; ++k) if (E[k * 4] > E[m * 4]) m = k;
                double col[3] = { (E[0 * 3 + m] + (m == 0)) * 0.5, (E[1 * 3 + m] + (m == 1)) * 0.5, (E[2 * 3 + m] + (m == 2)) * 0.5 };
                if (Unit(col, col)) { if (haveAxis && Dot(col, eb) < 0.0) for (double& x : col) x = -x; for (int k = 0; k < 3; ++k) eb[k] = col[k]; haveAxis = true; }
            }
            const bool banded = in.deadband[0] > 0.0 || in.deadband[1] > 0.0 || in.deadband[2] > 0.0;
            if (haveAxis && theta > 0.0 && !banded)
            {
                const double mag = rateFor(theta);
                for (int k = 0; k < 3; ++k) wd[k] = mag * eb[k];
            }
            else if (banded)
            {
                // Faz düzlemi denetleyicisi (Space Shuttle DAP ve Orion SM RCS, NASA yörünge denetimi raporu): eksen
                // başına açı ölü bandı ±δ; bant içinde istenen hız 0 ve |ω| < rateDeadband ise itici ateşlenmez (araç
                // sürüklenir). Bandın dışında yalnız aşan kısım (|φ| − δ) aynı hız yasasıyla düzeltilir.
                bool fire[3] = { true, true, true };
                for (int k = 0; k < 3; ++k)
                {
                    const double phi = haveAxis ? theta * eb[k] : 0.0;
                    const double over = std::fabs(phi) - in.deadband[k];
                    if (over > 0.0) wd[k] = (phi > 0.0 ? 1.0 : -1.0) * rateFor(over);
                    else fire[k] = std::fabs(in.omega[k]) >= in.rateDeadband;
                }
                for (int k = 0; k < 3; ++k)
                {
                    const double cmd = in.inertia[k] * (wd[k] - in.omega[k]) / (RateLoopTime(in.inertia[k], in.maxTorque[k]) * std::max(in.maxTorque[k], 1e-9));
                    u[k] = fire[k] ? std::clamp(cmd, -1.0, 1.0) : 0.0;
                }
                return;
            }
        }
        else if (in.hasDirection)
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
                    const double mag = rateFor(theta);
                    for (int k = 0; k < 3; ++k) wd[k] = mag * eb[k];
                }
            }
        }
        for (int k = 0; k < 3; ++k)
        {
            const double cmd = in.inertia[k] * (wd[k] - in.omega[k]) / (RateLoopTime(in.inertia[k], in.maxTorque[k]) * std::max(in.maxTorque[k], 1e-9));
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
        m_referenceValid = false;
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
        if (m_guidance.Active()) mode = AttitudeMode::Coast;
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
        m_referenceValid = false;
    }

    void PilotAssist::ManualOverride()
    {
        // Elle dönme: tutuş SAS'a geçer (süzülüş de; pilot bırakınca yeni yönelimi tutar).
        if (mode != AttitudeMode::Manual && mode != AttitudeMode::Hold) mode = AttitudeMode::Hold;
        m_referenceValid = false;
    }

    bool PilotAssist::AttitudeCommand(const Scene& scene, double time, AttitudeControlInput in, double u[3])
    {
        if (mode == AttitudeMode::Manual) return false;
        double dir[3];
        const bool pointing = ReferenceDirection(scene, time, dir);
        if (!m_referenceValid && (pointing || Len(in.omega) < HoldCaptureRate))
        {
            for (int k = 0; k < 9; ++k) m_reference[k] = in.bodyToWorld[k];
            m_referenceValid = true;
        }
        if (m_referenceValid && pointing)
        {
            // Tutulan yönelimi en kısa dönmeyle (Rodrigues) istenen yöne çevir: Q = dönme(a → d), R_ref ← Q R_ref.
            const double* F = m_reference;
            double a[3] = { F[0] * in.axis[0] + F[1] * in.axis[1] + F[2] * in.axis[2], F[3] * in.axis[0] + F[4] * in.axis[1] + F[5] * in.axis[2],
                F[6] * in.axis[0] + F[7] * in.axis[1] + F[8] * in.axis[2] };
            double d[3], k[3];
            if (Unit(a, a) && Unit(dir, d))
            {
                Cross(a, d, k);
                const double s = Len(k), c = Dot(a, d);
                if (s < 1e-12 && c < 0.0)
                {
                    // Tam ters: a'ya dik herhangi bir eksen çevresinde π.
                    const double ref[3] = { std::fabs(a[0]) < 0.9 ? 1.0 : 0.0, std::fabs(a[0]) < 0.9 ? 0.0 : 1.0, 0.0 };
                    Cross(a, ref, k);
                    Unit(k, k);
                }
                else if (s >= 1e-12) for (double& x : k) x /= s;
                if (s >= 1e-12 || c < 0.0)
                {
                    const double sn = s >= 1e-12 ? s : 0.0, cs = c, t = 1.0 - cs;
                    const double Q[9] = { cs + t * k[0] * k[0], t * k[0] * k[1] - sn * k[2], t * k[0] * k[2] + sn * k[1],
                        t * k[1] * k[0] + sn * k[2], cs + t * k[1] * k[1], t * k[1] * k[2] - sn * k[0],
                        t * k[2] * k[0] - sn * k[1], t * k[2] * k[1] + sn * k[0], cs + t * k[2] * k[2] };
                    double out[9];
                    for (int i = 0; i < 3; ++i)
                        for (int j = 0; j < 3; ++j) out[i * 3 + j] = Q[i * 3] * F[j] + Q[i * 3 + 1] * F[3 + j] + Q[i * 3 + 2] * F[6 + j];
                    for (int i = 0; i < 9; ++i) m_reference[i] = out[i];
                }
            }
        }
        in.hasDirection = false;
        in.hasReference = m_referenceValid;
        for (int i = 0; i < 9; ++i) in.reference[i] = m_reference[i];
        // Tutuş kiplerinde (SAS, süzülüş) aracın ölü bandı: itici yalnız bant aşılınca ateşlenir (yakıt tasarrufu).
        if (mode == AttitudeMode::Hold || mode == AttitudeMode::Coast)
            if (const Entity* e = scene.Find(vehicle); e && e->vehicle)
            {
                for (int k = 0; k < 3; ++k) in.deadband[k] = e->vehicle->spec.holdDeadband[k];
                in.rateDeadband = e->vehicle->spec.holdRateDeadband;
            }
        AttitudeControl(in, u);
        return true;
    }

    bool PilotAssist::CoastSunTail(const Scene& scene) const
    {
        const Entity* e = scene.Find(vehicle);
        if (!e || !e->vehicle || !e->vehicle->spec.coastSunTail) return false;
        // Kat bağlıyken (Orion + ICPS yığını) yığının yönelimi taşıyıcının işidir: SAS gibi tutulur.
        const VehicleComponent& v = *e->vehicle;
        if (!scene.environment.celestialFrame) return false;
        if (v.state.firstAttached < 0 || static_cast<size_t>(v.state.firstAttached) >= v.spec.stages.size()) return true;
        // Güneş izleyen kanatlar tam açıksa yığın da kuyruğunu Güneş'e çevirir (kanatların amacı güç; kat bağlıyken tutulan
        // yönelim yayımlanmamış: varsayım).
        bool wings = false;
        for (const Entity& a : scene.Entities())
            if (a.active && a.appendage && a.appendage->trackSun && a.appendage->parent == e->name)
            {
                if (!a.appendage->initialized || std::fabs(a.appendage->angleDeg - a.appendage->deployedDeg) > 0.01f) return false;
                wings = true;
            }
        return wings;
    }

    bool PilotAssist::AttitudeError(const double bodyToWorld[9], double phi[3]) const
    {
        if (!m_referenceValid || mode == AttitudeMode::Manual) return false;
        const double* R = bodyToWorld;
        const double* F = m_reference;
        double E[9];
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) E[i * 3 + j] = R[i] * F[j] + R[3 + i] * F[3 + j] + R[6 + i] * F[6 + j];
        const double c = std::clamp((E[0] + E[4] + E[8] - 1.0) * 0.5, -1.0, 1.0);
        const double theta = std::acos(c);
        const double v[3] = { E[7] - E[5], E[2] - E[6], E[3] - E[1] };
        const double s = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        for (int k = 0; k < 3; ++k) phi[k] = s > 1e-12 ? theta * v[k] / s : 0.0;
        return true;
    }

    AttitudeMode PilotAssist::DisplayMode(const Scene& scene) const
    {
        return mode == AttitudeMode::Coast && !CoastSunTail(scene) ? AttitudeMode::Hold : mode;
    }

    void PilotAssist::HandleInput(const Scene& scene, const ScriptInputState& keys, double time)
    {
        // Tuşlar sabit tuş düzeninden (Control/KeyLayout): hedef sonraki / önceki / bırak, SAS, 1–0 kipler, plan, yanaşma.
        if (KeyLayout::Pressed(keys, GameAction::NextTarget)) CycleTarget(scene, 1);
        if (KeyLayout::Pressed(keys, GameAction::PreviousTarget)) CycleTarget(scene, -1);
        if (KeyLayout::Pressed(keys, GameAction::ClearTarget)) target = InvalidEntity;
        if (KeyLayout::Pressed(keys, GameAction::Sas)) SetMode(mode == AttitudeMode::Manual ? AttitudeMode::Hold : AttitudeMode::Manual);
        for (int d = 0; d < 10; ++d)
            if (KeyLayout::DigitPressed(keys, d)) SetMode(mode == DigitModes[d] ? AttitudeMode::Hold : DigitModes[d]);
        if (KeyLayout::Pressed(keys, GameAction::Rendezvous))
        {
            if (m_guidance.Active()) StopRendezvous();
            else StartRendezvous(time);
        }
        // Manevra yardımı açılır ve plan hemen kurulur; kapatma tuşu yardımı kapatır, planı siler.
        if (KeyLayout::Pressed(keys, GameAction::ManeuverAssist)) { assist = true; MakePlan(scene, time); m_nextAssist = time + 5.0; }
        if (KeyLayout::Pressed(keys, GameAction::AssistOff)) { assist = false; ClearPlan(); }
    }

    void PilotAssist::CycleTarget(const Scene& scene, int direction)
    {
        // Adaylar: işaretli etkin nesneler (araç hariç), araca uzaklığa göre sıralı; sonda "hedef yok". Gösterim uzaklığı
        // (selectionRange) dışındakiler atlanır: uydu sayısı artınca Tab yalnız yakındakiler arasında döner.
        const Entity* self = scene.Find(vehicle);
        struct Candidate { EntityId id; double distance; };
        std::vector<Candidate> list;
        // Silahlı araçta önce düşmanlar: canlı düşman varken yalnız onlar arasında dönülür.
        const auto hostile = [&](const Entity& e) { return self && self->combat && e.combat && e.combat->team == 2 && self->combat->team != 2 && !e.combat->destroyed && !e.combat->disabled; };
        bool anyHostile = false;
        for (const Entity& e : scene.Entities()) anyHostile = anyHostile || (e.active && e.marker && hostile(e));
        for (const Entity& e : scene.Entities())
        {
            if (!e.active || !e.marker || e.id == vehicle || (anyHostile && !hostile(e))) continue;
            if (self && e.id != target && !OrbitSelection::WithinRange(e, self->transform.position, selectionRange)) continue;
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

    void PilotAssist::Update(const Scene& scene, double time, bool plans)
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
                // Yükseklik: atmosferli (basık) cisimde jeodezik (AirData ile aynı, Math/Geodesy); ortalama yarıçap basık Dünya'da
                // enleme göre ±11 km yanıltır. Yerel düşey elipsoit normali. Apsis yükseklikleri ekvator yarıçapına göre.
                const double rl = Len(m_rOrbit);
                for (int k = 0; k < 3; ++k) m_orbit.up[k] = rl > 0.0 ? m_rOrbit[k] / rl : (k == 1 ? 1.0 : 0.0);
                double apsisRadius = radius;
                m_orbit.ellipsoid = false;
                if (a.entity && a.entity->atmosphere && index == 0)
                {
                    const double A = a.entity->atmosphere->equatorialRadius, B = a.entity->atmosphere->polarRadius;
                    const double pl = Len(pole);
                    const double k[3] = { pole[0] / pl, pole[1] / pl, pole[2] / pl };
                    const Geodesy::Geodetic g = Geodesy::FromCartesian(m_rOrbit, k, A, B);
                    m_orbit.altitude = g.height;
                    for (int j = 0; j < 3; ++j) m_orbit.up[j] = g.up[j];
                    apsisRadius = A;
                    m_orbit.ellipsoid = true;
                }
                m_orbit.periapsisAltitude = rp - apsisRadius;
                m_orbit.apoapsisAltitude = ra == HUGE_VAL ? HUGE_VAL : ra - apsisRadius;
            }
            m_orbit.eccentricity = e;
            {
                // Eksantrisite vektörü e = ((v² − μ/r) r − (r·v) v)/μ, gerçek anomali ν, Kepler denklemi (Curtis §3.4, §3.5).
                const double* r = m_rOrbit; const double* v = m_vInertialLocal;
                const double rn = Len(r), v2 = Dot(v, v), rv = Dot(r, v);
                double ev[3], h[3];
                for (int k = 0; k < 3; ++k) ev[k] = ((v2 - mu / rn) * r[k] - rv * v[k]) / mu;
                Cross(r, v, h);
                const double hn = Len(h), en = Len(ev);
                m_orbit.gm = mu;
                m_orbit.periapsisRadius = rp;
                m_orbit.apoapsisRadius = ra;
                m_orbit.semiMajorAxis = 1.0 / (2.0 / rn - v2 / mu);
                for (int k = 0; k < 3; ++k)
                {
                    m_orbit.periapsisDir[k] = en > 1e-9 ? ev[k] / en : r[k] / rn;
                    m_orbit.normal[k] = hn > 0.0 ? h[k] / hn : (k == 1 ? 1.0 : 0.0);
                }
                const double cnu = en > 1e-9 ? std::clamp(Dot(ev, r) / (en * rn), -1.0, 1.0) : 1.0;
                double nu = std::acos(cnu);
                if (rv < 0.0) nu = -nu;
                const double aa = m_orbit.semiMajorAxis;
                m_orbit.timeToPeriapsis = m_orbit.timeToApoapsis = HUGE_VAL;
                m_orbit.period = 0.0;
                if (en < 1.0 && aa > 0.0)
                {
                    const double n = std::sqrt(mu / (aa * aa * aa));
                    const double E = 2.0 * std::atan(std::sqrt((1.0 - en) / (1.0 + en)) * std::tan(0.5 * nu));
                    const double M = E - en * std::sin(E);
                    const double T = 2.0 * Pi / n;
                    m_orbit.period = T;
                    m_orbit.timeToPeriapsis = std::fmod(2.0 * Pi - M, 2.0 * Pi) / n;
                    m_orbit.timeToApoapsis = std::fmod(3.0 * Pi - M, 2.0 * Pi) / n;
                }
                else if (en > 1.0 && aa < 0.0 && nu < 0.0)
                {
                    // Hiperbol, yerberiye yaklaşırken: tanh(F/2) = √((e−1)/(e+1)) tan(ν/2), M = e sinh F − F (Curtis §3.5).
                    const double n = std::sqrt(mu / (-aa * aa * aa));
                    const double F = 2.0 * std::atanh(std::sqrt((en - 1.0) / (en + 1.0)) * std::tan(0.5 * nu));
                    m_orbit.timeToPeriapsis = -(en * std::sinh(F) - F) / n;
                }
            }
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
        if (plans)
        {
            UpdatePlan(scene, time);
            UpdateTunnelsAndScore(scene, time);
        }
        // Dinamik manevra yardımı: plan yoksa ya da kalkıştan sonra araç giriş tünelinden çıktıysa, aracın şimdiki durumundan
        // ve sınırlarından yeni manevra üretilir (en sık 5 s'de bir; hedefe yakınken yanaşma evresi sürer).
        if (plans && assist && target != InvalidEntity && time >= m_nextAssist)
        {
            bool need = false;
            if (m_plan.phase == PlanPhase::None)
                need = !(m_relative.valid && m_relative.distance < ApproachDistance) && !m_guidance.Active();
            else if (m_plan.phase == PlanPhase::Transfer && m_plan.kind == PlanKind::Rendezvous && time > m_plan.departureTime + 0.5 * m_plan.burnSeconds + 10.0
                     && m_plan.vehicleOffset.valid && !RouteTube::Inside(m_plan.vehicleOffset, m_plan.tubeHalfWidth))
                need = true;
            if (need)
            {
                MakePlan(scene, time);
                m_nextAssist = time + 5.0;
            }
        }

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
                    if (s.phase == RendezvousPhase::Docked) mode = AttitudeMode::Coast;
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
        (void)time;
        if (mode == AttitudeMode::Direction) return Unit(commandDirection, dir);
        if (mode == AttitudeMode::Coast)
        {
            if (!CoastSunTail(scene)) return false;
            // Güneş yönü sahne eksenlerinde (CelestialFrame efemeristen günceller: azimut +Z'den +X'e, yükseklik +Y'ye);
            // istenen burun yönü bunun tersi (kuyruk Güneş'e).
            const SceneEnvironment& env = scene.environment;
            const double az = env.sunAzimuthDeg * Pi / 180.0, el = env.sunElevationDeg * Pi / 180.0;
            dir[0] = -std::cos(el) * std::sin(az); dir[1] = -std::sin(el); dir[2] = -std::cos(el) * std::cos(az);
            return true;
        }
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

    void PilotAssist::UpdateTunnelsAndScore(const Scene& scene, double time)
    {
        const Entity* center = CelestialFrame::FindCenter(scene);
        const Entity* t = target != InvalidEntity ? scene.Find(target) : nullptr;
        const double jd = CelestialFrame::JulianDate(scene.environment, time);
        const CelestialFrame::FrameState f = CelestialFrame::FrameAt(scene.environment, jd);
        // Hedef yörünge tüneli: hedefin baskın çekicisine (en küçük etki alanı; yamalı konik) göre, eksenleri eylemsiz.
        // Bir tur için dondurulur; tur bitince ya da hedef değişince yeniden kurulur.
        const std::vector<CelestialFrame::Attractor> attractors = center ? CelestialFrame::Attractors(scene, jd)
                                                                         : std::vector<CelestialFrame::Attractor>{};
        auto toInertialAxes = [&](const double in[3], double out[3]) {
            for (int k = 0; k < 3; ++k) out[k] = f.toLocal[k] * in[0] + f.toLocal[3 + k] * in[1] + f.toLocal[6 + k] * in[2];
        };
        if (!t || !t->active || !center || !center->rigidBody)
        {
            m_targetOrbit = OrbitTunnel::Tunnel{};
            m_targetOrbitOf = InvalidEntity;
            m_targetOrbitBody = -1;
        }
        else if (!m_targetOrbit.valid || m_targetOrbitOf != target || time < m_targetOrbit.epoch
                 || time - m_targetOrbit.epoch >= m_targetOrbit.period || m_targetOrbit.halfWidth != orbitTube.halfWidth)
        {
            double rt[3], vt[3], ri[3], vi[3];
            m_targetOrbit = OrbitTunnel::Tunnel{};
            m_targetOrbitOf = target;
            m_targetOrbitBody = -1;
            CelestialFrame::OrbitState s;
            if (CelestialFrame::LocalState(scene, *t, jd, rt, vt) && CelestialFrame::OrbitStateAt(scene, attractors, f, rt, vt, s))
            {
                // s.v eylemsiz hız (ω × r eklenmiş), sahne eksenlerinde: yalnız eksen dönüşü.
                toInertialAxes(s.r, ri);
                toInertialAxes(s.v, vi);
                OrbitTunnel::Tunnel tunnel;
                // Yalnız yüzeye değmeyen kapalı yörünge (yerberi arazinin üstünde).
                if (OrbitTunnel::Build(s.gm, ri, vi, time, orbitTube.halfWidth, tunnel)
                    && tunnel.a * (1.0 - tunnel.e) > attractors[size_t(s.index)].surfaceBound)
                {
                    m_targetOrbit = tunnel;
                    m_targetOrbitBody = s.bodyIndex;
                }
            }
        }
        // Puan: aracın en yakın tünele (giriş rotası ya da hedef yörüngesi; yarı genişliğe oranla) uzaklığı.
        double dt = m_scoreTime >= 0.0 ? time - m_scoreTime : 0.0;
        m_scoreTime = time;
        if (dt < 0.0 || dt > 1.0) dt = 0.0;
        m_score.tunnel = 0;
        m_score.inside = false;
        double ratio = HUGE_VAL;
        if (m_plan.phase == PlanPhase::Transfer && m_plan.vehicleOffset.valid && !m_plan.vehicleOffset.beyondEnd && m_plan.tubeHalfWidth > 0.0)
        {
            ratio = m_plan.vehicleOffset.distance / m_plan.tubeHalfWidth;
            m_score.tunnel = 1;
            m_score.offset = m_plan.vehicleOffset.distance;
            m_score.inside = RouteTube::Inside(m_plan.vehicleOffset, m_plan.tubeHalfWidth);
        }
        if (m_targetOrbit.valid && m_stateValid)
        {
            // Aracın tünelin çekicisine göre konumu (eylemsiz eksenler).
            double rel[3] = { m_r[0], m_r[1], m_r[2] }, ri[3];
            for (const CelestialFrame::Attractor& a : attractors)
                if (a.body == m_targetOrbitBody)
                    for (int k = 0; k < 3; ++k) rel[k] = m_r[k] - a.r[k];
            toInertialAxes(rel, ri);
            const OrbitTunnel::Offset o = OrbitTunnel::Project(m_targetOrbit, ri);
            if (o.valid && o.distance / m_targetOrbit.halfWidth < ratio)
            {
                ratio = o.distance / m_targetOrbit.halfWidth;
                m_score.tunnel = 2;
                m_score.offset = o.distance;
                m_score.inside = OrbitTunnel::Inside(o, m_targetOrbit.halfWidth);
            }
        }
        if (m_score.tunnel == 0) return;
        m_score.seconds += dt;
        if (m_score.inside)
        {
            const double q = std::min(ratio * ratio, 1.0);
            m_score.insideSeconds += dt;
            m_score.points += dt * (1.0 - q);
            m_score.sumSquares += dt * q;
        }
    }

    void PilotAssist::ClearPlan()
    {
        m_plan = TransferPlan{};
        if (mode == AttitudeMode::Maneuver) mode = AttitudeMode::Coast;
    }

    bool PilotAssist::Execution(const double dv[3], const double axis[3], double& lead, double& burn, bool& main) const
    {
        const double m = Len(dv);
        const VehicleLimits& L = limits;
        main = false; lead = 0.0; burn = 0.0;
        if (L.rcsAccel <= 0.0 && L.mainAccel <= 0.0) return true;   // sınır verilmemiş: anlık itki
        if (L.rcsAccel > 0.0 && m / L.rcsAccel <= L.rcsBurnLimit) { burn = m / L.rcsAccel; lead = 0.5 * burn + 2.0; return true; }
        if (L.mainAccel <= 0.0) return false;
        main = true;
        burn = m / L.mainAccel;
        double angle = 0.0;
        const double al = Len(axis);
        if (al > 0.0 && m > 0.0) angle = std::acos(std::clamp(Dot(axis, dv) / (al * m), -1.0, 1.0));
        const double slew = L.maxRate > 0.0 ? angle / L.maxRate * 1.5 + 5.0 : 0.0;   // hızlanma/yavaşlama payı ×1,5
        lead = slew + 0.5 * burn;
        return true;
    }

    void PilotAssist::ThrustAxisInertial(const Scene& scene, const double toLocal[9], double axis[3]) const
    {
        axis[0] = axis[1] = axis[2] = 0.0;
        if (const Entity* self = scene.Find(vehicle))
        {
            double M[9];
            RotationMatrix(self->transform, M);
            const double y[3] = { M[1], M[4], M[7] };
            for (int k = 0; k < 3; ++k) axis[k] = toLocal[k] * y[0] + toLocal[3 + k] * y[1] + toLocal[6 + k] * y[2];
        }
    }

    bool PilotAssist::MakePlan(const Scene& scene, double time)
    {
        ClearPlan();
        // Yamalı konik planlar (Dünya ↔ Ay); bu durum için değilse aynı cisim etrafında Lambert buluşması.
        if (const int body = MakeBodyPlan(scene, time); body >= 0) return body == 1;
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

        // Giriş noktası: hedefin yörüngesinde, bekleme uzaklığı kadar gerisi (varışta hedefin trail saniye önceki yeri).
        const double targetSpeed = Len(s.v);
        const double trail = targetSpeed > 0.0 ? m_guidance.settings.holdDistance / targetSpeed : 0.0;
        // İtki ekseni (gövde +Y) eylemsiz eksenlerde: ana motor itkisinden önce bu eksen Δv yönüne döndürülür.
        double thrustAxis[3];
        ThrustAxisInertial(scene, f.toLocal, thrustAxis);
        auto execution = [&](const double dv[3], double& lead, double& burn, bool& main) { return Execution(dv, thrustAxis, lead, burn, main); };
        // Uçuş süresi ızgarası: hedefin bir turu (200 adım). Araç uzaktaysa (ör. Ay'dan dönüşte) varış yerberisi çevresinde
        // olur: yerberiye kalan süre tp'nin ± bir hedef turu (adım hedef turunun %1'i; hedefin evresi ince taranır).
        double tofStart = 0.0, tofStep = 0.005 * period;
        if (Len(c.r) > 3.0 * a)
        {
            double tp = 0.0;
            Kepler::State peri;
            if (PatchedConic::NextPeriapsis(mu, c, tp, peri) && tp > period) { tofStart = tp - period; tofStep = 0.01 * period; }
        }

        double bestCost = HUGE_VAL, bestTof = 0.0, bestLead = 0.0, bestBurn = 0.0;
        bool bestMain = false, anyGeometric = false;
        for (int i = 1; i <= 200; ++i)
        {
            const double tof = tofStart + tofStep * i;
            Kepler::State arrive;
            if (!Kepler::Propagate(mu, s, tof - trail, arrive)) continue;
            // İki geçiş: önce anlık itkiyle yön ve büyüklük, sonra hazırlık süresi kadar ileriden yeniden (yön az değişir).
            double lead = 0.0, burn = 0.0;
            bool main = false, ok = true;
            Kepler::State c0 = c;
            double v1[3], v2[3];
            for (int pass = 0; pass < 2 && ok; ++pass)
            {
                if (lead >= tof) { ok = false; break; }
                if (lead > 0.0 && !Kepler::Propagate(mu, c, lead, c0)) { ok = false; break; }
                double n0[3];
                Cross(c0.r, c0.v, n0);
                if (Len(n0) < 1e-6) for (int k = 0; k < 3; ++k) n0[k] = normal[k];
                if (!Lambert::Solve(mu, c0.r, arrive.r, tof - lead, n0, v1, v2)) { ok = false; break; }
                double d1[3];
                for (int m = 0; m < 3; ++m) d1[m] = v1[m] - c0.v[m];
                if (!execution(d1, lead, burn, main)) { ok = false; break; }
            }
            if (!ok) continue;
            // Yol boyunca yüzeye çarpma denetimi (kalkışa dek itkisiz yol da)
            bool clear = true;
            Kepler::State k0;
            for (int m = 0; m < 3; ++m) { k0.r[m] = c0.r[m]; k0.v[m] = v1[m]; }
            for (int j = 1; j < 32 && clear; ++j)
            {
                Kepler::State p;
                if (!Kepler::Propagate(mu, k0, (tof - lead) * j / 32.0, p) || Len(p.r) < minRadius) clear = false;
            }
            if (!clear) continue;
            anyGeometric = true;
            double d1[3], d2[3];
            for (int m = 0; m < 3; ++m) { d1[m] = v1[m] - c0.v[m]; d2[m] = arrive.v[m] - v2[m]; }
            const double cost = Len(d1) + Len(d2);
            // Aracın sınırları: toplam Δv bütçe eksi pay (%10, en çok 50 m/s) içinde; itki, uçuşun onda birinden kısa (anlık itki varsayımı).
            if (limits.deltaV > 0.0 && cost > limits.deltaV - std::min(0.1 * limits.deltaV, 50.0)) continue;
            if (burn > 0.1 * (tof - lead)) continue;
            if (cost < bestCost) { bestCost = cost; bestTof = tof; bestLead = lead; bestBurn = burn; bestMain = main; }
        }
        if (bestTof <= 0.0)
        {
            m_notice = anyGeometric ? "Aracın sınırları içinde manevra yok (Δv bütçesi ya da itki süresi)."
                                    : "Uygun aktarım bulunamadı (yüzeye çarpıyor ya da tek turda erişilemiyor).";
            return false;
        }
        {
            Kepler::State arrive, c0 = c;
            double v1[3], v2[3];
            if (bestLead > 0.0 && !Kepler::Propagate(mu, c, bestLead, c0)) return false;
            double n0[3];
            Cross(c0.r, c0.v, n0);
            if (Len(n0) < 1e-6) for (int k = 0; k < 3; ++k) n0[k] = normal[k];
            if (!Kepler::Propagate(mu, s, bestTof - trail, arrive) || !Lambert::Solve(mu, c0.r, arrive.r, bestTof - bestLead, n0, v1, v2)) return false;
            m_plan.planEpoch = time;
            for (int k = 0; k < 3; ++k) { m_plan.coastR[k] = c.r[k]; m_plan.coastV[k] = c.v[k]; }
            m_plan.departureTime = time + bestLead;
            m_plan.idealEpoch = m_plan.departureTime;
            for (int k = 0; k < 3; ++k) { m_plan.idealR[k] = c0.r[k]; m_plan.idealV[k] = v1[k]; }
            m_plan.trailSeconds = trail;
            m_plan.burnSeconds = bestBurn;
            m_plan.mainEngine = bestMain;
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
        if (m_plan.kind != PlanKind::Rendezvous) { UpdateBodyPlan(scene, time); return; }
        if (!m_relative.valid) { ClearPlan(); return; }
        const double remaining = m_plan.arrivalTime - time;
        // Varış itkisi uzunsa (ör. Ay dönüşünde yakalama) ortası varış anına gelecek biçimde erken başlar: sabit ivmeli ve
        // ortalanmış itkide göreli konum hatası birinci mertebede sıfırdır (anlık itki varsayımının sonlu itki karşılığı).
        double arrivalHalfBurn = 0.5;
        {
            double lead = 0.0, burn = 0.0;
            bool main = false;
            if (Execution(m_plan.arrivalDv, m_plan.arrivalDv, lead, burn, main)) arrivalHalfBurn = std::max(arrivalHalfBurn, 0.5 * burn);
        }
        if (m_plan.phase == PlanPhase::Approach || m_relative.distance < ApproachDistance || remaining < arrivalHalfBurn + 0.5)
        {
            // Yanaşma: göreli hızı sıfırla (hedefe doğru yaklaşma hızı oyuncunun elinde).
            m_plan.phase = PlanPhase::Approach;
            for (int k = 0; k < 3; ++k) { m_plan.dv[k] = m_relative.v[k]; m_plan.arrivalDv[k] = 0.0; }
            // Göreli hız büyükse ve hedef dairesel yörüngedeyse (ör. Ay dönüşünde yakalama): göreli hızı sıfırlamak yerine
            // hedefin yörüngesine girilir: kazanılacak hız v_c (n̂ × r̂) − v, r̂ aracın konumunun hedef düzlemine izdüşümü
            // (Battin §14). Uzun itkide göreli hız yönü dönerken sıfırlama verimsizdir; yörüngeye girince kalan evre farkı
            // yerel buluşma planıyla kapatılır (plan silinir, P ya da yardım yeniden kurar).
            if (m_relative.speed > 50.0)
            {
                const Entity* center = CelestialFrame::FindCenter(scene);
                const Entity* t = scene.Find(target);
                double rt[3], vt[3];
                const double jd = CelestialFrame::JulianDate(scene.environment, time);
                if (center && t && CelestialFrame::LocalState(scene, *t, jd, rt, vt))
                {
                    const double mu = Mu(*center);
                    const CelestialFrame::FrameState f = CelestialFrame::FrameAt(scene.environment, jd);
                    Kepler::State c, st;
                    CelestialFrame::LocalToInertial(f, m_r, m_vSurface, c.r, c.v);
                    CelestialFrame::LocalToInertial(f, rt, vt, st.r, st.v);
                    double rp = 0.0, ra = 0.0, e = 0.0, h[3], n[3], rpl[3], dir[3];
                    Kepler::Apsides(mu, st.r, st.v, rp, ra, e);
                    Cross(st.r, st.v, h);
                    if (e < 0.01 && Unit(h, n))
                    {
                        const double d = Dot(c.r, n);
                        for (int k = 0; k < 3; ++k) rpl[k] = c.r[k] - d * n[k];
                        Cross(n, rpl, dir);
                        double dirU[3];
                        if (Unit(dir, dirU))
                        {
                            const double vc = std::sqrt(mu / Len(c.r));
                            double dvi[3];
                            for (int k = 0; k < 3; ++k) dvi[k] = vc * dirU[k] - c.v[k];
                            CelestialMath::Apply(f.toLocal, dvi, m_plan.dv);
                            if (Len(dvi) < 0.5 && m_relative.distance > ApproachDistance)
                            {
                                ClearPlan();
                                m_notice = "Hedefin yörüngesine girildi: P ile buluşma planı.";
                                return;
                            }
                        }
                    }
                }
            }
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
        if (!Kepler::Propagate(mu, s, remaining - m_plan.trailSeconds, arrive)) return;
        // Kalkıştan önce: itkisiz yolda kalkış anındaki durumdan; sonra: şimdiki durumdan düzeltme (Lambert güdümü).
        const double lead = std::max(0.0, m_plan.departureTime - time);
        Kepler::State c0 = c;
        if (lead > 0.0 && !Kepler::Propagate(mu, c, lead, c0)) return;
        double normal[3], v1[3], v2[3];
        Cross(c0.r, c0.v, normal);
        if (Len(normal) < 1e-6) Cross(s.r, s.v, normal);
        if (!Lambert::Solve(mu, c0.r, arrive.r, remaining - lead, normal, v1, v2)) return;   // önceki Δv kalır
        double dvi[3], dva[3];
        for (int k = 0; k < 3; ++k) { dvi[k] = v1[k] - c0.v[k]; dva[k] = arrive.v[k] - v2[k]; }
        CelestialMath::Apply(CelestialFrame::OrientationAt(env, jd + lead / 86400.0).toLocal, dvi, m_plan.dv);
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
        Kepler::State ideal0, coast0;
        for (int k = 0; k < 3; ++k)
        {
            ideal0.r[k] = m_plan.idealR[k]; ideal0.v[k] = m_plan.idealV[k];
            coast0.r[k] = m_plan.coastR[k]; coast0.v[k] = m_plan.coastV[k];
        }
        const double span = m_plan.arrivalTime - m_plan.planEpoch;
        const CelestialFrame::FrameState fNow = CelestialFrame::OrientationAt(env, jd);
        for (int j = 0; j <= Samples; ++j)
        {
            double l[3];
            const double T = m_plan.planEpoch + span * j / Samples;   // plan anından varışa
            Kepler::State p;
            const bool coasting = T < m_plan.departureTime;
            if (!Kepler::Propagate(mu, coasting ? coast0 : ideal0, coasting ? T - m_plan.planEpoch : T - m_plan.idealEpoch, p)) break;
            // Şu anki yönelimle (PilotAssistTransfer.cpp: yol cismin eylemsiz çerçevesinde; yörünge çizgileriyle aynı)
            CelestialMath::Apply(fNow.toLocal, p.r, l);
            m_plan.route.push_back(Geometry::DVec3{ cp.x + l[0], cp.y + l[1], cp.z + l[2] });
            const double dt = remaining * j / Samples;   // şimdiden
            Kepler::State q;
            if (!Kepler::Propagate(mu, c, dt, q)) break;
            CelestialMath::Apply(fNow.toLocal, q.r, l);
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
        CelestialMath::Apply(fNow.toLocal, arrive.r, la);
        m_plan.arrivalPoint = Geometry::DVec3{ cp.x + la[0], cp.y + la[1], cp.z + la[2] };
    }
}
