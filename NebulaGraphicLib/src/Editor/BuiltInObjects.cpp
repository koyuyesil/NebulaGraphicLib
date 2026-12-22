#include "BuiltInObjects.h"

#include "EntityFactory.h"

namespace NebulaApp
{
    namespace
    {
        using Nebula::Entity;
        using Nebula::ObjectAsset;
        using Nebula::ObjectAssetLibrary;

        // Hazır sahnelerin oluşturucularıyla geçici sahnede nesneyi kurar ve varlığa çevirir (tek tanım, iki kullanım).
        template <typename Build>
        ObjectAsset FromBuilder(const std::string& name, const std::string& category, const std::string& description, Build build)
        {
            Nebula::Scene temp;
            const Nebula::EntityId id = build(temp);
            Entity e = *temp.Find(id);
            e.name = name;
            return ObjectAssetLibrary::FromEntity(e, name, category, description);
        }

        void SetPhysicalMaterial(Entity& e, const char* id, bool applyLook)
        {
            e.physicsMaterial = Nebula::PhysicsMaterialComponent{ id, true };
            const Nebula::PhysicalMaterial* m = Nebula::PhysicalMaterialDatabase::BuiltIn().Find(id);
            if (!m) return;
            if (applyLook) Nebula::ApplyMaterialLook(e, *m);
            // Dosyadaki değerler de türetilmiş değerler olsun (küre çarpıştırıcı hacmi mesh'e gerek duymaz).
            Nebula::ApplyPhysicalMaterial(e, *m, {});
        }
    }

    void AddBuiltInObjectAssets(ObjectAssetLibrary& library, const std::vector<std::string>& shapeMeshes)
    {
        // Şekiller: durağan görsel nesne. Fiziksel malzeme (ABS) atanmıştır: rijit cisim eklenirse kütle hacimden gelir.
        for (const std::string& mesh : shapeMeshes)
        {
            ObjectAsset a = FromBuilder(mesh, "Şekiller", "Yerleşik şekil. Rijit cisim eklenirse kütle = ρ V (kapalı mesh hacmi).",
                [&](Nebula::Scene& s) { return CreateMeshEntity(s, mesh, false); });
            a.id = "shape_" + ObjectAssetLibrary::MakeId(mesh);
            SetPhysicalMaterial(a.prototype, "abs", false);
            library.Add(std::move(a));
        }
    }
}
