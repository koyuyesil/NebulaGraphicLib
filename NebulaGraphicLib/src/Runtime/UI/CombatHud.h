#pragma once

// Savaş göstergeleri (Engine/Combat): kalkan, dayanım, enerji ve hız çubukları; tıklanabilir silah ve yetenek yuvaları; radar;
// tehdit uyarıları; hedef paneli; komuta gemisi çubuğu; imha bildirimi, seri, puan sayacı; görev hedefi, istasyon hizmeti ve telsiz
// (Runtime/Combat/EncounterDirector); ekran parlaması ve hasar kızarması (Runtime/Combat/CombatFeedback).
// Karıştırma etkisinde göstergeler bozulur, EMP etkisinde kararır (kurgu oyun kuralı).
// Hepsi ARAYÜZDÜR: enkaz parçaları piksel altında kalır; göstergeler oyuncuya yardım içindir.
// Yuvalar fareyle de seçilir: istek CombatHudState::ui komutuna yazılır (SceneRuntime::uiCommand üzerinden ControlChannel'a).

#include "imgui.h"

#include "../../Engine/Combat/CombatSystem.h"
#include "../../Engine/Control/VehicleControl.h"
#include "../Combat/CombatFeedback.h"
#include "../Combat/EncounterDirector.h"
#include "../Rendering/ViewerRendering.h"

namespace NebulaApp
{
    struct CombatHudState
    {
        float shownScore = 0.0f, scorePulse = 0.0f;
        int lastScore = 0;
        bool hovering = false;            // fare bir yuvanın üstünde: kamera sürüklemesi başlamasın
        bool hangarRequested = false;     // hangar düğmesine basıldı
        Nebula::VehicleCommand ui;        // tıklama istekleri (okuyan sıfırlar)
        void Reset() { *this = CombatHudState{}; }
    };

    struct CombatHudInput
    {
        const Nebula::Scene* scene = nullptr;
        const FrameContext* frame = nullptr;
        const Nebula::CombatSystem* combat = nullptr;
        const EncounterDirector* encounter = nullptr;
        const CombatFeedback* feedback = nullptr;
        Nebula::EntityId player = Nebula::InvalidEntity, target = Nebula::InvalidEntity;
        double time = 0.0;
        float dt = 0.0f, dpi = 1.0f;
        bool flightAssist = false, interactive = true;
        // Araç içi görünüm: konsol, radar ve hedef paneli sahnedeki ekranlardadır (UI/CabinDisplays), burada çizilmez. away: pilot
        // kaptan koltuğunda değil; nişan ve hedef işaretleri de kapanır, kabin ipucu kalır.
        bool inside = false, away = false;
        std::string cabinHint;            // ör. "K: otur"
    };

    // Kabin görünümünün HUD alanları (inside, away, cabinHint) araçtan doldurulur.
    void SetCabinHud(CombatHudInput& input, bool cockpitView);
    void DrawCombatHud(ImDrawList* list, ImVec2 origin, ImVec2 size, const CombatHudInput& input, CombatHudState& state);

    // Hangar: silah kilitleri, yükseltmeler, başarımlar (PilotProfile). Bir şey satın alındıysa true; open kapatılabilir.
    bool DrawHangar(PilotProfile& profile, bool& open, ImVec2 display, float dpi, Nebula::IGameAudio* audio);
}
