#pragma once

// Savaş göstergeleri (Engine/Combat): oyuncu aracının silah paneli (seçili silah, atım, hazır olma, lazer ısısı, nişan yardımı),
// dayanım çubukları (araç ve korunan cisim), dalga ve puan (Runtime/Combat/EncounterDirector), sahnede hedef ayraçları, nişan
// halkası (seçili silahın vuruş yönü; taret konisi içindeyse kilitli), lazer ışınının arayüz çizgisi ve izlenen enkaz noktaları.
// Hepsi ARAYÜZDÜR: boşlukta lazer ışını görünmez, enkaz parçaları piksel altında kalır; göstergeler oyuncuya yardım içindir.

#include "imgui.h"

#include "../../Engine/Combat/CombatSystem.h"
#include "../Combat/EncounterDirector.h"
#include "../Rendering/ViewerRendering.h"

namespace NebulaApp
{
    void DrawCombatHud(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        const Nebula::CombatSystem& combat, const EncounterDirector& encounter, Nebula::EntityId player, Nebula::EntityId target,
        double time, float dpiScale);
}
