#pragma once

// Kaya alanını (Engine/Physics/RockField.h) GPU örneklemesiyle (instancing) çizer: aynı model bir çizim çağrısında çok kez
// (Real-Time Rendering 4. bs. §18.4.2). Kare başına: kameranın çevresindeki hücreler boy sınıfına göre bulunur, eksikler kare
// başına sınırlı sayıda üretilir (önbellekte kalır), ekranda MinPixels'ten küçük ya da görüş hacmi dışındaki kayalar elenir,
// kalanlar (model, ayrıntı düzeyi) başına bir örnek aralığına yazılır.

#include "../../Engine/Graphics/Pbr/PbrRenderer.h"
#include "../../Engine/Physics/RockField.h"
#include "ViewerRendering.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace NebulaApp
{
    class RockFieldRenderer
    {
    public:
        static constexpr double MinPixels = 1.5;         // bundan küçük görünen kaya çizilmez
        static constexpr double Lod0Pixels = 60.0;       // bundan büyük görünen: tam model
        static constexpr double Lod1Pixels = 16.0;       // bundan büyük: _lod1, küçük: _lod2
        static constexpr size_t RocksPerFrame = 500;     // kare başına en çok üretilen kaya

        struct Batch { std::string mesh; uint32_t first = 0, count = 0; };
        struct Stats { size_t cells = 0, rocks = 0, drawn = 0, pending = 0; };

        void Initialize(Nebula::Renderer& renderer) { m_renderer = &renderer; }
        void Shutdown();
        // Modelin ayrıntı düzeyi adı: "model:a/kaya.glb" → "model:a/kaya_lod1.glb".
        static std::string LodName(const std::string& mesh, int lod);

        // name: önbellek anahtarı (varlık adı). body: arazi çarpıştırıcılı cisim. Görünen kayaların aralıkları batches'e yazılır; reach:
        // en uzak kayanın kameraya uzaklığı (m).
        void Select(const std::string& name, const Nebula::RockFieldComponent& field, const Nebula::Entity& body, const FrameContext& frame,
            std::vector<Batch>& batches, float& reach);
        const std::shared_ptr<Nebula::GpuBuffer>& Instances() const { return m_buffer; }
        // Kare hazırlığının sonunda: bu karede seçilmeyen alanlar bırakılır.
        void EndFrame();
        Stats GetStats() const { return m_last; }

    private:
        struct CachedCell { std::vector<Nebula::RockField::Rock> rocks; uint64_t lastUsed = 0; };
        struct Field
        {
            uint64_t fingerprint = 0, lastUsed = 0;
            Nebula::ColliderComponent collider;      // kopya: şekil buna işaret eder
            Nebula::CraterTerrain::Shape shape;
            std::map<Nebula::RockField::Cell, CachedCell> cells;
        };
        Nebula::Renderer* m_renderer = nullptr;
        std::map<std::string, std::unique_ptr<Field>> m_fields;
        std::shared_ptr<Nebula::GpuBuffer> m_buffer;
        uint32_t m_capacity = 0;                          // örnek
        std::vector<float> m_instances;                   // bu kare (Pbr::InstanceFloats)
        std::vector<Nebula::RockField::Cell> m_cells;
        uint64_t m_frame = 0;
        Stats m_stats, m_last;
    };
}
