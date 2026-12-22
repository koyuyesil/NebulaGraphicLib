#pragma once

// Düzenleyicinin "Oluştur" menüsü ve nesne kataloğu için hazır nesneler. Sahneler burada üretilmez: hepsi projedeki
// Scenes/**/*.nscene dosyalarından açılır, düzenleyicide değiştirilip kaydedilir.

#include "../Engine/Scene/Scene.h"

#include <string>

namespace NebulaApp
{
    // Bir mesh'li nesne oluşturur; withRigidBody ise rijit cisim ve iz bileşeni de eklenir.
    Nebula::EntityId CreateMeshEntity(Nebula::Scene& scene, const std::string& mesh, bool withRigidBody);
    // Zemin: görünür ızgara düzlemi + sonsuz düzlem çarpıştırıcısı.
    Nebula::EntityId CreateGroundEntity(Nebula::Scene& scene, float height);
    // Duvar: dikey ızgara düzlemi + sonsuz düzlem çarpıştırıcısı. Normal yatayda (sin ψ, 0, cos ψ) yönüne bakar
    // (ψ = yawDeg); duvarın görünen genişliği width, yüksekliği 1,5 m.
    Nebula::EntityId CreateWallEntity(Nebula::Scene& scene, const Nebula::Geometry::Vec3& position, float yawDeg, float width);
    // Oyuncu topu: rijit cisim + küre çarpıştırıcı + hava direnci + Oyuncu kontrolü.
    Nebula::EntityId CreatePlayerEntity(Nebula::Scene& scene, const Nebula::Geometry::Vec3& position);
    // Toplanabilir: dönen halka (animasyon) + Toplanabilir bileşeni; fizik yok.
    Nebula::EntityId CreatePickupEntity(Nebula::Scene& scene, const Nebula::Geometry::Vec3& position);
}
