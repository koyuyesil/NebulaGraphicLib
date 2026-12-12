#pragma once

// Nesne varlığı (prefab): sahneye eklenebilen hazır nesne şablonu. Bileşenleri (mesh, malzeme, fiziksel malzeme,
// rijit cisim, çarpıştırıcı, ışık, oyun bileşenleri, betik) bir prototip nesnede tutar; sahneye eklenince prototip
// kopyalanır ve fiziksel malzemenin türettiği özellikler (kütle, μ, e) hemen uygulanır.
// Yöntem: prototip tabanlı nesne şablonu (Gamma ve ark., "Design Patterns", Prototype; Gregory, "Game Engine
// Architecture" §16.3 "World Chunk Data Formats" ve prefab/şablon kavramı).
//
// Dosya biçimi (.nobject), sahne dosyasının nesne bloğunu kullanır:
//   NebulaObject 1
//   asset "Çelik bilye" "Fizik"
//   description "…"
//   entity "Çelik bilye" 0
//     … (SceneSerializer ile aynı bileşen satırları)
//   end

#include "PhysicsMaterialSystem.h"
#include "Scene.h"

#include <string>
#include <vector>

namespace Nebula
{
    struct ObjectAsset
    {
        std::string id;           // kalıcı kimlik = dosya adı (uzantısız, ASCII)
        std::string name;
        std::string category;
        std::string description;
        Entity prototype;         // kimliği kullanılmaz
        std::string path;         // kaydedildiği dosya (UTF-8); boş: yalnız bellekte
    };

    class ObjectAssetLibrary
    {
    public:
        static constexpr const char* Extension = ".nobject";

        static std::string ToText(const ObjectAsset& asset);
        static bool FromText(ObjectAsset& asset, const std::string& text, std::string* error = nullptr);
        static bool SaveFile(const ObjectAsset& asset, const std::string& path, std::string* error = nullptr);
        static bool LoadFile(ObjectAsset& asset, const std::string& path, std::string* error = nullptr);

        // Sahnedeki bir nesneden varlık: çalışma anı durumu (hız, iz noktaları, fizik eşitleme) temizlenir.
        static ObjectAsset FromEntity(const Entity& entity, const std::string& name, const std::string& category,
            const std::string& description = {});
        // Türkçe addan dosya adına uygun kimlik: "Çelik bilye" → "celik_bilye".
        static std::string MakeId(const std::string& name);

        // Prototipi sahneye kopyalar: konum = prototip konumu + offset (yalnız yatay bileşenler kullanılır, yükseklik
        // prototipte kalır: zemin, duvar gibi nesneler yerinde durur). Fiziksel malzeme hemen uygulanır.
        static EntityId Instantiate(Scene& scene, const ObjectAsset& asset, const Geometry::Vec3& offset,
            const PhysicalMaterialDatabase& materials, const MeshVolumeQuery& meshVolume);

        // Aynı kimlik varsa yerine koyar.
        void Add(ObjectAsset asset);
        bool Remove(const std::string& id);
        const ObjectAsset* Find(const std::string& id) const;
        const std::vector<ObjectAsset>& All() const { return m_assets; }
        // Kategoriler, ilk görülme sırasıyla.
        std::vector<std::string> Categories() const;

        // Klasördeki .nobject dosyalarını okur (aynı kimlikli bellekteki varlığın yerine geçer). Okunan sayı.
        size_t LoadDirectory(const std::string& directory, std::vector<std::string>* errors = nullptr);
        // Dosyası olmayan varlıkları klasöre <kimlik>.nobject olarak yazar (klasör yoksa oluşturur). Yazılan sayı.
        size_t WriteMissing(const std::string& directory, std::vector<std::string>* errors = nullptr);

    private:
        std::vector<ObjectAsset> m_assets;
    };
}
