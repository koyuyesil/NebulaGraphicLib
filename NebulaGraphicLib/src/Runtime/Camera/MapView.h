#pragma once

// Harita görünümü (F3): kamera odaktaki nesnenin ana cisminin (Dünya, Ay, Güneş) merkezine geçer ve yörüngesini kadrajlar.
// Odak (KSP harita görünümündeki gibi): Tab ile seçilen hedef (yörüngesi varsa), yoksa oyuncunun aracı. Haritadayken Tab
// odağı değiştirir; kamera yeni yörüngeyi kadrajlar (düzleme 30° eğik bakış: yörünge çizgiye dönmez).
// Normal görünümde oyuncunun kendi yörüngesi çizilmez; haritada çizilir (SceneView ownVehicle = yok, includeOwn). Seçili
// hedefin ve "tümü" ayarında diğer nesnelerin yörüngeleri de görünür. Kapatınca kamera önceki uzaklık ve açısına döner.
// Odak ayrıca doğrudan seçilir (PageUp / PageDown, odak çubuğu ya da cisme tıklama; UI/MapOverlay): sahnedeki herhangi bir gök cismi, araç
// ya da hedef. Seçilen odakta bakış yönü korunur, uzaklık cismin boyuna göre kurulur; "Yörünge" seçeneği baştaki kadraja döner.
// Fare: sol/sağ sürükleme döndürür, tekerlek yaklaştırır (aralık cismin yarıçapından gök cismi uzaklıklarına dek).

#include "OrbitCamera.h"
#include "../../Engine/Scene/Scene.h"
#include "../../Engine/Scripting/ScriptSystem.h"

#include <vector>

namespace Nebula { class PilotAssist; struct TrajectoryForecast; }

namespace NebulaApp
{
    struct MapViewState
    {
        bool open = false;
        Nebula::EntityId body = Nebula::InvalidEntity;   // kameranın merkezlendiği cisim
        Nebula::EntityId focus = Nebula::InvalidEntity;  // yörüngesi kadrajlanan nesne (hedef ya da araç)
        bool manual = false;                              // odak oyuncunun seçtiği cisim (body)
        double routeExtent = 0.0;                         // m: çizilen rotayı saran kürenin yarıçapı (0: rota yok; yörünge kadrajı rotaya göre kurulur)
        Nebula::Math::DVec3 routeCenter;                   // o kürenin merkezi, ana cisme göre (sahne eksenleri)
        bool routeFrame = false;                          // kamera rotanın ortasına bakıyor
        double flybyDistance = 0.0;                       // m: rotanın yanından geçtiği cismin (flybyBody) merkezine en yakın uzaklığı
        Nebula::EntityId routeBody = Nebula::InvalidEntity;   // rotanın eksen merkezi (sahnenin merkez cismi; araç Ay'ın etki küresinde de olsa Dünya)
        Nebula::EntityId flybyBody = Nebula::InvalidEntity;
        float minDistance = 1.0f;                         // m: tekerleğin alt sınırı (cismin yarıçapının 1,5 katı)
        // Açılmadan önceki kamera (kapatınca geri yüklenir)
        float savedDistance = 0.0f, savedYawDeg = 0.0f, savedPitchDeg = 0.0f;
    };

    // Harita tuşu: aç/kapat. Açılırken kadraj: uzaklık = 3 × max(yeröte yarıçapı, 2 × cisim yarıçapı); kaçış yörüngesinde
    // 3 × araç–cisim uzaklığı. Kokpitteyken açılmaz.
    // simulationTime: benzetim zamanı (hedefin yörüngesi o andaki durumdan; Orbital/OrbitSelection).
    void UpdateMapView(MapViewState& state, const Nebula::ScriptInputState& keys, const Nebula::Scene& scene,
        const Nebula::PilotAssist& pilot, OrbitCamera& camera, bool cockpit, double simulationTime);
    // Tuşsuz aç/kapat (yakalama senaryosu, menü düğmesi).
    void ToggleMapView(MapViewState& state, const Nebula::Scene& scene, const Nebula::PilotAssist& pilot, OrbitCamera& camera, bool cockpit,
        double simulationTime);
    // Haritadaki rota değişince (Physics/TrajectoryForecast): kadraj ve odak uzaklıkları buna göre kurulur.
    void SetMapRoute(MapViewState& state, const Nebula::TrajectoryForecast& forecast, const Nebula::Scene& scene, double simulationTime);
    // Odak seçenekleri: InvalidEntity (yörünge), sonra gök cisimleri (sahne sırası), araç ve hedef.
    std::vector<Nebula::EntityId> MapFocusOptions(const Nebula::Scene& scene, const Nebula::PilotAssist& pilot);
    // Harita açıkken odağı seçer; id InvalidEntity ise yörünge kadrajı.
    void SelectMapFocus(MapViewState& state, Nebula::EntityId id, const Nebula::Scene& scene, const Nebula::PilotAssist& pilot, OrbitCamera& camera,
        double simulationTime);
    // FollowCamera'dan sonra her kare: kamera hedefi cismin merkezi.
    void ApplyMapView(const MapViewState& state, const Nebula::Scene& scene, OrbitCamera& camera);
}
