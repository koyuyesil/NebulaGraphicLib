#pragma once

// Nesne tarayıcı: nesne varlıkları kütüphanesi (kategoriler, arama, fizik özellikleri önizlemesi).
// Çift tık / "Sahneye ekle": varlık kamera hedefine eklenir ve fiziksel malzemesinin özellikleri (kütle, μ, e) uygulanır.
// "Seçili nesneyi kaydet": sahnedeki nesneden yeni varlık (Assets/Objects/<kimlik>.nobject).
// İçe aktarılan modeller "Modeller" kategorisinde listelenir (kaydedilene kadar yalnız bellekte).

#include "EditorPanels.h"

#include <string>

namespace NebulaApp
{
    class ObjectBrowserPanel
    {
    public:
        void Draw(bool* open, EditorContext& context, const std::string& assetDirectory);

    private:
        std::string m_category;
        std::string m_selected;
        char m_filter[96] = {};
        char m_saveName[128] = {};
        char m_saveCategory[64] = "Benim nesnelerim";
        std::string m_status;
    };
}
