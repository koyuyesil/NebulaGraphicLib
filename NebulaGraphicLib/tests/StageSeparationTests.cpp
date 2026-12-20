// NebulaTests (stagesep): ayrılmış katın serbest uçuşu (Engine/Vehicle/VehicleDynamics FreeStageStep).
//   - Boşlukta SRB: 8 ayırma motoru (8 × 20 000 lbf, 0,8 s) yan hız Δv = F t / m verir, eşit kümeler dönme yaratmaz.
//   - Havada (ρ = 0,05 kg/m³, 1 300 m/s, 3° hücum açısı): kanatsız gövde kararsızdır, hücum açısı büyür (takla).
//   - Dönme sönümü: çapraz akış şeritlerinde ω × r terimi; durgun havada dönen gövde için analitik ω = ω₀/(1 + kω₀t/I).
#include "TestRegistry.h"
#include "Engine/Vehicle/VehicleDynamics.h"
#include <cmath>
#include <cstdio>

namespace
{
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }

    Nebula::StageSpec Srb()
    {
        Nebula::StageSpec st;
        st.side[0] = 6.4;
        st.sepThrust = 8 * 20000.0 * 4.4482216; st.sepDuration = 0.8; st.sepPoint = -1.5; st.sepArm = 23.5;
        st.bodyLength = 54.0; st.bodyDiameter = 3.71; st.noseLength = 7.0;
        return st;
    }

    // Gövde +Y ekseni ile hava hızı arasındaki açı.
    double Alpha(const Nebula::FreeStageState& s, const double v[3])
    {
        Nebula::VehicleState t;
        for (int k = 0; k < 4; ++k) t.q[k] = s.q[k];
        double R[9];
        Nebula::VehicleDynamics::BodyToWorld(t, R);
        const double ax[3] = { R[1], R[4], R[7] };
        const double vn = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        return std::acos((ax[0] * v[0] + ax[1] * v[1] + ax[2] * v[2]) / vn);
    }

    int Run(int, char**)
    {
        fails = 0;
        using namespace Nebula;
        const double mass = 98000.0, h = 1.0 / 120.0;
        {
            StageSpec st = Srb();
            st.sepPoint = 0.0;   // kümeler ağırlık merkezine göre simetrik
            VehicleState vs;
            FreeStageState s = VehicleDynamics::ReleaseStage(st, 0, vs);
            double dv[3] = { 0, 0, 0 };
            const double v0[3] = { 0, 0, 0 };
            for (int i = 0; i < 240; ++i)
            {
                double f[3];
                VehicleDynamics::FreeStageStep(st, s, mass, v0, 0.0, h, f);
                for (int k = 0; k < 3; ++k) dv[k] += f[k] / mass * h;
            }
            const double expect = st.sepThrust * st.sepDuration / mass;
            Check(std::abs(dv[0] - expect) < 1e-3 * expect, "boşlukta BSM yan hızı F t / m (m/s)", dv[0], expect);
            const double w = std::sqrt(s.omega[0] * s.omega[0] + s.omega[1] * s.omega[1] + s.omega[2] * s.omega[2]);
            Check(w < 1e-9, "eşit kümeler dönme yaratmaz (rad/s)", w, 1e-9);
        }
        {
            const StageSpec st = Srb();
            VehicleState vs;
            FreeStageState s = VehicleDynamics::ReleaseStage(st, 0, vs);
            s.burnLeft = 0.0;
            const double a0 = 3.0 * 3.14159265358979323846 / 180.0;
            const double v[3] = { 1300.0 * std::sin(a0), 1300.0 * std::cos(a0), 0.0 };
            for (int i = 0; i < 240; ++i) { double f[3]; VehicleDynamics::FreeStageStep(st, s, mass, v, 0.05, h, f); }
            const double a = Alpha(s, v);
            Check(a > 2.0 * a0, "havada kanatsız gövde kararsız: 2 s'de hücum açısı büyür (rad)", a, 2.0 * a0);
        }
        {
            const StageSpec st = Srb();
            VehicleState vs;
            FreeStageState s = VehicleDynamics::ReleaseStage(st, 0, vs);
            s.burnLeft = 0.0;
            s.omega[2] = 1.0;
            const double v[3] = { 0.0, 0.0, 0.0 }, rho = 1.2, T = 20.0;
            for (int i = 0; i < int(T / h); ++i) { double f[3]; VehicleDynamics::FreeStageStep(st, s, mass, v, rho, h, f); }
            // Analitik: I ω̇ = −k ω², k = ½ ρ C_dc D · 2 ∫₀^{L/2} y³ dy = ρ C_dc D L⁴ / 64 → ω = ω₀ / (1 + k ω₀ t / I).
            double I[3];
            VehicleDynamics::FreeStageInertia(st, mass, I);
            const double k = rho * st.crossflowCd * st.bodyDiameter * std::pow(st.bodyLength, 4) / 64.0;
            const double expect = 1.0 / (1.0 + k * T / I[2]);
            Check(std::abs(s.omega[2] - expect) < 0.03 * expect, "çapraz akış dönmeyi söndürür, ω = ω₀/(1 + kω₀t/I) (rad/s)",
                s.omega[2], expect);
        }
        return fails == 0 ? 0 : 1;
    }
}

NEBULA_TEST(stagesep, "Ayrılmış katın serbest uçuşu: ayırma motorları, aerodinamik kararsızlık, dönme sönümü", Run, false)
