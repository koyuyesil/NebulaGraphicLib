#pragma once

// Düzenleyici için hazır sahneler.

#include "../Engine/Scene/Scene.h"

#include <string>

namespace NebulaApp
{
    enum class ScenePreset { Empty, Default, TwoBodyOrbit, FigureEight, BouncingBalls, NewtonsCradle, GameBallRain, GameCollect, ScriptDemo, MoonLanding,
        MoonAscentToOrion, OrionRendezvous, OrionToMoon, IssToMoon, MoonToIss, SolarSystem, ArtemisTli, ArtemisFlyby, ArtemisLaunch, ArtemisOrbit, ArtemisReturn, IssDefense, Count };

    const char* ScenePresetName(ScenePreset preset);
    // Hazır sahnede fizik başlangıçta çalışsın mı (yörünge sahneleri hareketi göstermek için çalışır).
    bool ScenePresetAutoPlay(ScenePreset preset);
    void BuildScenePreset(Nebula::Scene& scene, ScenePreset preset);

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
