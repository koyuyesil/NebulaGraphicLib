#pragma once

// İçe aktarılan 3D modellerin kaydı. Sahnede model, MeshRenderer'ın mesh adıyla "model:<yol>" olarak tutulur;
// yol, çalışma klasörünün (proje klasörü) altındaysa ona göreli yazılır: sahne dosyası proje taşınınca da açılır.
// Sahne yüklenince eksik modeller ilk karede dosyadan okunur (Resolve); hata veren yol bir kez denenir.

#include "../../Engine/Assets/ModelImporter.h"
#include "../../Engine/Scene/Scene.h"
#include "../Rendering/ViewerRendering.h"

#include <cstdint>
#include <string>
#include <vector>

namespace NebulaApp
{
    struct ModelRecord
    {
        std::string meshName;        // "model:yol"
        std::string path;            // UTF-8, '/' ayraçlı
        bool loaded = false;
        std::string error;
        Nebula::ModelInfo info;
    };

    class ModelLibrary
    {
    public:
        static constexpr const char* Prefix = "model:";
        static bool IsModelMesh(const std::string& mesh) { return mesh.rfind(Prefix, 0) == 0; }
        static std::string PathOf(const std::string& mesh) { return IsModelMesh(mesh) ? mesh.substr(6) : std::string(); }
        // Mesh adı için kısa görünen ad: dosya adı (ör. "model:Assets/robot.glb" → "robot.glb").
        static std::string DisplayName(const std::string& mesh);
        // Yolu çalışma klasörüne göreli (içindeyse) ve '/' ayraçlı hale getirir.
        static std::string NormalizePath(const std::string& path);

        // Dosyayı okuyup önbelleğe ekler (varsa yeniler). Başarılıysa mesh adını yazar.
        bool Load(const std::string& path, PrimitiveCache& cache, std::string* meshName, std::string* error);
        // Sahnedeki eksik model mesh'lerini yükler ve "terrain:<ad>" arazi ağlarını (kraterler değişince yeniden)
        // üretir (TerrainMesh.h). Yeni yüklenen/üretilen olduysa true.
        bool Resolve(const Nebula::Scene& scene, PrimitiveCache& cache);
        // Tüm kayıtlı modelleri dosyadan yeniden okur (dış programda değiştirildiyse).
        void ReloadAll(PrimitiveCache& cache);

        const ModelRecord* Find(const std::string& meshName) const;
        const std::vector<ModelRecord>& Records() const { return m_records; }

    private:
        ModelRecord& Record(const std::string& meshName);
        std::vector<ModelRecord> m_records;
        struct TerrainRecord { std::string meshName; uint64_t fingerprint = 0; };
        std::vector<TerrainRecord> m_terrains;
    };
}
