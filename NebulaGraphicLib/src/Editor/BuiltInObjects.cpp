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

        // Fizik: 10 cm yarıçaplı toplar; kütle malzeme yoğunluğu × küre hacminden.
        struct Ball { const char* material; const char* name; };
        const Ball balls[] = {
            { "steel", "Çelik bilye" }, { "aluminium", "Alüminyum top" }, { "copper", "Bakır top" }, { "gold", "Altın top" },
            { "glass", "Cam bilye" }, { "rubber", "Kauçuk top" }, { "oak", "Ahşap top" }, { "cork", "Mantar top" },
            { "ice", "Buz topu" }, { "abs", "Plastik top" },
        };
        for (const Ball& b : balls)
        {
            ObjectAsset a = FromBuilder(b.name, "Fizik", "Yarıçap 0,1 m küre: rijit cisim + küre çarpıştırıcı. Kütle = ρ · 4/3 π r³; μ ve e malzemeden.",
                [](Nebula::Scene& s) { return CreateMeshEntity(s, "Ico Sphere", true); });
            a.id = std::string("ball_") + b.material;
            Entity& e = a.prototype;
            e.transform.position = { 0.0f, 1.0f, 0.0f };
            e.transform.scale = { 0.1f, 0.1f, 0.1f };
            e.trail.reset();
            e.rigidBody->mutualGravity = false;   // yeryüzü ölçeğinde cisimler arası çekim ihmal edilebilir (~1e-9 N)
            e.collider = Nebula::ColliderComponent{};
            SetPhysicalMaterial(e, b.material, true);
            library.Add(std::move(a));
        }
        {
            ObjectAsset a = FromBuilder("Fiziksel küre (yörünge)", "Fizik",
                "Rijit cisim + çarpıştırıcı + iz; kütle elle (1 kg). Yörünge ve kütleçekimi sahneleri için.",
                [](Nebula::Scene& s) { return CreateMeshEntity(s, "Ico Sphere", true); });
            a.id = "orbit_body";
            a.prototype.transform.scale = { 0.25f, 0.25f, 0.25f };
            a.prototype.collider = Nebula::ColliderComponent{};
            library.Add(std::move(a));
        }

        // Yapı: durağan bloklar (çarpıştırıcısı yok: motorda kutu çarpıştırıcısı henüz bulunmuyor).
        struct Block { const char* material; const char* name; };
        for (const Block& b : { Block{ "concrete", "Beton blok" }, Block{ "brick", "Tuğla blok" }, Block{ "granite", "Granit blok" },
                 Block{ "oak", "Ahşap sandık" } })
        {
            ObjectAsset a = FromBuilder(b.name, "Yapı", "1 m küp, durağan görsel nesne. Rijit cisim eklenirse kütle = ρ · 1 m³.",
                [](Nebula::Scene& s) { return CreateMeshEntity(s, "Cube", false); });
            a.id = std::string("block_") + b.material;
            a.prototype.transform.position = { 0.0f, 0.5f, 0.0f };
            // Yerleşik şekiller birim küreye sığdırılır: küpün yarı kenarı 1/√3. Kenar 1 m için ölçek √3/2.
            constexpr float HalfSqrt3 = 0.8660254f;
            a.prototype.transform.scale = { HalfSqrt3, HalfSqrt3, HalfSqrt3 };
            SetPhysicalMaterial(a.prototype, b.material, true);
            library.Add(std::move(a));
        }
        {
            ObjectAsset a = FromBuilder("Zemin", "Yapı", "Görünür ızgara düzlemi + sonsuz düzlem çarpıştırıcısı (durağan).",
                [](Nebula::Scene& s) { return CreateGroundEntity(s, -1.0f); });
            a.id = "ground";
            SetPhysicalMaterial(a.prototype, "concrete", false);
            library.Add(std::move(a));
        }
        {
            ObjectAsset a = FromBuilder("Duvar", "Yapı", "Dikey ızgara düzlemi + sonsuz düzlem çarpıştırıcısı (10 m genişlik).",
                [](Nebula::Scene& s) { return CreateWallEntity(s, { 0.0f, 0.0f, -5.0f }, 0.0f, 10.0f); });
            a.id = "wall";
            library.Add(std::move(a));
        }

        // Işık
        {
            ObjectAsset a = FromBuilder("Nokta ışık", "Işık", "Kendi ışığını yayan küçük küre + nokta ışık (gölge düşürmez: ışık içinden çıkar).",
                [](Nebula::Scene& s) { return CreateMeshEntity(s, "Ico Sphere", false); });
            a.id = "point_light";
            Entity& e = a.prototype;
            e.transform.position = { 0.0f, 2.0f, 0.0f };
            e.transform.scale = { 0.08f, 0.08f, 0.08f };
            e.light = Nebula::LightComponent{};
            Nebula::SurfaceMaterial& m = e.meshRenderer->material;
            for (int k = 0; k < 3; ++k) m.emissive[k] = e.light->color[k];
            m.emissiveStrength = 4.0f;
            e.meshRenderer->castShadows = false;
            library.Add(std::move(a));
        }

        // Oyun: oyun hissi için elle ayarlanmış değerler (kütle, direnç, itme); fiziksel malzeme atanmaz.
        {
            ObjectAsset a = FromBuilder("Oyuncu topu", "Oyun", "Rijit cisim + küre çarpıştırıcı + hava direnci + Oyuncu kontrolü (WASD, Boşluk).",
                [](Nebula::Scene& s) { return CreatePlayerEntity(s, { 0.0f, 0.5f, 0.0f }); });
            a.id = "player";
            library.Add(std::move(a));
        }
        {
            ObjectAsset a = FromBuilder("Toplanabilir halka", "Oyun", "Dönen halka; oyuncu değince toplanır, puan ekler.",
                [](Nebula::Scene& s) { return CreatePickupEntity(s, { 0.0f, 0.5f, 0.0f }); });
            a.id = "pickup";
            library.Add(std::move(a));
        }
    }
}
