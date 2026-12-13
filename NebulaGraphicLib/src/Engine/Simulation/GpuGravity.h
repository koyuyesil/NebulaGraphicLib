#pragma once

// NBodyGravity.h arayüzlerinin GPU (compute shader, çift duyarlık) uygulaması. D3D11 (cs_5_0) ve OpenGL 4.3 için
// aynı algoritma; CPU yoluyla aynı toplama sırasını kullanır (j artan).
//
// fp64 KAREKÖK: D3D11 gölgelendirici modeli 5 çift duyarlıkta yalnız toplama, çarpma, karşılaştırma ve dönüşüm sunar
// (karekök ve bölme yoktur). 1/√x, float başlangıç tahmininden Newton–Raphson yinelemesiyle çift duyarlığa çıkarılır:
//     y ← y (3/2 − x y² / 2)
// Her yineleme bağıl hatanın karesini alır (Muller ve ark., "Handbook of Floating-Point Arithmetic", 2010, §5.3;
// Goldschmidt/Newton karekök yöntemleri). float tahmininin hatası ~2⁻²²; 3 yineleme yuvarlama sınırına (birkaç ulp)
// iner. Bu yaklaşık yöntem değildir: sonuç çift duyarlıklı, CPU'daki 1/(r² √r²) ile birkaç ulp içinde aynıdır
// (test: test_gravity). GLSL tarafı da aynı yinelemeyi kullanır; iki API aynı aritmetiği yapar.
//
// Çift duyarlık desteklenmiyorsa (Renderer::SupportsDoublePrecisionCompute) bu sınıflar oluşturulmaz; float'a düşmek
// yapılmaz (CLAUDE.md: yaklaşık yöntem önce sorulur).

#include "../Physics/NBodyGravity.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace Nebula
{
    class Renderer;
    class GpuBuffer;
    class ComputeShader;

    class GpuGravity final : public IGravityAccelerator
    {
    public:
        // renderer, nesnenin ömrü boyunca geçerli kalmalı. Desteklenmiyorsa std::runtime_error.
        explicit GpuGravity(Renderer& renderer);
        static bool IsSupported(const Renderer& renderer);

        ComputeBackend Backend() const override { return ComputeBackend::Gpu; }
        void Accelerations(const PointMass* bodies, size_t n, double* acc) override;

    private:
        void Reserve(size_t n);

        Renderer& m_renderer;
        std::shared_ptr<ComputeShader> m_shader;
        std::shared_ptr<GpuBuffer> m_bodies, m_acc;
        size_t m_capacity = 0;
        std::vector<double> m_scratch;
    };

    class GpuBatchPropagator final : public IBatchPropagator
    {
    public:
        explicit GpuBatchPropagator(Renderer& renderer);

        ComputeBackend Backend() const override { return ComputeBackend::Gpu; }
        // Adımlar parçalar hâlinde gönderilir (her dispatch en çok ChunkSteps adım; sürücü zaman aşımı olmasın).
        void Propagate(const BatchPropagation& request, double* probes, size_t probeCount, double* samples) override;

        static constexpr uint32_t ChunkSteps = 256;

    private:
        Renderer& m_renderer;
        std::shared_ptr<ComputeShader> m_shader;
    };
}
