#pragma once

// Harita görünümü (H): kamera aracın baskın çekicisinin (Dünya, Ay) merkezine geçer ve aracın tüm yörüngesini kadrajlar.
// Normal görünümde oyuncunun kendi yörüngesi çizilmez; haritada çizilir (SceneView ownVehicle = yok, includeOwn). Seçili
// hedefin ve "tümü" ayarında diğer nesnelerin yörüngeleri de görünür. Kapatınca kamera önceki uzaklık ve açısına döner.
// Fare: sol/sağ sürükleme döndürür, tekerlek yaklaştırır (aralık cismin yarıçapından gök cismi uzaklıklarına dek).

#include "OrbitCamera.h"
#include "../../Engine/Scene/Scene.h"
#include "../../Engine/Scripting/ScriptSystem.h"

namespace Nebula { class PilotAssist; }

namespace NebulaApp
{
    struct MapViewState
    {
        bool open = false;
        Nebula::EntityId body = Nebula::InvalidEntity;   // kameranın merkezlendiği cisim
        float minDistance = 1.0f;                         // m: tekerleğin alt sınırı (cismin yarıçapının 1,5 katı)
        // Açılmadan önceki kamera (kapatınca geri yüklenir)
        float savedDistance = 0.0f, savedYawDeg = 0.0f, savedPitchDeg = 0.0f;
    };

    // H tuşu: aç/kapat. Açılırken kadraj: uzaklık = 3 × max(yeröte yarıçapı, 2 × cisim yarıçapı); kaçış yörüngesinde
    // 3 × araç–cisim uzaklığı. Kokpitteyken açılmaz.
    void UpdateMapView(MapViewState& state, const Nebula::ScriptInputState& keys, const Nebula::Scene& scene,
        const Nebula::PilotAssist& pilot, OrbitCamera& camera, bool cockpit);
    // Tuşsuz aç/kapat (yakalama senaryosu, menü düğmesi).
    void ToggleMapView(MapViewState& state, const Nebula::Scene& scene, const Nebula::PilotAssist& pilot, OrbitCamera& camera, bool cockpit);
    // FollowCamera'dan sonra her kare: kamera hedefi cismin merkezi.
    void ApplyMapView(const MapViewState& state, const Nebula::Scene& scene, OrbitCamera& camera);
}
