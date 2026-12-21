#pragma once

// Pilot yardımcısı HUD'u (oyuncu ve düzenleyicide Oynat): göstergeler ekranın sol ve sağ kenarına dizilir (HudDock;
// yerleşim aracın bileşeninden): ufuk (seyir küresi, bantlar, dönme hızı), yörünge ve hedef özeti, hedefe göre konum,
// yörünge eşleştirme, kenetlenme. Sahnede
// hedef çerçevesi, planlı rota çizgisi (iki cisim yayılımı, aracın yolu) ve varış noktası; aracın etrafında ileri (○),
// geri (⊗), hedef ve manevra yön işaretleri (yönler kameraya göre izdüşürülür, seyir küresi işaretleri gibi).

#include "../../Engine/Scene/Scene.h"
#include "../../Engine/Vehicle/PilotAssist.h"
#include "../Rendering/ViewerRendering.h"

#include "imgui.h"

namespace NebulaApp
{
    // Kokpit ekran birimleri (Orion DU1–DU3; NASA "Crew Systems": üç ekran, çerçeve tuşları, her ekran iki pencereye
    // bölünebilir). Kokpitte (V) göstergeler kenar sütunları yerine ekranın altındaki üç ekran biriminde çizilir:
    // DU1 komutan (PFD), DU2 ortak (sayfalı: yörünge, uçuş, eşleştirme, kenetlenme, görev), DU3 pilot (sistemler: yakıt,
    // RCS, Güneş/ısıl). Sayfa çerçevenin üst kenarındaki tuşlarla (fare) seçilir; durum oyuncuda tutulur.
    struct CockpitDisplays
    {
        bool active = false;           // kokpit görünümü açık ve araçta kokpit var
        int du2Page = 0, du3Page = 0;
        // Çıktı: DU2 "GÖREV" sayfasında görev yayının çizileceği ekran alanı (x, y, genişlik, yükseklik); yoksa genişlik 0.
        float timelineRect[4] = { 0, 0, 0, 0 };
    };
    enum Du2Page { Du2Orbit = 0, Du2Flight, Du2Match, Du2Docking, Du2Mission, Du2PageCount };
    enum Du3Page { Du3Propellant = 0, Du3Rcs, Du3Sun, Du3PageCount };

    void DrawPilotHud(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        const Nebula::PilotAssist& pilot, double physicsTime, float dpiScale, float leftTop = 0.0f,   // leftTop: sol sütunun başladığı y
        CockpitDisplays* cockpit = nullptr);
}
