#pragma once

// Fiziğin GPU (fp64 compute) hesaplayıcısını grafik cihazının ömrüne bağlar. Grafik bloğunda oluşturulur; Release
// (veya yıkıcı) cihaz kapanmadan önce fiziği CPU'ya döndürür ve GPU kaynaklarını bırakır. Cihaz çift duyarlık
// desteklemiyorsa hiçbir şey bağlanmaz: sahne GPU'yu seçse de CPU kullanılır ve tanılamada görünür.

#include "../../Engine/Graphics/Renderer/Renderer.h"
#include "../../Engine/Physics/PhysicsWorld.h"
#include "../../Engine/Simulation/GpuGravity.h"

#include <memory>
#include <string>

namespace NebulaApp
{
    class GpuComputeBinding
    {
    public:
        GpuComputeBinding(Nebula::Renderer& renderer, Nebula::PhysicsWorld& physics)
            : m_physics(physics)
        {
            if (!Nebula::GpuGravity::IsSupported(renderer)) { m_status = "cihaz fp64 compute desteklemiyor"; return; }
            try
            {
                m_gravity = std::make_unique<Nebula::GpuGravity>(renderer);
                m_physics.SetGpuGravity(m_gravity.get());
                m_status = "hazır";
            }
            catch (const std::exception& e)
            {
                m_gravity.reset();
                m_status = std::string("kurulamadı: ") + e.what();
            }
        }
        ~GpuComputeBinding() { Release(); }
        GpuComputeBinding(const GpuComputeBinding&) = delete;
        GpuComputeBinding& operator=(const GpuComputeBinding&) = delete;

        void Release()
        {
            if (m_gravity) m_physics.SetGpuGravity(nullptr);
            m_gravity.reset();
        }
        const std::string& Status() const { return m_status; }

    private:
        Nebula::PhysicsWorld& m_physics;
        std::unique_ptr<Nebula::GpuGravity> m_gravity;
        std::string m_status;
    };
}
