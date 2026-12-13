#pragma once

// N-cisim kütleçekim ivmesi ve toplu rota yayılımı. CPU ve GPU (compute, fp64) yolları aynı arayüzü uygular;
// sahne ayarıyla seçilir (SceneEnvironment::gravityBackend) ve aynı testle karşılaştırılır.
//
// İVME (Newton 1687, Principia III; doğrudan toplama, Aarseth, "Gravitational N-Body Simulations", 2003, §1.2):
//     a_i = Σ_{j≠i} GM_j (x_j − x_i) / |x_j − x_i|³
// Yumuşatma yoktur. Toplama sırası sabittir: j artan sırada (belirlenimci; aynı girdi aynı sonucu verir).
// GM = 0 olan cisim çekmez ama ivmelenir (kütlesiz deneme parçacığı).
//
// TOPLU ROTA YAYILIMI (kısıtlı N-cisim problemi; Curtis, "Orbital Mechanics for Engineering Students", §2.12):
// Kütlesiz araçlar (probe) kütleli cisimlerin alanında ilerler; kütleli cisimlerin hareketi araçlardan bağımsızdır,
// bu yüzden bir kez hesaplanır (konum tablosu, her adım için bir satır) ve bütün araçlar aynı tabloyu kullanır.
// İntegratör: hız-Verlet (Swope ve ark. 1982), sabit adım h:
//     x ← x + v h + a (h²/2);   a' = a(x, tablo[s+1]);   v ← v + (a + a') (h/2)
//
// Sayısal sınırlar: |x_j − x_i| < 1,8·10¹⁹ m (GPU yolu başlangıç tahminini float ile yapar).

#include "../Core/ComputeBackend.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Nebula
{
    // Nokta kütle: konum (m) ve kütleçekim parametresi GM (m³/s²).
    struct PointMass
    {
        double x[3] = { 0.0, 0.0, 0.0 };
        double gm = 0.0;
    };

    class IGravityAccelerator
    {
    public:
        virtual ~IGravityAccelerator() = default;
        virtual ComputeBackend Backend() const = 0;
        // bodies[0..n) birbirini çeker. acc[3i..3i+2] = i. cisme etkiyen ivme (m/s²). Çakışık noktalar (r = 0) atlanır.
        virtual void Accelerations(const PointMass* bodies, size_t n, double* acc) = 0;
    };

    class CpuGravity final : public IGravityAccelerator
    {
    public:
        ComputeBackend Backend() const override { return ComputeBackend::Cpu; }
        void Accelerations(const PointMass* bodies, size_t n, double* acc) override;
    };

    // Tek noktadaki ivme: sources[0..k) cisimlerinin (x) konumunda oluşturduğu alan. Toplu yayılımın iç döngüsü.
    void FieldAt(const PointMass* sources, size_t k, const double x[3], double a[3]);

    // Toplu rota yayılımı isteği.
    struct BatchPropagation
    {
        double step = 1.0;                 // h (s)
        uint32_t steps = 0;                // adım sayısı
        uint32_t sampleEvery = 0;          // > 0: her sampleEvery adımda bir konum örneği (rota çizimi, sapma)
        size_t massiveCount = 0;           // K
        // (steps + 1) × K satır: satır s, t0 + s·h anındaki kütleli cisimler (BuildMassiveTable ile üretilir).
        const PointMass* massiveTable = nullptr;
    };

    class IBatchPropagator
    {
    public:
        virtual ~IBatchPropagator() = default;
        virtual ComputeBackend Backend() const = 0;
        // probes: M × 6 double (x, y, z, vx, vy, vz), giriş ve çıkış. samples (sampleEvery > 0 ise):
        // M × (steps / sampleEvery) × 3 double; araç i'nin k. örneği (k+1)·sampleEvery. adımdaki konumdur.
        virtual void Propagate(const BatchPropagation& request, double* probes, size_t probeCount, double* samples) = 0;
    };

    class CpuBatchPropagator final : public IBatchPropagator
    {
    public:
        ComputeBackend Backend() const override { return ComputeBackend::Cpu; }
        void Propagate(const BatchPropagation& request, double* probes, size_t probeCount, double* samples) override;
    };

    // Kütleli cisimlerin hız-Verlet ile birlikte ilerletilmesi: (steps + 1) × K satırlık konum tablosu.
    // initial: t0 anındaki cisimler, velocities: K × 3 (m/s), adım sonunda son hızlarla güncellenir.
    void BuildMassiveTable(const PointMass* initial, double* velocities, size_t k, double step, uint32_t steps,
        IGravityAccelerator& gravity, std::vector<PointMass>& table);
}
