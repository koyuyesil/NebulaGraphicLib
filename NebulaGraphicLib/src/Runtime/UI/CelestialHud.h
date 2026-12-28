#pragma once

// HUD işaretleri ve gök haritası (oyuncu programı ve düzenleyicide Oynat).
//
// İŞARETLER: MarkerComponent'li her nesnenin ekrandaki yerine ters üçgen (▼), etiket ve araca (yoksa kameraya) göre
// uzunluk çizilir. Sözcükler: "irtifa" yalnız aracın etki küresinde bulunduğu cismin yüzeyinden yüksekliktir; başka her şey için
// "uzaklık" (gök cisminde merkezine) yazılır.
// Gök cisimleri sahnede gerçek boyut ve uzaklıktadır (tek ortak ölçek): Jüpiter Ay'dan ~40″, piksel altında kalır; işaret
// nerede olduğunu gösterir. Yön, kameraya göre doğrudan (pos − göz) vektöründen izdüşürülür (uzak cisimde float taşmaz).
// Görüş dışındaki işaretler ekran kenarında yönünü gösteren okla çizilir.
//
// GÖK HARİTASI (M): uzay aracının seyir ekranı gibi Güneş sisteminin yörünge düzlemine yukarıdan bakış. Konumlar
// sahnedeki gerçek konumlardır (Güneş merkezli, yörünge düzlemine izdüşürülmüş), ama gösterimde iki AYRI çarpan vardır:
//   uzaklık çarpanı  k_d  (piksel / metre)  →  +/− ile yakınlaş/uzaklaş
//   boyut çarpanı    k_s  (piksel / metre)  →  [ / ] ile büyüt/küçült
// Boyutlar uzaklığa göre k_s / k_d kat büyütülmüş olur (ekranda yazılır). Güneş disk boyutu ölçeksizdir (iç gezegenleri
// örtmemesi için) ve öyle etiketlenir. Aydınlık yarıküre Güneş'e bakar.

#include "../../Engine/Orbital/OrbitSelection.h"
#include "../../Engine/Scene/Scene.h"
#include "../../Engine/Scripting/ScriptSystem.h"
#include "../Rendering/ViewerRendering.h"

#include "imgui.h"

namespace NebulaApp
{
    struct SkyMapState
    {
        bool open = false;
        double distanceScale = 0.0;   // piksel / metre (0: ilk açılışta en dış yörüngenin yarısına sığdır)
        double sizeScale = 0.0;       // piksel / metre (0: ilk açılışta Jüpiter ~8 piksel)
    };

    // M: aç/kapat; açıkken +/− uzaklık, [ / ] boyut çarpanı (×1,25).
    void UpdateSkyMap(SkyMapState& state, const Nebula::ScriptInputState& input);

    // origin/size: sahne görüntüsünün ekrandaki dikdörtgeni. frame: o görüntünün kamera bilgisi (view, fovY, aspect, göz).
    // avoid: etiket ve kenar oklarının kaçınacağı alan (oyun HUD'u, DrawGameHud dönüşü); nullptr olabilir.
    // bottomLimit (> 0): ekranın bu y'den aşağısı başka göstergenin (görev yayı): etiketler ve kenar okları üstünde kalır.
    // Gösterim uzaklığı (Orbital/OrbitSelection): range > 0 ise `from` noktasından yüzeyi bu uzaklıktan ötede olan nesnelerin
    // işareti çizilmez (keep: seçili hedef, kameranın izlediği nesne her zaman görünür).
    struct MarkerRange
    {
        double range = 0.0;
        Nebula::Math::DVec3 from;
        Nebula::EntityId keep[2] = { Nebula::InvalidEntity, Nebula::InvalidEntity };
        Nebula::EntityId vehicle = Nebula::InvalidEntity;   // uzunlukların ölçüldüğü araç; yoksa kamera
        Nebula::EntityId altitudeBody = Nebula::InvalidEntity;   // aracın etki küresinde bulunduğu cisim: yalnız ona yakınken irtifa yazılır
        bool horizon = true;                        // ufuk eğrisi (kabinde kapalı: gerçek ufuk camdan görünür, çizgi panelin önüne düşerdi)
        bool combat = false;                        // savaş ekranı: ekran dışındaki dost dronlara ve gök cismine kenar oku yok
        float insetTop = 0.0f, insetBottom = 0.0f;  // px, işaretlere kapalı üst ve alt bant (savaş panelleri)
        Nebula::EntityId hide = Nebula::InvalidEntity;   // işareti çizilmeyen nesne (savaşta oyuncunun aracı)
    };
    void DrawSceneMarkers(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame, float dpiScale,
        const ImVec4* avoid = nullptr, float bottomLimit = -1.0f, const MarkerRange* range = nullptr);
    void DrawSkyMap(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, SkyMapState& state, float dpiScale);
    // Sahnede gök haritasına girecek cisim var mı (MarkerComponent.bodyRadius > 0)?
    bool HasCelestialMarkers(const Nebula::Scene& scene);
}
