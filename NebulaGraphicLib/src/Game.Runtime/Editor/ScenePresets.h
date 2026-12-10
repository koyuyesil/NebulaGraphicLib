#pragma once

// Düzenleyici için hazır sahneler.

#include "../../Engine/Scene/Scene.h"

#include <string>

namespace NebulaApp
{
    enum class ScenePreset { Empty, Default, TwoBodyOrbit, FigureEight, Count };

    const char* ScenePresetName(ScenePreset preset);
    // Hazır sahnede fizik başlangıçta çalışsın mı (yörünge sahneleri hareketi göstermek için çalışır).
    bool ScenePresetAutoPlay(ScenePreset preset);
    void BuildScenePreset(Nebula::Scene& scene, ScenePreset preset);

    // Bir mesh'li nesne oluşturur; withRigidBody ise rijit cisim ve iz bileşeni de eklenir.
    Nebula::EntityId CreateMeshEntity(Nebula::Scene& scene, const std::string& mesh, bool withRigidBody);
}
