#include "ObjectAsset.h"

#include "SceneSerializer.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace Nebula
{
    namespace
    {
        constexpr int FormatVersion = 1;

        void ResetRuntimeState(Entity& e)
        {
            if (e.rigidBody)
            {
                RigidBodyComponent& rb = *e.rigidBody;
                for (double& f : rb.externalForce) f = 0.0;
                rb.simSynced = false;
                rb.writtenFlags = -1;
                rb.writtenMass = 0.0;
            }
            if (e.trail) e.trail->points.clear();
        }
    }

    std::string ObjectAssetLibrary::ToText(const ObjectAsset& asset)
    {
        std::ostringstream o;
        o << "NebulaObject " << FormatVersion << "\n";
        o << "asset " << SceneSerializer::QuoteText(asset.name) << " " << SceneSerializer::QuoteText(asset.category) << "\n";
        if (!asset.description.empty()) o << "description " << SceneSerializer::QuoteText(asset.description) << "\n";
        Entity prototype = asset.prototype;
        prototype.id = InvalidEntity;
        SceneSerializer::WriteEntity(o, prototype);
        return o.str();
    }

    bool ObjectAssetLibrary::FromText(ObjectAsset& asset, const std::string& text, std::string* error)
    {
        auto fail = [&](const std::string& message, int line) {
            if (error) *error = "Satır " + std::to_string(line) + ": " + message;
            return false;
        };
        std::istringstream file(text);
        std::string line;
        int lineNumber = 0;
        if (!std::getline(file, line)) return fail("dosya boş", 0);
        ++lineNumber;
        {
            std::istringstream in(line);
            std::string magic;
            int version = 0;
            in >> magic >> version;
            if (magic != "NebulaObject") return fail("NebulaObject başlığı yok", lineNumber);
            if (version > FormatVersion) return fail("dosya daha yeni bir sürümle yazılmış (" + std::to_string(version) + ")", lineNumber);
        }

        ObjectAsset loaded;
        loaded.id = asset.id;
        loaded.path = asset.path;
        bool inEntity = false, hasEntity = false;
        while (std::getline(file, line))
        {
            ++lineNumber;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::istringstream in(line);
            std::string key;
            if (!(in >> key)) continue;
            bool ok = true;
            if (key == "end") { inEntity = false; continue; }
            if (inEntity) ok = SceneSerializer::ReadEntityLine(loaded.prototype, key, in);
            else if (key == "asset") ok = SceneSerializer::ReadQuotedText(in, loaded.name) && SceneSerializer::ReadQuotedText(in, loaded.category);
            else if (key == "description") ok = SceneSerializer::ReadQuotedText(in, loaded.description);
            else if (key == "entity")
            {
                if (hasEntity) return fail("bir varlıkta yalnız bir nesne olabilir", lineNumber);
                ok = SceneSerializer::ReadQuotedText(in, loaded.prototype.name);
                inEntity = hasEntity = true;
            }
            if (!ok) return fail("'" + key + "' satırı okunamadı", lineNumber);
        }
        if (!hasEntity) return fail("nesne bloğu (entity) yok", lineNumber);
        if (loaded.name.empty()) loaded.name = loaded.prototype.name;
        if (loaded.id.empty()) loaded.id = MakeId(loaded.name);
        ResetRuntimeState(loaded.prototype);
        asset = std::move(loaded);
        return true;
    }

    bool ObjectAssetLibrary::SaveFile(const ObjectAsset& asset, const std::string& path, std::string* error)
    {
        std::ofstream out(fs::u8path(path), std::ios::binary);
        if (!out)
        {
            if (error) *error = "Dosya yazılamadı: " + path;
            return false;
        }
        out << ToText(asset);
        return static_cast<bool>(out);
    }

    bool ObjectAssetLibrary::LoadFile(ObjectAsset& asset, const std::string& path, std::string* error)
    {
        std::ifstream in(fs::u8path(path), std::ios::binary);
        if (!in)
        {
            if (error) *error = "Dosya açılamadı: " + path;
            return false;
        }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        ObjectAsset loaded;
        loaded.id = fs::u8path(path).stem().u8string();
        loaded.path = path;
        if (!FromText(loaded, buffer.str(), error))
        {
            if (error) *error = path + ": " + *error;
            return false;
        }
        asset = std::move(loaded);
        return true;
    }

    ObjectAsset ObjectAssetLibrary::FromEntity(const Entity& entity, const std::string& name, const std::string& category,
        const std::string& description)
    {
        ObjectAsset a;
        a.name = name.empty() ? entity.name : name;
        a.id = MakeId(a.name);
        a.category = category;
        a.description = description;
        a.prototype = entity;
        a.prototype.id = InvalidEntity;
        ResetRuntimeState(a.prototype);
        return a;
    }

    std::string ObjectAssetLibrary::MakeId(const std::string& name)
    {
        // UTF-8 Türkçe harfler ASCII karşılığına; diğer harf dışı karakterler '_'.
        static const struct { const char* utf8; char ascii; } map[] = {
            { "\xC3\xA7", 'c' }, { "\xC3\x87", 'c' }, { "\xC4\x9F", 'g' }, { "\xC4\x9E", 'g' }, { "\xC4\xB1", 'i' }, { "\xC4\xB0", 'i' },
            { "\xC3\xB6", 'o' }, { "\xC3\x96", 'o' }, { "\xC5\x9F", 's' }, { "\xC5\x9E", 's' }, { "\xC3\xBC", 'u' }, { "\xC3\x9C", 'u' },
            { "\xC3\xA2", 'a' }, { "\xC3\xAE", 'i' }, { "\xC3\xBB", 'u' },
        };
        std::string out;
        for (size_t i = 0; i < name.size();)
        {
            bool mapped = false;
            for (const auto& m : map)
                if (name.compare(i, 2, m.utf8) == 0) { out += m.ascii; i += 2; mapped = true; break; }
            if (mapped) continue;
            const unsigned char c = static_cast<unsigned char>(name[i]);
            if (std::isalnum(c) && c < 128) out += static_cast<char>(std::tolower(c));
            else if (!out.empty() && out.back() != '_') out += '_';
            ++i;
        }
        while (!out.empty() && out.back() == '_') out.pop_back();
        return out.empty() ? "nesne" : out;
    }

    EntityId ObjectAssetLibrary::Instantiate(Scene& scene, const ObjectAsset& asset, const Geometry::Vec3& offset,
        const PhysicalMaterialDatabase& materials, const MeshVolumeQuery& meshVolume)
    {
        Entity& e = scene.CreateEntity(asset.prototype.name.empty() ? asset.name : asset.prototype.name);
        const EntityId id = e.id;
        const std::string name = e.name;
        e = asset.prototype;
        e.id = id;
        e.name = name;
        e.transform.position.x += offset.x;
        e.transform.position.z += offset.z;
        ResetRuntimeState(e);
        if (e.physicsMaterial)
            if (const PhysicalMaterial* m = materials.Find(e.physicsMaterial->material)) ApplyPhysicalMaterial(e, *m, meshVolume);
        return id;
    }

    void ObjectAssetLibrary::Add(ObjectAsset asset)
    {
        for (ObjectAsset& a : m_assets)
            if (a.id == asset.id) { a = std::move(asset); return; }
        m_assets.push_back(std::move(asset));
    }

    bool ObjectAssetLibrary::Remove(const std::string& id)
    {
        const auto it = std::find_if(m_assets.begin(), m_assets.end(), [&](const ObjectAsset& a) { return a.id == id; });
        if (it == m_assets.end()) return false;
        m_assets.erase(it);
        return true;
    }

    const ObjectAsset* ObjectAssetLibrary::Find(const std::string& id) const
    {
        for (const ObjectAsset& a : m_assets)
            if (a.id == id) return &a;
        return nullptr;
    }

    std::vector<std::string> ObjectAssetLibrary::Categories() const
    {
        std::vector<std::string> out;
        for (const ObjectAsset& a : m_assets)
            if (std::find(out.begin(), out.end(), a.category) == out.end()) out.push_back(a.category);
        return out;
    }

    size_t ObjectAssetLibrary::LoadDirectory(const std::string& directory, std::vector<std::string>* errors)
    {
        std::error_code ec;
        const fs::path dir = fs::u8path(directory);
        if (!fs::is_directory(dir, ec)) return 0;
        std::vector<fs::path> files;
        for (const auto& entry : fs::directory_iterator(dir, ec))
            if (entry.is_regular_file() && entry.path().extension() == Extension) files.push_back(entry.path());
        std::sort(files.begin(), files.end());
        size_t count = 0;
        for (const fs::path& f : files)
        {
            ObjectAsset a;
            std::string error;
            if (LoadFile(a, f.u8string(), &error)) { Add(std::move(a)); ++count; }
            else if (errors) errors->push_back(error);
        }
        return count;
    }

    size_t ObjectAssetLibrary::WriteMissing(const std::string& directory, std::vector<std::string>* errors)
    {
        std::error_code ec;
        const fs::path dir = fs::u8path(directory);
        size_t count = 0;
        for (ObjectAsset& a : m_assets)
        {
            if (!a.path.empty()) continue;
            fs::create_directories(dir, ec);
            const fs::path file = dir / fs::u8path(a.id + Extension);
            if (fs::exists(file, ec)) { a.path = file.u8string(); continue; }   // kullanıcının dosyası korunur
            std::string error;
            if (SaveFile(a, file.u8string(), &error)) { a.path = file.u8string(); ++count; }
            else if (errors) errors->push_back(error);
        }
        return count;
    }
}
