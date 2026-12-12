#include "PhysicalMaterial.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    float LinearToSrgb(float linear)
    {
        const float c = std::clamp(linear, 0.0f, 1.0f);
        return c <= 0.0031308f ? 12.92f * c : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
    }

    namespace
    {
        // Yalıtkan (dielektrik): taban rengi sRGB verilir.
        SurfaceMaterial Dielectric(float r, float g, float b, float roughness)
        {
            SurfaceMaterial m;
            m.baseColor[0] = r; m.baseColor[1] = g; m.baseColor[2] = b; m.baseColor[3] = 1.0f;
            m.metallic = 0.0f;
            m.roughness = roughness;
            return m;
        }

        // Metal: taban rengi = F0 (doğrusal, RTR Tablo 9.2), sRGB'ye çevrilerek saklanır.
        SurfaceMaterial Metal(float r, float g, float b, float roughness)
        {
            SurfaceMaterial m = Dielectric(LinearToSrgb(r), LinearToSrgb(g), LinearToSrgb(b), roughness);
            m.metallic = 1.0f;
            return m;
        }

        SurfaceMaterial WithMaps(SurfaceMaterial m, const char* base, const char* normal, float uvScale)
        {
            if (base) m.baseColorMap = base;
            if (normal) m.normalMap = normal;
            m.uvScale = uvScale;
            return m;
        }

        PhysicalMaterial Make(const char* id, const char* name, double density, double friction, double restitution, SurfaceMaterial look,
            const char* source)
        {
            PhysicalMaterial p;
            p.id = id; p.name = name; p.density = density; p.friction = friction; p.restitution = restitution;
            p.look = std::move(look);
            p.look.name = name;
            p.source = source;
            return p;
        }

        PhysicalMaterialDatabase BuildBuiltIn()
        {
            PhysicalMaterialDatabase db;
            // Metaller
            db.Add(Make("steel", "Çelik", 7850, 0.57, 0.60, Metal(0.562f, 0.565f, 0.578f, 0.35f),
                "ρ: karbon çeliği (CRC). μ: çelik–çelik (Serway 5.1). Görünüm: demir F0 (RTR 9.2)."));
            db.Add(Make("aluminium", "Alüminyum", 2700, 0.47, 0.50, Metal(0.913f, 0.922f, 0.924f, 0.30f),
                "ρ: CRC. μ: alüminyum–çelik (Serway 5.1). Görünüm: alüminyum F0 (RTR 9.2)."));
            db.Add(Make("copper", "Bakır", 8960, 0.36, 0.40, Metal(0.955f, 0.638f, 0.538f, 0.30f),
                "ρ: CRC. μ: bakır–çelik (Serway 5.1). Görünüm: bakır F0 (RTR 9.2)."));
            db.Add(Make("gold", "Altın", 19300, 0.40, 0.30, Metal(1.000f, 0.782f, 0.344f, 0.25f),
                "ρ: CRC. μ, e: temsilî. Görünüm: altın F0 (RTR 9.2)."));
            // Yalıtkanlar
            db.Add(Make("glass", "Cam", 2500, 0.40, 0.70, Dielectric(0.88f, 0.93f, 0.93f, 0.05f),
                "ρ: soda-kireç camı (CRC). μ: cam–cam (Serway 5.1). Saydamlık çizilmez (opak)."));
            db.Add(Make("rubber", "Kauçuk", 1100, 0.80, 0.85, Dielectric(0.06f, 0.06f, 0.06f, 0.90f),
                "ρ: dolgulu vulkanize kauçuk (CRC aralığı 1,1–1,2 g/cm³). μ: kauçuk–beton (Serway 5.1)."));
            db.Add(Make("oak", "Ahşap (meşe)", 750, 0.20, 0.50, Dielectric(0.55f, 0.38f, 0.22f, 0.70f),
                "ρ: meşe (CRC aralığı 0,60–0,90 g/cm³). μ: ahşap–ahşap (Serway 5.1)."));
            db.Add(Make("cork", "Mantar", 240, 0.50, 0.60, Dielectric(0.70f, 0.55f, 0.38f, 0.90f),
                "ρ: CRC (0,22–0,26 g/cm³). μ, e: temsilî."));
            db.Add(Make("ice", "Buz", 917, 0.03, 0.30, Dielectric(0.85f, 0.92f, 0.98f, 0.10f),
                "ρ: 0 °C buz (CRC). μ: buz–buz (Serway 5.1)."));
            db.Add(Make("abs", "Plastik (ABS)", 1050, 0.35, 0.50, Dielectric(0.80f, 0.12f, 0.10f, 0.40f),
                "ρ: ABS (1,04–1,06 g/cm³). μ, e: temsilî."));
            db.Add(Make("concrete", "Beton", 2400, 0.60, 0.20, WithMaps(Dielectric(0.62f, 0.62f, 0.60f, 0.90f), "builtin:noise", nullptr, 2.0f),
                "ρ: normal beton (CRC aralığı 2,2–2,6 g/cm³). μ, e: temsilî."));
            db.Add(Make("brick", "Tuğla", 1900, 0.60, 0.20,
                WithMaps(Dielectric(1.0f, 1.0f, 1.0f, 0.85f), "builtin:bricks", "builtin:bricks-normal", 1.0f),
                "ρ: tuğla (CRC aralığı 1,4–2,2 g/cm³). μ, e: temsilî."));
            db.Add(Make("granite", "Granit", 2700, 0.60, 0.30, WithMaps(Dielectric(0.50f, 0.48f, 0.47f, 0.55f), "builtin:noise", nullptr, 1.0f),
                "ρ: CRC (2,6–2,8 g/cm³). μ, e: temsilî."));
            return db;
        }
    }

    const PhysicalMaterialDatabase& PhysicalMaterialDatabase::BuiltIn()
    {
        static const PhysicalMaterialDatabase db = BuildBuiltIn();
        return db;
    }

    const PhysicalMaterial* PhysicalMaterialDatabase::Find(const std::string& id) const
    {
        for (const PhysicalMaterial& m : m_materials)
            if (m.id == id) return &m;
        return nullptr;
    }

    void PhysicalMaterialDatabase::Add(PhysicalMaterial material)
    {
        for (PhysicalMaterial& m : m_materials)
            if (m.id == material.id) { m = std::move(material); return; }
        m_materials.push_back(std::move(material));
    }
}
