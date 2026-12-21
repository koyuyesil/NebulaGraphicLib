// NebulaTests (appendage): menteşeli eklentiler (Engine/Vehicle/Appendages) ve hareketli eklentili gövde dinamiği
// (VehicleDynamics, Hughes §3.3). Dış tork yokken bir kanat açılır: dünya eksenindeki toplam açısal momentum
// H = R (I ω + h_rel) sıfır kalmalı; gövde ters yönde döner, açılma bitince durur ve yönelimi kalıcı olarak değişir.
// Ayrıca ileri kinematik: açılmış kanadın ucu beklenen yerde.
#include "TestRegistry.h"
#include "Engine/Vehicle/Appendages.h"
#include "Engine/Vehicle/VehicleDynamics.h"

#include <cmath>
#include <cstdio>

namespace
{
    using namespace Nebula;
    int failures = 0;
    void Check(bool ok, const char* what, double measured, double limit)
    {
        std::printf("  %s: %s  (ölçülen %.6g, beklenen/sınır %.6g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }

    int Run(int, char**)
    {
        failures = 0;
        Scene scene;
        // CreateEntity varlık dizisini büyütebilir: önceki varlığa tutulan başvuru geçersiz kalır. Önce ikisi de oluşturulur.
        const EntityId bodyId = scene.CreateEntity("Gövde").id;
        Entity& wing = scene.CreateEntity("Kanat");
        Entity& body = *scene.Find(bodyId);
        body.vehicle = VehicleComponent{};
        VehicleSpec& spec = body.vehicle->spec;
        spec.dryMass = 2000.0; spec.fuel = 0.0; spec.thrust = 0.0; spec.radius = 1.0; spec.height = 2.0;
        wing.appendage = AppendageComponent{};
        AppendageComponent& a = *wing.appendage;
        a.parent = "Gövde";
        a.pivot[0] = 1.0f;                       // gövdenin +X yüzünde
        a.axis[0] = 0.0f; a.axis[1] = 0.0f; a.axis[2] = 1.0f;
        a.stowedDeg = -90.0f; a.deployedDeg = 0.0f; a.deployStart = 1.0; a.deployDuration = 10.0;
        a.mass = 100.0; a.com[0] = 2.0f;
        a.inertia[0] = 5.0f; a.inertia[1] = 140.0f; a.inertia[2] = 135.0f;

        VehicleState st = VehicleDynamics::Initial(spec, nullptr);
        const VehicleCommand idle{};
        constexpr double Dt = 1.0 / 120.0;
        double worstH = 0.0, peakRate = 0.0;
        for (int i = 0; i < int(14.0 / Dt); ++i)
        {
            const double t = i * Dt;
            Appendages::MassProperties mp;
            if (Appendages::BodyProperties(scene, "Gövde", t + 0.5 * Dt, mp))
            {
                st.appendageMass = mp.mass;
                for (int k = 0; k < 9; ++k) { st.appendageInertia[k] = mp.inertia[k]; st.appendageInertiaRate[k] = mp.inertiaRate[k]; }
                for (int k = 0; k < 3; ++k) { st.appendageMomentum[k] = mp.momentum[k]; st.appendageMomentumRate[k] = mp.momentumRate[k]; }
            }
            VehicleDynamics::Step(spec, st, idle, nullptr, Dt, true, 0.0);
            // H (gövde) = I ω + h_rel, dünyaya R ile.
            double I[3];
            VehicleDynamics::Inertia(spec, st, I);
            double Ib[9] = { I[0], 0, 0, 0, I[1], 0, 0, 0, I[2] };
            for (int k = 0; k < 9; ++k) if (k % 4 != 0) Ib[k] += st.appendageInertia[k];
            double Hb[3], R[9];
            for (int k = 0; k < 3; ++k)
                Hb[k] = Ib[k * 3] * st.omega[0] + Ib[k * 3 + 1] * st.omega[1] + Ib[k * 3 + 2] * st.omega[2] + st.appendageMomentum[k];
            VehicleDynamics::BodyToWorld(st, R);
            double H = 0.0;
            for (int k = 0; k < 3; ++k)
            {
                const double hw = R[k * 3] * Hb[0] + R[k * 3 + 1] * Hb[1] + R[k * 3 + 2] * Hb[2];
                H += hw * hw;
            }
            worstH = std::fmax(worstH, std::sqrt(H));
            peakRate = std::fmax(peakRate, std::fabs(st.omega[2]));
        }
        std::printf("[1] Açısal momentum korunumu (dış tork yok)\n");
        // Kanadın göreli momentumu ~ I ω_rel ≈ (135 + 100·4)·(π/2)/10·1,5 ≈ 130 N·m·s. I ve h_rel her adımda adım ortasındaki
        // değerinde tutulur (birinci mertebe, Δt = 1/120 s): korunum hatası tepe momentumun %0,5'inden küçük.
        Check(worstH < 0.65, "en büyük |H| (N·m·s)", worstH, 0.65);
        Check(peakRate > 1e-3, "gövdenin tepki dönüşü (rad/s, en büyük)", peakRate, 1e-3);
        Check(std::fabs(st.omega[2]) < 1e-5, "açılma bitince gövde durur (rad/s)", std::fabs(st.omega[2]), 1e-5);
        const double yaw = 2.0 * std::atan2(st.q[3], st.q[0]);
        Check(std::fabs(yaw) > 1e-3, "yönelim kalıcı olarak değişti (rad)", std::fabs(yaw), 1e-3);

        std::printf("[2] İleri kinematik\n");
        Appendages::Update(scene, 20.0, 0.0);
        // Açık kanat: menteşe (1, 0, 0), kanat +X boyunca; kütle merkezi (3, 0, 0). Gövde dönüşü sıfır (sahne dönüşü).
        Appendages::MassProperties mp;
        Appendages::BodyProperties(scene, "Gövde", 20.0, mp);
        // Paralel eksen: I_zz = 135 + 100·3² = 1035.
        Check(std::fabs(mp.inertia[8] - 1035.0) < 1e-6, "açık kanadın I_zz katkısı (kg·m²)", mp.inertia[8], 1035.0);
        Check(std::fabs(wing.transform.position.x - 1.0) < 1e-9, "menteşe konumu x (m)", wing.transform.position.x, 1.0);
        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(appendage, "Menteşeli eklentiler: açısal momentum korunumu, ileri kinematik", Run, false)
