#include "ModelLibrary.h"
#include "TerrainMesh.h"
#include "../Rendering/RockFieldRenderer.h"
#include "../../Engine/Physics/PhysicsWorld.h"

#include <algorithm>

#include <filesystem>

namespace NebulaApp
{
    namespace fs = std::filesystem;

    std::string ModelLibrary::DisplayName(const std::string& mesh)
    {
        if (!IsModelMesh(mesh)) return mesh;
        const std::string path = PathOf(mesh);
        const size_t slash = path.find_last_of("/\\");
        return slash == std::string::npos ? path : path.substr(slash + 1);
    }

    std::string ModelLibrary::NormalizePath(const std::string& path)
    {
        std::error_code ec;
        const fs::path p = fs::u8path(path);
        const fs::path absolute = fs::absolute(p, ec);
        if (ec) return fs::path(p).generic_u8string();
        const fs::path cwd = fs::current_path(ec);
        if (!ec)
        {
            const fs::path relative = absolute.lexically_normal().lexically_relative(cwd);
            if (!relative.empty() && *relative.begin() != fs::path("..")) return relative.generic_u8string();
        }
        return absolute.lexically_normal().generic_u8string();
    }

    ModelRecord& ModelLibrary::Record(const std::string& meshName)
    {
        for (ModelRecord& r : m_records)
            if (r.meshName == meshName) return r;
        m_records.push_back({});
        m_records.back().meshName = meshName;
        m_records.back().path = PathOf(meshName);
        return m_records.back();
    }

    const ModelRecord* ModelLibrary::Find(const std::string& meshName) const
    {
        for (const ModelRecord& r : m_records)
            if (r.meshName == meshName) return &r;
        return nullptr;
    }

    bool ModelLibrary::Load(const std::string& path, PrimitiveCache& cache, std::string* meshName, std::string* error)
    {
        const std::string normalized = NormalizePath(path);
        const std::string name = std::string(Prefix) + normalized;
        ModelRecord& record = Record(name);
        PrimitiveData data;
        std::string message;
        record.loaded = Nebula::ModelImporter::Import(normalized, data, &record.info, &message);
        record.error = record.loaded ? std::string() : message;
        if (!record.loaded)
        {
            if (error) *error = message;
            return false;
        }
        cache.AddMesh(name, std::move(data), record.info.materials);
        if (meshName) *meshName = name;
        return true;
    }

    bool ModelLibrary::Resolve(const Nebula::Scene& scene, PrimitiveCache& cache)
    {
        bool any = false;
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (e.meshRenderer && TerrainMesh::IsTerrainMesh(e.meshRenderer->mesh))
            {
                // Arazi ağı: kaynak nesnenin kraterli küre çarpıştırıcısından; kraterler/yarıçap değişince yeniden üretilir.
                const std::string& meshName = e.meshRenderer->mesh;
                const std::string source = TerrainMesh::SourceOf(meshName);
                const Nebula::Entity* body = nullptr;
                for (const Nebula::Entity& other : scene.Entities())
                    if (other.name == source && other.collider && other.collider->shape == Nebula::ColliderShape::Sphere) { body = &other; break; }
                if (!body) continue;
                const double radius = Nebula::ColliderWorldRadius(*body);
                const uint64_t fingerprint = TerrainMesh::Fingerprint(*body->collider, radius);
                auto record = std::find_if(m_terrains.begin(), m_terrains.end(), [&](const TerrainRecord& r) { return r.meshName == meshName; });
                if (record != m_terrains.end() && record->fingerprint == fingerprint && cache.Find(meshName) >= 0) continue;
                cache.AddMesh(meshName, TerrainMesh::Build(*body->collider, radius));
                if (record == m_terrains.end()) m_terrains.push_back({ meshName, fingerprint });
                else record->fingerprint = fingerprint;
                any = true;
                continue;
            }
            if (e.rockField)
                for (const std::string& mesh : e.rockField->meshes)
                    for (int lod = 0; lod < 3; ++lod)
                    {
                        const std::string name = RockFieldRenderer::LodName(mesh, lod);
                        std::error_code ec;
                        if (!IsModelMesh(name) || cache.Find(name) >= 0) continue;
                        if (const ModelRecord* known = Find(name); known && !known->loaded) continue;
                        if (lod > 0 && !fs::exists(fs::u8path(PathOf(name)), ec)) continue;   // uzak düzeyler isteğe bağlı
                        any |= Load(PathOf(name), cache, nullptr, nullptr);
                    }
            if (!e.meshRenderer || !IsModelMesh(e.meshRenderer->mesh) || cache.Find(e.meshRenderer->mesh) >= 0) continue;
            const ModelRecord* known = Find(e.meshRenderer->mesh);
            if (known && !known->loaded) continue; // daha önce hata verdi: her karede yeniden denenmez
            any |= Load(PathOf(e.meshRenderer->mesh), cache, nullptr, nullptr);
        }
        return any;
    }

    void ModelLibrary::ReloadAll(PrimitiveCache& cache)
    {
        const std::vector<ModelRecord> records = m_records;
        for (const ModelRecord& r : records) Load(r.path, cache, nullptr, nullptr);
    }
}
