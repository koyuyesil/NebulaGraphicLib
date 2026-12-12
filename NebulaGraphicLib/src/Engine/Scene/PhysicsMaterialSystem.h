#pragma once

// Fiziksel malzeme sistemi: PhysicsMaterialComponent taşıyan nesnelerin türetilmiş fizik özelliklerini eşitler.
//
//  Kütle  m = ρ V
//  V, nesnenin FİZİK MODELİNİN hacmidir:
//   - küre çarpıştırıcısı varsa ideal küre: V = 4/3 π r³, r = yarıçap × en büyük mutlak ölçek
//     (çarpışma ve kütleçekimi bu küreyle hesaplanır; çizilen çokyüzlü mesh yalnızca görüntüdür),
//   - yoksa kapalı ve yönü tutarlı mesh'in hacmi (Eberly 2002, çokyüzlü kütle özellikleri) × |sx sy sz|.
//  Açık mesh'in hacmi tanımsızdır: kütle elle girilir.

#include "../Assets/PhysicalMaterial.h"
#include "Scene.h"

#include <functional>
#include <optional>
#include <string>

namespace Nebula
{
    // Mesh adına göre ölçeksiz kapalı hacim (m³); hacmi tanımsızsa (açık mesh, bilinmeyen ad) boş.
    using MeshVolumeQuery = std::function<std::optional<double>(const std::string& mesh)>;

    enum class VolumeModel { None, SphereCollider, ClosedMesh };

    struct PhysicalVolume
    {
        VolumeModel model = VolumeModel::None;
        double volume = 0.0;   // m³
    };

    const char* VolumeModelName(VolumeModel model);

    PhysicalVolume ComputePhysicalVolume(const Entity& entity, const MeshVolumeQuery& meshVolume);

    // Malzemeyi nesneye uygular: çarpıştırıcının μ ve e değerleri, rijit cismin kütlesi (massFromVolume ve hacim tanımlıysa).
    // Bir değer değiştiyse true.
    bool ApplyPhysicalMaterial(Entity& entity, const PhysicalMaterial& material, const MeshVolumeQuery& meshVolume);

    // Malzemenin önerilen görünümünü Mesh Renderer'a yazar (modelin kendi malzemeleri kapatılır).
    void ApplyMaterialLook(Entity& entity, const PhysicalMaterial& material);

    // Sahnedeki tüm PhysicsMaterialComponent'leri eşitler (her karede çağrılabilir: değişmeyen değer yazılmaz).
    // Değişen nesne sayısını döndürür.
    size_t UpdatePhysicalMaterials(Scene& scene, const PhysicalMaterialDatabase& database, const MeshVolumeQuery& meshVolume);
}
