#pragma once

// Yeniden kullanılabilir fizik/yörünge hesaplarının çalıştığı yer (CLAUDE.md "Hesaplama yolu: CPU ve GPU").
// Yalnız önerilen hesaplar (N-cisim ivmesi, toplu rota yayılımı) iki yolla yazılır; ikisi aynı arayüzü uygular.

#include <cstdint>

namespace Nebula
{
    enum class ComputeBackend : uint8_t
    {
        Cpu,
        Gpu,       // compute shader, çift duyarlık (fp64); desteklenmiyorsa CPU kullanılır ve tanılamada bildirilir
        Count
    };

    inline const char* ComputeBackendName(ComputeBackend backend) { return backend == ComputeBackend::Gpu ? "gpu" : "cpu"; }
    inline const char* ComputeBackendDisplayName(ComputeBackend backend) { return backend == ComputeBackend::Gpu ? "GPU (fp64 compute)" : "CPU"; }
}
