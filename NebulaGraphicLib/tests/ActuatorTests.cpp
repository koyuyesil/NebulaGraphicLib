// NebulaTests (actuators): çekirdek eyleyici kümesi (Engine/Physics/Actuators) ve araç dinamiğinin RCS'i iticilerden
// türetmesi. Tek eyleyicide τ = r × F + κF; Orion ESM yerleşiminde (24 × 220 N, 45° eğik nozullar, kaymış kütle merkezi)
// her eksende saf kuvvet/tork; dinamikte açı ½(τ/I)t² ve yakıt Σ uF/(Isp g₀); drone pervanesinde tepki torkuyla sapma.
#include "TestRegistry.h"
#include "Engine/Physics/Actuators.h"
#include "Engine/Vehicle/VehicleDynamics.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
    using namespace Nebula;
    int failures = 0;
    void Check(bool ok, const char* what, double measured = 0, double limit = 0)
    {
        std::printf("  %s: %s  (ölçülen %.4g, sınır %.4g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }

    constexpr double Pi = 3.14159265358979323846;

    // MissionScenes.cpp AddOrion ile aynı yerleşim (gövde, kütle merkezi y = −1,1 m): alt sıra 4 küme (0/90/180/270°),
    // egzoz ileri+dışa ve geri+dışa 45°, her yönde 2 nozul; üst sıra 2 yuvarlanma kümesi (0/180°), egzoz ±teğet.
    std::vector<Actuators::Actuator> OrionEsm()
    {
        std::vector<Actuators::Actuator> out;
        const double cant = 45.0 * Pi / 180.0, r = 2.15, pivot = -1.1;
        auto add = [&](const double m[3], const double exhaust[3]) {
            Actuators::Actuator a;
            for (int k = 0; k < 3; ++k) { a.position[k] = m[k] - (k == 1 ? pivot : 0.0); a.direction[k] = -exhaust[k]; }
            a.maxForce = 220.0; a.isp = 270.0;
            out.push_back(a);
        };
        for (int k = 0; k < 4; ++k)
        {
            const double a = 90.0 * k * Pi / 180.0, u[3] = { std::cos(a), 0, std::sin(a) }, t[3] = { -std::sin(a), 0, std::cos(a) };
            for (const double axial : { 1.0, -1.0 })
            {
                const double d[3] = { std::cos(cant) * u[0], axial * std::sin(cant), std::cos(cant) * u[2] };
                for (const double side : { -0.12, 0.12 })
                {
                    const double m[3] = { r * u[0] + side * t[0], -1.9 + 0.1 * axial, r * u[2] + side * t[2] };
                    add(m, d);
                }
            }
        }
        for (int k = 0; k < 2; ++k)
        {
            const double a = 180.0 * k * Pi / 180.0, u[3] = { std::cos(a), 0, std::sin(a) }, t[3] = { -std::sin(a), 0, std::cos(a) };
            for (const double sense : { 1.0, -1.0 })
            {
                const double d[3] = { sense * t[0], 0, sense * t[2] };
                for (const double up : { -0.1, 0.1 })
                {
                    const double m[3] = { r * u[0] + 0.1 * d[0], -1.15 + up, r * u[2] + 0.1 * d[2] };
                    add(m, d);
                }
            }
        }
        return out;
    }

    int Run(int, char**)
    {
        failures = 0;
        std::printf("[1] Tek eyleyici: τ = r × F + κF, kütle akışı\n");
        {
            Actuators::Actuator a;
            a.position[0] = 2.0; a.position[1] = 0.0; a.position[2] = 0.0;
            a.direction[0] = 0.0; a.direction[1] = 0.0; a.direction[2] = 1.0;
            a.maxForce = 100.0; a.isp = 200.0; a.reactionTorque = 0.05;
            const Actuators::Wrench w = Actuators::Evaluate({ a }, { 0.5f });
            // r × F = (2,0,0) × (0,0,50) = (0, −100, 0); κF = (0, 0, 2,5).
            const double e = std::fabs(w.force[2] - 50.0) + std::fabs(w.torque[0]) + std::fabs(w.torque[1] + 100.0) + std::fabs(w.torque[2] - 2.5);
            Check(e < 1e-9, "kuvvet ve tork", e, 1e-9);
            const double flow = Actuators::MassFlow({ a }, { 0.5f }), expected = 50.0 / (200.0 * Actuators::G0);
            Check(std::fabs(flow - expected) < 1e-12, "ṁ = uF/(Isp g₀) (kg/s)", flow, expected);
            a.isp = 0.0;
            Check(Actuators::MassFlow({ a }, { 1.0f }) == 0.0, "Isp 0: itici madde harcamaz");
        }

        std::printf("[2] Orion ESM RCS (24 × 220 N): her eksende saf kuvvet/tork\n");
        Actuators::Set esm;
        esm.Assign(OrionEsm());
        {
            const Actuators::Wrench& cap = esm.Capability();
            std::printf("    kapasite: kuvvet %.0f %.0f %.0f N, tork %.0f %.0f %.0f N·m\n", cap.force[0], cap.force[1], cap.force[2],
                cap.torque[0], cap.torque[1], cap.torque[2]);
            const char* names[6] = { "öteleme X", "öteleme Y (ileri)", "öteleme Z", "yunuslama (X)", "yuvarlanma (Y)", "sapma (Z)" };
            double worstCross = 0.0;
            bool unitLevel = true;
            for (int axis = 0; axis < 6; ++axis)
                for (const double sign : { 1.0, -1.0 })
                {
                    double v[6] = { 0, 0, 0, 0, 0, 0 };
                    v[axis] = sign;
                    const std::vector<float> levels = esm.Allocate(v);
                    const Actuators::Wrench w = Actuators::Evaluate(esm.Items(), levels);
                    const double all[6] = { w.force[0], w.force[1], w.force[2], w.torque[0], w.torque[1], w.torque[2] };
                    const double c[6] = { cap.force[0], cap.force[1], cap.force[2], cap.torque[0], cap.torque[1], cap.torque[2] };
                    const double along = sign * all[axis] / c[axis];
                    double cross = 0.0;
                    for (int k = 0; k < 6; ++k) if (k != axis) cross = std::max(cross, std::fabs(all[k]) / c[k]);
                    int lit = 0;
                    float top = 0.0f;
                    for (float l : levels) { lit += l > 0.0f; top = std::max(top, l); }
                    std::printf("    %s %-18s %2d nozul, eksende %.4f × kapasite, çapraz %.1e\n", sign > 0 ? "+" : "−", names[axis], lit, along, cross);
                    worstCross = std::max(worstCross, cross);
                    unitLevel = unitLevel && top <= 1.0f + 1e-6f && along >= 1.0 - 1e-4;
                }
            Check(std::min({ cap.force[0], cap.force[1], cap.force[2], cap.torque[0], cap.torque[1], cap.torque[2] }) > 0.0, "altı eksen de denetlenebilir");
            Check(worstCross < 1e-3, "istenmeyen eksenlerde etki yok (kapasiteye oran)", worstCross, 1e-3);
            Check(unitLevel, "saf komut ±1 en az kapasiteyi verir, düzeyler ≤ 1");
            // Yuvarlanma: üst kümelerin 4 nozulu × 220 N × 2,15 m kol; alt kümelerin teğet kaymış (±0,12 m) nozulları az ekler.
            const double roll = 4 * 220.0 * 2.15;
            Check(cap.torque[1] >= roll && cap.torque[1] < 1.01 * roll, "yuvarlanma kapasitesi ≥ 4 × 220 N × 2,15 m (+%1 içinde)", cap.torque[1], roll);
            // İleri öteleme: 4 kümenin geri egzozlu 8 nozulu, eksenel bileşen 220 sin 45°.
            const double fwd = 8 * 220.0 * std::sin(45.0 * Pi / 180.0);
            Check(std::fabs(cap.force[1] - fwd) < 1.0, "ileri öteleme kapasitesi 8 × 220 N × sin 45°", cap.force[1], fwd);
            const double all1[6] = { 1, 1, 1, 1, 1, 1 };
            float top = 0.0f;
            for (float l : esm.Allocate(all1)) top = std::max(top, l);
            Check(top <= 1.0f && top > 0.99f, "birleşik komutta doyma: en büyük düzey 1", top, 1.0);
        }

        std::printf("[3] Araç dinamiği RCS'i iticilerden türetir\n");
        {
            VehicleSpec spec;
            spec.dryMass = 20000.0; spec.fuel = 5000.0; spec.radius = 2.5; spec.height = 8.0;
            spec.rcsIsp = 270.0;
            spec.rcs = esm;
            const double I0[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
            VehicleState st = VehicleDynamics::Initial(spec, I0);
            double I[3];
            VehicleDynamics::Inertia(spec, st, I);
            VehicleCommand c; c.rotate[0] = 1.0f;
            const double dt = 1.0 / 120.0;
            const int n = 600;
            double impulse[3] = { 0, 0, 0 };
            for (int i = 0; i < n; ++i)
            {
                const VehicleStepResult r = VehicleDynamics::Step(spec, st, c, nullptr, dt);
                for (int k = 0; k < 3; ++k) impulse[k] += r.force[k] * dt;
            }
            const double t = n * dt, torque = esm.Capability().torque[0];
            // Kütle azalır (eylemsizlik ~%0,3 düşer): ½ τ/I t² ile karşılaştırma bu payla.
            const double expected = 0.5 * torque / I[0] * t * t;
            const double angle = 2.0 * std::atan2(std::sqrt(st.q[1] * st.q[1] + st.q[2] * st.q[2] + st.q[3] * st.q[3]), st.q[0]);
            Check(std::fabs(angle - expected) < 1e-2 * expected, "yunuslama açısı ½(τ/I)t² (rad)", angle, expected);
            Check(std::fabs(st.q[2]) + std::fabs(st.q[3]) < 1e-6, "dönme yalnız gövde x ekseninde", std::fabs(st.q[2]) + std::fabs(st.q[3]), 1e-6);
            const double p = std::sqrt(impulse[0] * impulse[0] + impulse[1] * impulse[1] + impulse[2] * impulse[2]);
            Check(p < 1e-3 * torque * t, "saf dönmede net itki yok (N·s)", p, 1e-3 * torque * t);
            const double flow = Actuators::MassFlow(esm.Items(), st.rcsLevels);
            const double burned = 5000.0 - st.fuel;
            Check(std::fabs(burned - flow * t) < 1e-6 * burned + 1e-9, "yakıt Σ uF/(Isp g₀) × t (kg)", burned, flow * t);
            double axes[3];
            VehicleDynamics::ControlTorqueAxes(spec, st, axes);
            Check(std::fabs(axes[0] - torque) < 1e-9, "denetleyiciye verilen eksen torku = kapasite", axes[0], torque);
        }

        std::printf("[4] Drone pervaneleri (X düzeni, tepki torku): sapma farklı devirle\n");
        {
            // Dört rotor (±0,2, 0, ±0,2), itki +Y, en çok 10 N; tepki torku κ = ±0,02 m (çapraz rotorlar aynı yönde döner).
            std::vector<Actuators::Actuator> rotors;
            const double pos[4][2] = { { 0.2, 0.2 }, { -0.2, 0.2 }, { -0.2, -0.2 }, { 0.2, -0.2 } };
            for (int i = 0; i < 4; ++i)
            {
                Actuators::Actuator a;
                a.position[0] = pos[i][0]; a.position[2] = pos[i][1];
                a.direction[0] = 0; a.direction[1] = 1; a.direction[2] = 0;
                a.maxForce = 10.0;
                a.reactionTorque = (i % 2 == 0) ? 0.02 : -0.02;
                rotors.push_back(a);
            }
            Actuators::Set quad;
            quad.Assign(rotors);
            const double hover[6] = { 0, 0.5, 0, 0, 0, 0 };
            const std::vector<float> h = quad.Allocate(hover);
            const Actuators::Wrench wh = Actuators::Evaluate(rotors, h);
            Check(std::fabs(wh.force[1] - 20.0) < 1e-6 && std::fabs(wh.torque[1]) < 1e-9, "askıda: 4 rotor eşit, 20 N, sapma torku yok", wh.force[1], 20.0);
            // Askı + sapma komutu (sapma kapasitesi saf eksende 0: tork kuvvetsiz üretilemez; ölçek başvuru biriminde).
            const double yaw[6] = { 0, 0.5, 0, 0, 0.05, 0 };
            const std::vector<float> y = quad.Allocate(yaw);
            const Actuators::Wrench wy = Actuators::Evaluate(rotors, y);
            Check(wy.torque[1] > 0.0 && y[0] > y[1] && y[2] > y[3], "sapma: κ > 0 rotorlar hızlanır, tork +Y", wy.torque[1], 0.0);
            Check(std::fabs(wy.torque[0]) + std::fabs(wy.torque[2]) < 1e-9, "yunuslama/yatış torku yok", std::fabs(wy.torque[0]) + std::fabs(wy.torque[2]), 1e-9);
            Check(quad.Capability().torque[1] == 0.0, "saf sapma kapasitesi 0 (eksik eyleyicili küme)", quad.Capability().torque[1], 0.0);
            Check(std::fabs(quad.Reach(1, true) - 40.0) < 1e-6 && quad.Reach(1, false) == 0.0, "dik itki: +Y 4 × 10 N, −Y yok", quad.Reach(1, true), 40.0);
        }

        std::printf("[5] Yönlendirilebilir motorlar (SLS: 4 RS-25 ±10,5°/±8,5° + 2 SRB ±5°)\n");
        {
            const double deg = Pi / 180.0;
            std::vector<Actuators::GimbalEngine> eng;
            auto add = [&](double x, double y, double z, double a, double b, double thrust) {
                Actuators::GimbalEngine e;
                e.position[0] = x; e.position[1] = y; e.position[2] = z;
                e.maxAngle[0] = a * deg; e.maxAngle[1] = b * deg; e.thrust = thrust;
                eng.push_back(e);
            };
            // Kütle merkezi kökende; motorlar 40 m aşağıda (kalkış yığını ölçeği).
            for (const double x : { -2.05, 2.05 })
                for (const double z : { -2.05, 2.05 }) add(x, -40.0, z, 10.5, 8.5, 1.86e6);
            add(-6.4, -36.0, 0.0, 5.0, 5.0, 15.85e6);
            add(6.4, -36.0, 0.0, 5.0, 5.0, 15.85e6);
            double cap[3];
            Actuators::GimbalCapability(eng, cap);
            std::printf("    kapasite: yunuslama %.3g, yuvarlanma %.3g, sapma %.3g N·m\n", cap[0], cap[1], cap[2]);
            Check(cap[0] > 0.0 && cap[1] > 0.0 && cap[2] > 0.0, "üç eksen de denetlenebilir (yuvarlanma farklı açıyla)");
            bool exact = true, within = true;
            double worst = 0.0;
            for (int axis = 0; axis < 3; ++axis)
                for (const double frac : { 0.1, -0.5 })
                {
                    double want[3] = { 0, 0, 0 };
                    want[axis] = frac * cap[axis];
                    std::vector<double> ang;
                    Actuators::AllocateGimbals(eng, want, ang);
                    const Actuators::Wrench w = Actuators::EvaluateGimbals(eng, ang);
                    for (size_t j = 0; j < ang.size(); ++j) within = within && std::fabs(ang[j]) <= eng[j / 2].maxAngle[j % 2] + 1e-12;
                    double err = 0.0;
                    for (int k = 0; k < 3; ++k) err = std::max(err, std::fabs(w.torque[k] - want[k]));
                    // Doğrusallaştırma hatası küçük açıda ~(δ²/2): kapasitenin %2'si içinde.
                    worst = std::max(worst, err / cap[axis]);
                    exact = exact && err < 0.02 * cap[axis];
                }
            Check(exact, "istenen tork tam dönmeyle elde edilir (kapasiteye oran)", worst, 0.02);
            Check(within, "açılar sınırlar içinde");
            // Doyma: kapasitenin 3 katı istenince açılar sınırda kalır, tork istenen yönde.
            double big[3] = { 3.0 * cap[0], 0.0, 0.0 };
            std::vector<double> ang;
            Actuators::AllocateGimbals(eng, big, ang);
            const Actuators::Wrench w = Actuators::EvaluateGimbals(eng, ang);
            bool lim = true;
            for (size_t j = 0; j < ang.size(); ++j) lim = lim && std::fabs(ang[j]) <= eng[j / 2].maxAngle[j % 2] + 1e-12;
            Check(lim && w.torque[0] >= 0.95 * cap[0], "doymada sınırda, tork ≥ kapasite", w.torque[0], cap[0]);
            // Denge: kütle merkezi 0,5 m +X'te → sıfır açıda tork var; sıfır tork istenince motorlar onu giderir.
            std::vector<Actuators::GimbalEngine> off = eng;
            for (Actuators::GimbalEngine& e : off) e.position[0] -= 0.5;
            const double zero[3] = { 0, 0, 0 };
            Actuators::AllocateGimbals(off, zero, ang);
            const Actuators::Wrench t = Actuators::EvaluateGimbals(off, ang), t0 = Actuators::EvaluateGimbals(off, {});
            const double res = std::sqrt(t.torque[0] * t.torque[0] + t.torque[1] * t.torque[1] + t.torque[2] * t.torque[2]);
            const double was = std::sqrt(t0.torque[0] * t0.torque[0] + t0.torque[1] * t0.torque[1] + t0.torque[2] * t0.torque[2]);
            Check(res < 1e-2 * was, "kaymış kütle merkezinde denge açısı (kalan tork oranı)", res / was, 1e-2);
            // Yanal kuvvet: yunuslama torku için motorlar dönünce yan kuvvet de doğar (saf tork değil).
            double pitch[3] = { 0.5 * cap[0], 0, 0 };
            Actuators::AllocateGimbals(eng, pitch, ang);
            const Actuators::Wrench wp = Actuators::EvaluateGimbals(eng, ang);
            Check(std::fabs(wp.force[2]) > 0.0, "yunuslamada yanal (Z) itki bileşeni var (N)", wp.force[2], 0.0);
        }

        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(actuators, "Eyleyiciler: kuvvet/tork, Orion ESM RCS dağıtımı, dinamik türetme, drone pervanesi", Run, false)
