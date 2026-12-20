#pragma once

// Ayrılma yazıları (HUD): bir araçtan kat ayrılınca parçanın üstünde "<ad> ayrıldı" yazısı. Parçadan çıkan ince kılavuz
// çizgisi (ok ucu parçada, dirsekten yatay alt çizgiye) ve ince yazı; harfler sırayla belirir (karışık karakterden
// çözülerek), yazı iki kez yanıp söner, bir süre durup söner. Parça hareket ettikçe yazı onu izler.
// Ayrılma, aracın bağlı kat zincirinden çıkan katlardan (VehicleState::firstAttached artışı) algılanır; ad
// VehicleDynamics::StageLabel'dan. Yeniden kullanılabilir: kat ayıran her araç.

#include "../../Engine/Scene/Scene.h"
#include "../Rendering/ViewerRendering.h"

#include "imgui.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace NebulaApp
{
    class SeparationCallouts
    {
    public:
        // Yeni bölüm: geçmiş temizlenir (ilk güncellemede var olan ayrılmalar yazılmaz).
        void Reset() { m_lastFirst.clear(); m_items.clear(); m_lastSim = -1.0; }
        // realDt: gerçek kare süresi (s); simTime: benzetim saati. Yazının yaşı ikisinin küçüğüyle ilerler: duraklatınca
        // durur, zaman hızlandırmada gerçek zamanla okunur kalır, yavaş karede (yakalama) benzetimle eş gider.
        void Update(const Nebula::Scene& scene, float realDt, double simTime);
        // font: ince yazı (yoksa varsayılan font). origin/size: sahne görüntüsünün ekrandaki dikdörtgeni.
        void Draw(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame, float dpiScale,
            ImFont* font) const;

        static constexpr float Duration = 4.5f;   // s: yazının ekranda kalma süresi (son 0,6 s söner)

    private:
        struct Item
        {
            std::string entity;   // parçanın varlık adı (konumu her karede bulunur)
            std::string text;
            float age = 0.0f;
            int slot = 0;         // aynı anda ayrılanlar (kaplamalar) üst üste binmesin: dirsek yüksekliği kademesi
        };
        std::unordered_map<Nebula::EntityId, int> m_lastFirst;
        std::vector<Item> m_items;
        double m_lastSim = -1.0;
    };
}
