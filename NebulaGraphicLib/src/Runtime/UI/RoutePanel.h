#pragma once

// Rota paneli (harita görünümünde, solda): hedefli geçişin durumu (Physics/RouteMonitor) ve kurtarma seçenekleri
// (Orbital/RescuePlanner). Seçim VehicleCommand::rescue isteği olarak döner; panel aracı doğrudan yönetmez.
// Bildirim: rota izlemenin son iletisi ekranın üstünde bir süre görünür.

#include "HudWidgets.h"
#include "imgui.h"

#include "../../Engine/Physics/RouteMonitor.h"

namespace NebulaApp
{
    struct RouteNoticeView { int serial = 0; float left = 0.0f; };

    void DrawRouteNotice(ImDrawList* list, ImVec2 size, const Nebula::RouteMonitor::Notice& notice, RouteNoticeView& view, float dt, float dpi);

    struct RoutePanelInput
    {
        const Nebula::RouteStatus* route = nullptr;
        const std::vector<Nebula::Orbital::RescueOption>* options = nullptr;
        double optionsTime = -1.0;        // s: seçeneklerin hesaplandığı an (< 0: hesaplanmadı)
        double time = 0.0;                // s: fizik saati
        double availableDv = 0.0;         // m/s
        double centerRadius = 6371000.0;  // m
        double jd = 0.0;                  // şimdiki an
    };
    // Dönen: 0 istek yok, 1 yakın geçişle dönüş, 2 doğrudan dönüş, 3 seçenekleri hesapla, 4 seçenek listesini kapat. enabled: istek verilebilir (benzetim duraklatılmamış).
    int DrawRoutePanel(ImDrawList* list, ImVec2 at, const RoutePanelInput& in, float dpi, bool enabled, HudInput& input);
}
