#include "AscentGuidance.h"

#include "BurnCutoff.h"
#include "PilotAssist.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace
    {
        constexpr double Deg = 3.14159265358979323846 / 180.0;
        constexpr double FreezeTime = 8.0;        // s: kesmeye bu kadar kala çözüm dondurulur
        constexpr double MaxPitch = 60.0 * Deg;

        double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        double Len(const double a[3]) { return std::sqrt(Dot(a, a)); }
        void Cross(const double a[3], const double b[3], double o[3])
        {
            o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
        }
        bool Unit(const double a[3], double o[3])
        {
            const double n = Len(a);
            if (n <= 1e-12) return false;
            for (int k = 0; k < 3; ++k) o[k] = a[k] / n;
            return true;
        }
        void Apply(const double m[9], const double a[3], double o[3])
        {
            for (int i = 0; i < 3; ++i) o[i] = m[i * 3] * a[0] + m[i * 3 + 1] * a[1] + m[i * 3 + 2] * a[2];
        }
        // Yörünge düzleminde, yerel ufka göre θ açılı itki yönü: u = cos θ ĥ + sin θ r̂, ĥ = n̂ × r̂.
        void SteeringDirection(const double r[3], const double n[3], double theta, double u[3])
        {
            double rh[3], h[3];
            Unit(r, rh);
            Cross(n, rh, h);
            Unit(h, h);
            for (int k = 0; k < 3; ++k) u[k] = std::cos(theta) * h[k] + std::sin(theta) * rh[k];
        }
        void SetDirection(VehicleCommand& c, const double d[3])
        {
            double u[3];
            if (!Unit(d, u)) return;
            c.hasDirection = true;
            for (int k = 0; k < 3; ++k) c.direction[k] = float(u[k]);
        }
    }

    const char* AscentPhaseName(AscentPhase phase)
    {
        switch (phase)
        {
        case AscentPhase::Idle: return "bekliyor";
        case AscentPhase::Vertical: return "düşey tırmanış";
        case AscentPhase::PitchOver: return "yunuslama tekmesi";
        case AscentPhase::GravityTurn: return "yerçekimi dönüşü";
        case AscentPhase::ClosedLoop: return "kapalı döngü güdüm";
        case AscentPhase::Coast: return "motor kesildi";
        case AscentPhase::Done: return "yörüngede";
        case AscentPhase::Failed: return "başarısız";
        default: return "";
        }
    }

    void AscentGuidance::Start(const AscentProgram& program, double time)
    {
        m_program = program;
        m_status = AscentStatus{};
        m_status.phase = AscentPhase::Vertical;
        m_start = time;
        m_solved = false;
        m_nextSolve = 0.0;
        m_cutoffAt = -1.0;
        m_turning = false;
        m_separationPending = false;
    }

    void AscentGuidance::Stop() { m_status.phase = AscentPhase::Idle; }

    AscentGuidance::Prediction AscentGuidance::Predict(const double r0[3], const double v0[3], double mass, double thrust,
        double massFlow, double fuel, double gm, double targetEnergy, double a, double b)
    {
        Prediction p;
        double n[3];
        {
            double h[3];
            Cross(r0, v0, h);
            if (!Unit(h, n) || thrust <= 0.0 || mass <= 0.0) return p;
        }
        double r[3] = { r0[0], r0[1], r0[2] }, v[3] = { v0[0], v0[1], v0[2] };
        const double burnLimit = massFlow > 0.0 ? fuel / massFlow : 1e9;
        auto accel = [&](const double x[3], double tau, double out[3]) {
            const double rn = Len(x);
            double u[3];
            SteeringDirection(x, n, std::clamp(a + b * tau, -MaxPitch, MaxPitch), u);
            const double f = thrust / std::max(1.0, mass - massFlow * tau);
            for (int k = 0; k < 3; ++k) out[k] = -gm * x[k] / (rn * rn * rn) + f * u[k];
        };
        auto energy = [&](const double x[3], const double w[3]) { return 0.5 * Dot(w, w) - gm / Len(x); };
        constexpr double Dt = 1.0;
        double tau = 0.0, e0 = energy(r, v);
        double h0;
        { double hv[3]; Cross(r, v, hv); h0 = Len(hv); }
        double rPrev = Len(r);
        if (e0 >= targetEnergy) { p.ok = true; p.radius = rPrev; p.momentum = h0; return p; }
        while (tau < std::min(burnLimit, 1500.0))
        {
            const double dt = std::min(Dt, burnLimit - tau);
            // RK4 (Butcher tablosu klasik) konum–hız için
            double k1v[3], k1r[3], k2v[3], k2r[3], k3v[3], k3r[3], k4v[3], k4r[3], x[3], w[3];
            accel(r, tau, k1v); for (int k = 0; k < 3; ++k) k1r[k] = v[k];
            for (int k = 0; k < 3; ++k) { x[k] = r[k] + 0.5 * dt * k1r[k]; w[k] = v[k] + 0.5 * dt * k1v[k]; }
            accel(x, tau + 0.5 * dt, k2v); for (int k = 0; k < 3; ++k) k2r[k] = w[k];
            for (int k = 0; k < 3; ++k) { x[k] = r[k] + 0.5 * dt * k2r[k]; w[k] = v[k] + 0.5 * dt * k2v[k]; }
            accel(x, tau + 0.5 * dt, k3v); for (int k = 0; k < 3; ++k) k3r[k] = w[k];
            for (int k = 0; k < 3; ++k) { x[k] = r[k] + dt * k3r[k]; w[k] = v[k] + dt * k3v[k]; }
            accel(x, tau + dt, k4v); for (int k = 0; k < 3; ++k) k4r[k] = w[k];
            for (int k = 0; k < 3; ++k)
            {
                r[k] += dt / 6.0 * (k1r[k] + 2.0 * k2r[k] + 2.0 * k3r[k] + k4r[k]);
                v[k] += dt / 6.0 * (k1v[k] + 2.0 * k2v[k] + 2.0 * k3v[k] + k4v[k]);
            }
            tau += dt;
            const double e1 = energy(r, v);
            double hv[3];
            Cross(r, v, hv);
            const double h1 = Len(hv), r1 = Len(r);
            if (e1 >= targetEnergy)
            {
                // Kesme: enerji adım içinde doğrusal kabulüyle ara değerleme.
                const double f = (targetEnergy - e0) / (e1 - e0);
                p.ok = true;
                p.radius = rPrev + f * (r1 - rPrev);
                p.momentum = h0 + f * (h1 - h0);
                p.time = tau - dt + f * dt;
                return p;
            }
            if (r1 < 0.9 * Len(r0)) return p;   // düştü
            e0 = e1; h0 = h1; rPrev = r1;
        }
        return p;   // yakıt bitti ya da süre aşıldı
    }

    bool AscentGuidance::Solve(const VehicleObservation& o)
    {
        const double gm = o.centerGm;
        const double rp = m_program.referenceRadius + m_program.perigeeAltitude, ra = m_program.referenceRadius + m_program.apogeeAltitude;
        const double targetEnergy = -gm / (rp + ra);
        const double targetMomentum = std::sqrt(2.0 * gm * rp * ra / (rp + ra));
        const double targetRadius = m_program.referenceRadius + m_program.cutoffAltitude;
        const double* r = o.inertialPosition;
        const double* v = o.inertialVelocity;
        double a = m_a, b = m_b;
        if (!m_solved)
        {
            double rh[3], vh[3];
            Unit(r, rh); Unit(v, vh);
            a = std::asin(std::clamp(Dot(rh, vh), -1.0, 1.0));   // uçuş yolu açısı
            b = -a / 300.0;
        }
        else a = m_a + m_b * (o.time - m_epoch);
        auto residual = [&](double aa, double bb, double f[2], Prediction* out) {
            const Prediction p = Predict(r, v, o.mass, o.engineThrust, o.engineMassFlow, o.sustainerFuel, gm, targetEnergy, aa, bb);
            if (out) *out = p;
            if (!p.ok) return false;
            f[0] = (p.radius - targetRadius) / 1000.0;              // km
            f[1] = (p.momentum - targetMomentum) / targetRadius;    // m/s
            return true;
        };
        Prediction best;
        double f[2];
        bool ok = residual(a, b, f, &best);
        if (!ok || !m_solved)
        {
            // Başlangıç: (a, b) ızgarasında hedefe ulaşan ve kalıntısı en küçük yasa (Newton'un yakınsama bölgesine girmek için).
            double bestNorm = ok ? std::hypot(f[0], f[1]) : 1e300;
            for (double ag = -10.0; ag <= 60.0; ag += 2.5)
                for (double bg = -0.30; bg <= 0.101; bg += 0.05)
                {
                    double fg[2];
                    Prediction pg;
                    if (!residual(ag * Deg, bg * Deg, fg, &pg)) continue;
                    const double nrm = std::hypot(fg[0], fg[1]);
                    if (nrm < bestNorm) { bestNorm = nrm; a = ag * Deg; b = bg * Deg; f[0] = fg[0]; f[1] = fg[1]; best = pg; ok = true; }
                }
        }
        for (int it = 0; ok && it < 8; ++it)
        {
            if (std::fabs(f[0]) < 1.0 && std::fabs(f[1]) < 1.0) break;
            constexpr double Da = 1e-3, Db = 1e-5;
            double fa[2], fb[2];
            if (!residual(a + Da, b, fa, nullptr) || !residual(a, b + Db, fb, nullptr)) break;
            const double J[4] = { (fa[0] - f[0]) / Da, (fb[0] - f[0]) / Db, (fa[1] - f[1]) / Da, (fb[1] - f[1]) / Db };
            const double det = J[0] * J[3] - J[1] * J[2];
            if (std::fabs(det) < 1e-12) break;
            double da = -(J[3] * f[0] - J[1] * f[1]) / det, db = -(-J[2] * f[0] + J[0] * f[1]) / det;
            da = std::clamp(da, -0.1, 0.1);
            db = std::clamp(db, -0.001, 0.001);
            // Sönümlü adım: kalıntı küçülmezse yarıla.
            double lambda = 1.0, fn[2];
            Prediction pn;
            bool improved = false;
            for (int k = 0; k < 5; ++k, lambda *= 0.5)
            {
                if (residual(a + lambda * da, b + lambda * db, fn, &pn) && std::hypot(fn[0], fn[1]) < std::hypot(f[0], f[1]))
                {
                    improved = true;
                    break;
                }
            }
            if (!improved) break;
            a += lambda * da; b += lambda * db;
            f[0] = fn[0]; f[1] = fn[1];
            best = pn;
        }
        if (!ok) return false;
        m_a = a; m_b = b; m_epoch = o.time;
        m_solved = true;
        m_status.timeToGo = best.time;
        m_status.residualRadius = f[0] * 1000.0;
        m_status.residualMomentum = f[1];
        m_status.converged = std::fabs(f[0]) < 1.0 && std::fabs(f[1]) < 1.0;
        return true;
    }

    VehicleCommand AscentGuidance::Update(const VehicleObservation& o)
    {
        VehicleCommand c;
        if (!Active() || !o.hasInertial) return c;
        const double t = o.time - m_start;
        m_status.missionTime = t;

        // Yerel düşey, doğu, kuzey (sahne ekseninde)
        double rh[3], up[3], east[3], north[3], course[3];
        Unit(o.inertialPosition, rh);
        Apply(o.sceneFromInertial, rh, up);
        // Yerel düşey = çekül doğrultusu: basık cisimde elipsoit normali (PilotAssist), yörünge özeti yoksa jeosentrik radyal.
        // Dikey yükseliş ve yunuslama açısı buna göredir.
        if (o.hasOrbit) for (int k = 0; k < 3; ++k) up[k] = o.localUp[k];
        Cross(o.centerPole, up, east);
        if (!Unit(east, east)) { east[0] = 1.0; east[1] = east[2] = 0.0; }
        Cross(up, east, north);
        const double az = m_program.azimuthDeg * Deg;
        for (int k = 0; k < 3; ++k) course[k] = std::cos(az) * north[k] + std::sin(az) * east[k];

        // Kat ayırma: boş yan iticiler; yan iticiler gittikten sonra zamanı gelen itkisiz kat.
        if (o.boosterAttached && o.boosterFuel <= 0.0)
        {
            c.separateStage = true;
            ++m_status.stagings;
        }
        else if (!o.boosterAttached && o.inertStageNext
            && t >= (o.inertStageTime > 0.0 ? o.inertStageTime : m_program.jettisonTime) && m_status.phase != AscentPhase::Coast)
        {
            c.separateStage = true;
            ++m_status.stagings;
        }

        auto pitchOf = [&](const float d[3]) {
            const double dd[3] = { d[0], d[1], d[2] };
            return std::asin(std::clamp(Dot(dd, up), -1.0, 1.0)) / Deg;
        };
        switch (m_status.phase)
        {
        case AscentPhase::Vertical:
            c.throttle = 1.0f;
            SetDirection(c, up);
            if (t >= m_program.verticalTime) m_status.phase = AscentPhase::PitchOver;
            break;
        case AscentPhase::PitchOver:
        case AscentPhase::GravityTurn:
        {
            c.throttle = 1.0f;
            if (m_status.phase == AscentPhase::PitchOver)
            {
                const double s = std::clamp((t - m_program.verticalTime) / std::max(1e-3, m_program.pitchKickDuration), 0.0, 1.0);
                const double k = m_program.pitchKickDeg * Deg * s;
                for (int i = 0; i < 3; ++i) m_kickDir[i] = std::cos(k) * up[i] + std::sin(k) * course[i];
                if (s >= 1.0) m_status.phase = AscentPhase::GravityTurn;
                SetDirection(c, m_kickDir);
                break;
            }
            // Hız vektörü tekme açısına yetişince sıfır hücum açısı (havaya göre hız yönü).
            double va[3];
            const bool hasAir = o.hasAir && Unit(o.airVelocity, va);
            if (!m_turning && hasAir && std::acos(std::clamp(Dot(va, up), -1.0, 1.0)) >= m_program.pitchKickDeg * Deg) m_turning = true;
            if (m_turning && hasAir) SetDirection(c, va);
            else SetDirection(c, m_kickDir);
            if (!o.boosterAttached && !c.separateStage && (!o.hasAir || o.dynamicPressure < 5000.0))
            {
                m_status.phase = AscentPhase::ClosedLoop;
                m_nextSolve = o.time;
            }
            break;
        }
        case AscentPhase::ClosedLoop:
        {
            const double gm = o.centerGm;
            const double rp = m_program.referenceRadius + m_program.perigeeAltitude, ra = m_program.referenceRadius + m_program.apogeeAltitude;
            const double targetEnergy = -gm / (rp + ra);
            const double energy = 0.5 * Dot(o.inertialVelocity, o.inertialVelocity) - gm / Len(o.inertialPosition);
            // Özgül enerjiyi yalnız itki değiştirir: dε/dt = v · a.
            double accel[3];
            BurnCutoff::Acceleration(o, o.engineThrust / std::max(o.mass, 1.0), accel);
            const double remaining = BurnCutoff::TimeToGo(energy, targetEnergy, Dot(o.inertialVelocity, accel));
            if (energy >= targetEnergy || BurnCutoff::Complete(remaining))
            {
                c.throttle = 0.0f;
                c.attitudeMode = static_cast<int>(AttitudeMode::Coast);
                m_status.cutoffTime = m_cutoffAt >= 0.0 ? std::min(t, m_cutoffAt) : t;
                m_status.phase = AscentPhase::Coast;
                break;
            }
            if (o.engineThrust <= 0.0)
            {
                m_status.phase = AscentPhase::Failed;   // yakıt bitti, hedef enerjiye varılmadı
                break;
            }
            if (o.time >= m_nextSolve && (!m_solved || m_status.timeToGo - (o.time - m_epoch) > FreezeTime))
            {
                Solve(o);
                m_nextSolve = o.time + 1.0;
            }
            c.throttle = 1.0f;
            c.burnTime = remaining;
            m_cutoffAt = remaining >= 0.0 ? t + remaining : -1.0;
            if (m_solved)
            {
                double n[3], hv[3], u[3], d[3];
                Cross(o.inertialPosition, o.inertialVelocity, hv);
                Unit(hv, n);
                SteeringDirection(o.inertialPosition, n, std::clamp(m_a + m_b * (o.time - m_epoch), -MaxPitch, MaxPitch), u);
                Apply(o.sceneFromInertial, u, d);
                SetDirection(c, d);
            }
            break;
        }
        case AscentPhase::Coast:
            c.throttle = 0.0f;
            if (t >= m_status.cutoffTime + m_program.separationDelay)
            {
                c.separateStage = true;
                ++m_status.stagings;
                m_status.phase = AscentPhase::Done;
            }
            break;
        default:
            break;
        }
        if (c.hasDirection) m_status.pitchDeg = pitchOf(c.direction);
        return c;
    }
}
