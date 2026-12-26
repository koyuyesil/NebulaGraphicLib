#pragma once

// Kabindeki canlı ekranlar: sahnedeki ekran yüzeyinin yayılım haritası "display:<sayfa>" ise içerik benzetimden çizilir
// (UI/DisplayCanvas → doku → PBR yayılım). Ekran sahnenin parçasıdır: derinlik, yansıma, bloom ve pozlama ona da uygulanır.
// Sayfalar: radar (çevre), gemi (kalkan, gövde, enerji), silah (yuvalar), seyir (hız, yörünge, gaz), oyun (dinlenme köşesi:
// raketli top oyunu, Gameplay/PaddleGame; koltuktan oynanır, boşken kendi kendine oynar). Karede bir sayfa yenilenir, her sayfa ~10 Hz;
// oynanan oyun her karede.

#include "../../Engine/Combat/CombatSystem.h"
#include "../../Engine/Graphics/Renderer/Renderer.h"
#include "../Combat/EncounterDirector.h"
#include "DisplayCanvas.h"

#include <memory>
#include <string>

namespace Nebula::Pbr { class TextureLibrary; }

namespace NebulaApp
{
    struct CabinDisplayInput
    {
        const Nebula::Scene* scene = nullptr;
        const Nebula::CombatSystem* combat = nullptr;
        const EncounterDirector* encounter = nullptr;
        Nebula::EntityId player = Nebula::InvalidEntity, target = Nebula::InvalidEntity;
        double time = 0.0;
        bool flightAssist = false;
    };

    class CabinDisplays
    {
    public:
        static constexpr int Width = 512, Height = 320, PageCount = 5, GamePage = 4;
        static const char* PageName(int page);           // "radar", "gemi", "silah", "seyir", "oyun"
        // Sayfayı çizer (GPU'suz; test ve Update kullanır).
        static void Draw(DisplayCanvas& canvas, int page, const CabinDisplayInput& in);
        // Sıradaki sayfayı yeniler ve dokusunu kitaplığa koyar; kitaplık boşsa (yeni sahne, arka uç değişimi) bütün sayfaları. Araçta kabin yoksa bir şey yapmaz.
        void Update(Nebula::Renderer& renderer, Nebula::Pbr::TextureLibrary& textures, const CabinDisplayInput& in);
    private:
        std::unique_ptr<DisplayFont> m_font;
        std::unique_ptr<DisplayCanvas> m_canvas;
        int m_next = 0;
        double m_lastTime = -1.0, m_lastGame = -1.0;
    };
}
