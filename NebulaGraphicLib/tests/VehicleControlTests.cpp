// NebulaTests (vehicle): ControlChannel ve araç dinamiği (Engine/Control, Engine/Vehicle/VehicleDynamics).
// Doğrulama analitik çözümlerle: ardışık katların Δv'si (Ciolkovski), sabit torkta dönme açısı ½αt², simetrik topacın
// serbest dönmesi (Euler denklemlerinin kapalı çözümü), SAS sönümleme ve yönelme (Wie §7.3 yasası, PWPF darbeleriyle);
// kaynak birleştirme kuralları ve aynı komut dizisinin kaynaktan bağımsız aynı sonucu vermesi (bit bit).
#include "TestRegistry.h"
#include "Engine/Control/ControlChannel.h"
#include "Engine/Vehicle/VehicleDynamics.h"
#include "Engine/Vehicle/PilotAssist.h"
#include "Engine/Vehicle/VehicleController.h"
#include "Engine/Vehicle/Pwpf.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
    using namespace Nebula;
    int failures = 0;
    void Check(bool ok, const char* what, double measured, double limit)
    {
        std::printf("  %s: %s  (ölçülen %.4g, sınır %.4g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }
    constexpr double Pi = 3.14159265358979323846;
    const double Identity[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };

    VehicleSpec TwoStageRocket()
    {
        VehicleSpec s;
        s.dryMass = 5000.0; s.fuel = 3000.0; s.thrust = 30000.0; s.isp = 316.0;
        s.radius = 2.0; s.height = 4.0;
        StageSpec a; a.dryMass = 20000.0; a.fuel = 150000.0; a.thrust = 2.5e6; a.isp = 300.0; a.length = 30.0;
        StageSpec b; b.dryMass = 4000.0; b.fuel = 30000.0; b.thrust = 4.5e5; b.isp = 420.0; b.length = 10.0;
        s.stages = { a, b };
        s.autoStage = true;
        return s;
    }

    void DeltaVTest()
    {
        std::printf("[1] Ardışık katlarda Δv (Ciolkovski)\n");
        const VehicleSpec spec = TwoStageRocket();
        VehicleState st = VehicleDynamics::Initial(spec, Identity);
        const double expected = VehicleDynamics::DeltaV(spec, st);
        // Serbest uzayda tam gaz; hız, kuvvetin adım ortasındaki kütleye bölümüyle toplanır (ikinci derece).
        VehicleCommand c; c.throttle = 1.0f;
        const double dt = 1e-3;
        double v = 0.0;
        int separations = 0;
        for (int i = 0; i < 2000000; ++i)
        {
            const double m0 = VehicleDynamics::TotalMass(spec, st);
            const int attachedBefore = st.firstAttached;
            const VehicleStepResult r = VehicleDynamics::Step(spec, st, c, nullptr, dt);
            if (r.separated >= 0) ++separations;
            // Ayrılan katın kuru kütlesi adım sonundaki toplamda yok: ortalama kütle yalnız aynı katlarla alınır.
            VehicleState probe = st; probe.firstAttached = attachedBefore;
            const double m1 = VehicleDynamics::TotalMass(spec, probe);
            v += std::sqrt(r.force[0] * r.force[0] + r.force[1] * r.force[1] + r.force[2] * r.force[2]) / (0.5 * (m0 + m1)) * dt;
            if (VehicleDynamics::EngineThrust(spec, st) <= 0.0) break;
        }
        Check(separations == 2, "iki kat sırayla ayrıldı", separations, 2);
        Check(std::fabs(v - expected) < 1e-4 * expected, "toplanan Δv = Σ Isp g0 ln(m0/m1)", v, expected);
        Check(st.fuel >= 0.0 && st.fuel < 1e-6, "aracın yakıtı tükendi", st.fuel, 0.0);
    }

    void RotationTests()
    {
        std::printf("[2] Dönme dinamiği\n");
        VehicleSpec spec; spec.dryMass = 10000.0; spec.fuel = 5000.0; spec.radius = 2.0; spec.height = 6.0; spec.maxTorque = 2000.0;
        // Sabit tork (pitch, gövde x): θ = ½ (τ/I) t²; dönme gövde x çevresinde.
        {
            VehicleState st = VehicleDynamics::Initial(spec, Identity);
            VehicleCommand c; c.rotate[0] = 1.0f;
            const double dt = 1.0 / 240.0;
            const int n = 2400;
            VehicleSpec fixed = spec; fixed.rcsThruster = 0.0;   // kütle sabit kalsın (eylemsizlik değişmesin)
            for (int i = 0; i < n; ++i) VehicleDynamics::Step(fixed, st, c, nullptr, dt);
            double I[3];
            VehicleDynamics::Inertia(fixed, st, I);
            const double t = n * dt, expected = 0.5 * spec.maxTorque / I[0] * t * t;
            const double angle = 2.0 * std::atan2(std::sqrt(st.q[1] * st.q[1] + st.q[2] * st.q[2] + st.q[3] * st.q[3]), st.q[0]);
            Check(std::fabs(angle - expected) < 1e-3 * expected, "sabit torkta açı ½αt² (rad)", angle, expected);
            Check(std::fabs(st.q[2]) + std::fabs(st.q[3]) < 1e-12, "dönme yalnız gövde x ekseninde", std::fabs(st.q[2]) + std::fabs(st.q[3]), 1e-12);
        }
        // Simetrik topaç (I_x = I_z): ω_y sabit, (ω_x, ω_z) Ω = (I_y − I_x)/I_x ω_y hızıyla döner (Wie §5.3).
        {
            VehicleState st = VehicleDynamics::Initial(spec, Identity);
            st.omega[0] = 0.02; st.omega[1] = 0.3; st.omega[2] = 0.0;
            double I[3];
            VehicleDynamics::Inertia(spec, st, I);
            const double Omega = (I[1] - I[0]) / I[0] * 0.3;
            const VehicleCommand idle;
            const double dt = 1.0 / 60.0;
            const int n = 60 * 120;
            for (int i = 0; i < n; ++i) VehicleDynamics::Step(spec, st, idle, nullptr, dt);
            const double t = n * dt;
            // I₁ω̇₁ = (I₂ − I₃)ω₂ω₃ (Wie §5.1): ω̇x = Ω ωz, ω̇z = −Ω ωx → ωx = a cos Ωt, ωz = −a sin Ωt
            const double ex = 0.02 * std::cos(Omega * t), ez = -0.02 * std::sin(Omega * t);
            const double err = std::hypot(st.omega[0] - ex, st.omega[2] - ez);
            Check(std::fabs(st.omega[1] - 0.3) < 1e-12, "ω_y sabit (rad/s)", st.omega[1], 0.3);
            Check(err < 0.02 * 0.02, "(ω_x, ω_z) kapalı çözümle 120 s (%2)", err, 0.02 * 0.02);
            // Dünya ekseninde açısal momentum korunur: L = R I ω.
            double R[9];
            VehicleDynamics::BodyToWorld(st, R);
            const double Lb[3] = { I[0] * st.omega[0], I[1] * st.omega[1], I[2] * st.omega[2] };
            const double L0[3] = { I[0] * 0.02, I[1] * 0.3, 0.0 };
            double dL = 0.0;
            for (int i = 0; i < 3; ++i)
            {
                const double Lw = R[i * 3] * Lb[0] + R[i * 3 + 1] * Lb[1] + R[i * 3 + 2] * Lb[2];
                dL += (Lw - L0[i]) * (Lw - L0[i]);
            }
            const double Lmag = std::sqrt(L0[0] * L0[0] + L0[1] * L0[1]);
            Check(std::sqrt(dL) < 1e-2 * Lmag, "dünya ekseninde açısal momentum korunur (göreli, 120 s)", std::sqrt(dL) / Lmag, 1e-2);
        }
    }

    // Otomatik yönelim döngüsü: AttitudeControl (Wie §7.3) → PWPF → dinamik.
    double RunAttitude(const VehicleSpec& spec, VehicleState& st, const double* direction, double seconds, double* fuelUsed)
    {
        const double dt = 1.0 / 60.0;
        const double fuel0 = st.fuel;
        for (int i = 0; i < int(seconds / dt); ++i)
        {
            AttitudeControlInput in;
            VehicleDynamics::BodyToWorld(st, in.bodyToWorld);
            VehicleDynamics::Inertia(spec, st, in.inertia);
            for (int k = 0; k < 3; ++k) { in.omega[k] = st.omega[k]; in.maxTorque[k] = spec.maxTorque; }
            in.maxRate = spec.maxRate;
            if (direction) { in.hasDirection = true; for (int k = 0; k < 3; ++k) in.direction[k] = direction[k]; }
            double u[3];
            AttitudeControl(in, u);
            VehicleDynamics::Step(spec, st, VehicleCommand{}, u, dt);
        }
        if (fuelUsed) *fuelUsed = fuel0 - st.fuel;
        return std::sqrt(st.omega[0] * st.omega[0] + st.omega[1] * st.omega[1] + st.omega[2] * st.omega[2]);
    }

    void AttitudeTests()
    {
        std::printf("[3] SAS ve yönelme (PWPF darbeleriyle)\n");
        VehicleSpec spec; spec.dryMass = 4500.0; spec.fuel = 2000.0; spec.radius = 2.1; spec.height = 6.4;
        {
            VehicleState st = VehicleDynamics::Initial(spec, Identity);
            st.omega[0] = 0.15; st.omega[1] = -0.05; st.omega[2] = 0.1;
            double used = 0.0;
            const double rate = RunAttitude(spec, st, nullptr, 30.0, &used);
            Check(rate < PilotAssist::HoldCaptureRate, "SAS 30 s'de dönmeyi tutma eşiğinin altına indirir (rad/s)", rate, PilotAssist::HoldCaptureRate);
            Check(used > 0.0 && used < 5.0, "sönümleme yakıtı makul (kg)", used, 5.0);
        }
        {
            VehicleState st = VehicleDynamics::Initial(spec, Identity);
            const double a = 150.0 * Pi / 180.0;
            const double dir[3] = { std::sin(a), std::cos(a), 0.0 };   // itki ekseni (+Y) 150° uzağa
            RunAttitude(spec, st, dir, 40.0, nullptr);
            double R[9];
            VehicleDynamics::BodyToWorld(st, R);
            const double c = R[1] * dir[0] + R[4] * dir[1] + R[7] * dir[2];
            const double err = std::acos(std::fmin(1.0, std::fmax(-1.0, c))) * 180.0 / Pi;
            Check(err < 1.0, "150° yönelme 40 s içinde 1°'ye oturur (°)", err, 1.0);
        }
    }

    bool SameCommand(const VehicleCommand& x, const VehicleCommand& y)
    {
        return x.throttle == y.throttle && std::memcmp(x.translate, y.translate, sizeof(x.translate)) == 0
            && std::memcmp(x.rotate, y.rotate, sizeof(x.rotate)) == 0 && x.attitudeMode == y.attitudeMode
            && x.cycleTarget == y.cycleTarget && x.separateStage == y.separateStage && x.makePlan == y.makePlan
            && x.clearPlan == y.clearPlan && x.startRendezvous == y.startRendezvous && x.stopRendezvous == y.stopRendezvous && x.fineControl == y.fineControl
            && x.timeWarpStep == y.timeWarpStep;
    }

    void ChannelTests()
    {
        std::printf("[4] ControlChannel birleştirme\n");
        ControlChannel ch;
        ch.SetController(ControlSource::Autonomy);
        VehicleCommand autoCmd; autoCmd.throttle = 0.7f; autoCmd.rotate[0] = 0.5f; autoCmd.translate[1] = 0.3f; autoCmd.makePlan = true;
        VehicleCommand human; human.rotate[2] = -1.0f; human.attitudeMode = 1;
        ch.Submit(ControlSource::Autonomy, autoCmd);
        ch.Submit(ControlSource::Human, human);
        bool ov[7];
        VehicleCommand r = ch.Resolve(ov);
        Check(r.rotate[0] == 0.5f && r.rotate[2] == -1.0f && r.translate[1] == 0.3f, "insan yalnız girdiği ekseni ezer", r.rotate[2], -1.0);
        Check(r.throttle == 0.7f && !ov[0], "insanın sıfır gazı denetleyicinin gazını ezmez", r.throttle, 0.7);
        Check(ov[6] && !ov[4], "ezilen eksen bildirilir", ov[6], 1);
        Check(r.makePlan && r.attitudeMode == 1, "ayrık istekler bütün kaynaklardan birleşir", r.attitudeMode, 1);
        r = ch.Resolve();
        Check(r.throttle == 0.0f && !r.makePlan, "verilmeyen kaynak sonraki adımda girdi yok sayılır", r.throttle, 0.0);
        VehicleCommand h2; h2.throttle = 1.0f;
        ch.Submit(ControlSource::Autonomy, autoCmd);
        ch.Submit(ControlSource::Human, h2);
        r = ch.Resolve();
        Check(r.throttle == 1.0f, "insanın gazı denetleyiciyi ezer", r.throttle, 1.0);

        std::printf("[5] Aynı komut dizisi, farklı kaynak: aynı sonuç (bit bit)\n");
        const VehicleSpec spec = TwoStageRocket();
        auto run = [&](ControlSource source) {
            ControlChannel c;
            c.SetController(source);
            c.recording = true;
            VehicleState st = VehicleDynamics::Initial(spec, Identity);
            for (int i = 0; i < 3000; ++i)
            {
                VehicleCommand cmd;
                cmd.throttle = float((i / 300) % 2);
                cmd.rotate[i % 3] = float(std::sin(i * 0.01));
                cmd.separateStage = i == 1500;
                c.Submit(source, cmd);
                VehicleDynamics::Step(spec, st, c.Resolve(), nullptr, 1.0 / 60.0);
            }
            return std::make_pair(st, c.Record());
        };
        const auto a = run(ControlSource::Human), b = run(ControlSource::Script), e = run(ControlSource::External);
        auto same = [](const VehicleState& x, const VehicleState& y) {
            return std::memcmp(x.q, y.q, sizeof(x.q)) == 0 && std::memcmp(x.omega, y.omega, sizeof(x.omega)) == 0
                && x.fuel == y.fuel && x.stageFuel == y.stageFuel && x.firstAttached == y.firstAttached;
        };
        bool recordsEqual = a.second.size() == b.second.size() && a.second.size() == e.second.size();
        for (size_t i = 0; recordsEqual && i < a.second.size(); ++i)
            recordsEqual = SameCommand(a.second[i], b.second[i]) && SameCommand(a.second[i], e.second[i]);
        Check(recordsEqual, "kayıtlı komut dizileri aynı (insan, betik, dış)", recordsEqual, 1);
        Check(same(a.first, b.first) && same(a.first, e.first), "araç durumu bit bit aynı", same(a.first, e.first), 1);
    }

    // Elle dönme (RCAH): girdi açısal hız ister; kaba kipte maxRate, hassas kipte beşte biri; bırakınca hız sönümlenmez
    // (SAS kapalı: serbest), PWPF darbeleri ortalamada istenen hıza oturur.
    void RateCommandTests()
    {
        std::printf("Elle dönme: açısal hız komutu (RCAH)\n");
        for (int fine = 0; fine < 2; ++fine)
        {
            Scene scene;
            Entity& e = scene.CreateEntity("araç");
            e.rigidBody = RigidBodyComponent{};
            VehicleComponent vc;
            vc.spec.dryMass = 2150; vc.spec.fuel = 2353; vc.spec.thrust = 15570; vc.spec.isp = 311; vc.spec.radius = 2.1; vc.spec.height = 2.8;
            e.vehicle = vc;
            e.rigidBody->mass = 4503;
            VehicleCommand c;
            c.fineControl = fine;
            VehicleController::BeginFrame(scene, e, c, nullptr, 0.0);
            VehicleCommand r;
            r.rotate[0] = 1.0f;
            const double h = 1.0 / 60.0;
            double sum = 0.0; int n = 0;
            for (int i = 0; i < 60 * 20; ++i)
            {
                VehicleController::BeginFrame(scene, e, r, nullptr, i * h);
                VehicleController::StepPhysics(scene, nullptr, i * h, h, false);
                if (i >= 60 * 10) { sum += e.vehicle->state.omega[0]; ++n; }
            }
            const double want = vc.spec.maxRate * (fine ? 0.2 : 1.0);
            const double mean = sum / n;
            // PWPF ölü bölgesi |u| < U_on/K iticiyi ateşlemez: hız hatası en çok (U_on/K)·τ·T/I (τ = 0,25 s) kalır.
            double I[3];
            VehicleDynamics::Inertia(e.vehicle->spec, e.vehicle->state, I);
            const Pwpf::Settings ps;
            const double band = ps.onThreshold / ps.gain * 0.25 * vc.spec.maxTorque / I[0];
            Check(mean <= want + 1e-9 && want - mean <= band * 1.05, fine ? "hassas: ortalama hız, istenenin ölü bölge içinde (rad/s)"
                : "kaba: ortalama hız, istenenin ölü bölge içinde (rad/s)", want - mean, band);
            Check(std::fabs(e.vehicle->state.omega[1]) < 1e-3 && std::fabs(e.vehicle->state.omega[2]) < 1e-3, "dokunulmayan eksenler dönmez (rad/s)",
                std::fabs(e.vehicle->state.omega[1]) + std::fabs(e.vehicle->state.omega[2]), 1e-3);
        }
    }

    // Zamanlı kesme (VehicleCommand::burnTime): dört kaynaktan, farklı kare sürelerinde verilen aynı itki süresi aynı yakıtı harcar.
    void TimedCutoffTests()
    {
        std::printf("Zamanlı motor kesme: kare hızından ve kaynaktan bağımsız\n");
        constexpr double Burn = 1.0137, h = 1.0 / 120.0;   // s: kesme adımın içine düşer
        double worst = 0.0, worstRcs = 0.0;
        for (int source = 0; source < static_cast<int>(ControlSource::Count); ++source)
            for (int steps : { 1, 2, 3, 5, 12 })   // kare başına fizik adımı: 120, 60, 40, 24, 10 kare/s
                for (bool rcs : { false, true })
                {
                    Scene scene;
                    Entity& e = scene.CreateEntity("araç");
                    e.rigidBody = RigidBodyComponent{};
                    VehicleComponent vc;
                    vc.spec.dryMass = 2150; vc.spec.fuel = 2353; vc.spec.thrust = 15570; vc.spec.isp = 311; vc.spec.radius = 2.1; vc.spec.height = 2.8;
                    e.vehicle = vc;
                    e.rigidBody->mass = 4503;
                    ControlChannel channel;
                    channel.SetController(static_cast<ControlSource>(source));
                    double t = 0.0;
                    for (int frame = 0; frame * steps < 240; ++frame)
                    {
                        VehicleCommand c;
                        if (t < Burn) { (rcs ? c.translate[1] : c.throttle) = 1.0f; c.burnTime = Burn - t; }
                        channel.Submit(static_cast<ControlSource>(source), c);
                        VehicleController::BeginFrame(scene, e, channel.Resolve(), nullptr, t);
                        for (int i = 0; i < steps; ++i) { VehicleController::StepPhysics(scene, nullptr, t, h, false); t += h; }
                    }
                    const double used = 2353.0 - e.vehicle->state.fuel;
                    if (rcs)
                    {
                        static double first = -1.0;
                        if (first < 0.0) first = used;
                        worstRcs = std::max(worstRcs, used > 0.0 ? std::fabs(used - first) : 1.0);
                    }
                    else worst = std::max(worst, std::fabs(used - Burn * 15570.0 / (311.0 * 9.80665)));
                }
        Check(worst < 1e-4, "ana motor: harcanan yakıt = akış × süre (en büyük fark, kg)", worst, 1e-4);
        Check(worstRcs < 1e-4, "öteleme iticileri: bütün kaynak ve kare hızlarında aynı yakıt (kg)", worstRcs, 1e-4);
        ControlChannel channel;
        channel.SetController(ControlSource::Autonomy);
        VehicleCommand a, human;
        a.throttle = 1.0f; a.burnTime = 0.01; human.throttle = 0.5f;
        channel.Submit(ControlSource::Autonomy, a);
        channel.Submit(ControlSource::Human, human);
        const double left = channel.Resolve().burnTime;
        Check(left < 0.0, "insan gazı alınca otonominin kesme süresi geçersiz", left, -1.0);
    }

    int Run(int, char**)
    {
        failures = 0;
        DeltaVTest();
        RotationTests();
        AttitudeTests();
        ChannelTests();
        RateCommandTests();
        TimedCutoffTests();
        std::printf("\nSonuç: %s (%d hata)\n", failures == 0 ? "TAMAM" : "BAŞARISIZ", failures);
        return failures == 0 ? 0 : 1;
    }
}

NEBULA_TEST(vehicle, "Araç denetimi: ControlChannel, çok kademeli dinamik, SAS (Ciolkovski, Euler denklemleri)", Run, false)
