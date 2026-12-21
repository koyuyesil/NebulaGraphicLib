#pragma once

// Gösterge yerleşimi: ekranın sol ve sağ kenarına yanaşan iki sütun. Her gösterge bağımsız bir çizim işlevidir ve
// sütundan bir yükseklik ister; sütun göstergeleri yukarıdan aşağı dizer, sığmayanı atlar. Hangi göstergenin hangi kenarda
// duracağı araç bileşenindeki listeden okunur (VehicleComponent::hudLeft/hudRight); başka araçlar (drone, uçak, gezgin)
// aynı sütunlara kendi göstergelerini koyar.

#include "imgui.h"

#include <algorithm>
#include <string>
#include <vector>

namespace NebulaApp
{
    enum class HudSide { Left, Right };

    class HudDock
    {
    public:
        // leftTop/rightTop: sütunların başladığı ekran y'si (üstteki başka paneller altında kalmasın).
        HudDock(ImVec2 origin, ImVec2 size, float dpi, float leftTop, float rightTop)
            : m_origin(origin), m_size(size), m_dpi(dpi)
        {
            m_margin = 12.0f * dpi;
            m_gap = 8.0f * dpi;
            const float w = std::clamp(0.24f * size.x, 300.0f * dpi, 400.0f * dpi);
            m_y[0] = std::max(leftTop, origin.y + m_margin);
            m_y[1] = std::max(rightTop, origin.y + m_margin);
            m_x[0] = origin.x + m_margin; m_x[1] = origin.x + size.x - m_margin - w;
            m_w[0] = m_w[1] = w;
            m_bottom[0] = m_bottom[1] = origin.y + size.y - m_margin;
        }

        // Sütunu verilen alana taşı (kokpit ekran birimi penceresi gibi): sol üst köşe, genişlik, alt sınır.
        void SetArea(HudSide side, float x, float y, float width, float bottom)
        {
            const int i = Index(side);
            m_x[i] = x; m_y[i] = y; m_w[i] = width; m_bottom[i] = bottom;
        }

        float Width(HudSide side = HudSide::Left) const { return m_w[Index(side)]; }
        float Dpi() const { return m_dpi; }
        // Sütunda kalan yükseklik.
        float Remaining(HudSide side) const { return m_bottom[Index(side)] - m_y[Index(side)]; }

        // Sütunda yer ayır: sığarsa sol üst köşe ve genişlik döner, sütun ilerler.
        bool Take(HudSide side, float height, ImVec2& topLeft, float& width)
        {
            const int i = Index(side);
            if (height <= 0.0f || height > Remaining(side)) return false;
            width = m_w[i];
            topLeft = ImVec2(m_x[i], m_y[i]);
            m_y[i] += height + m_gap;
            return true;
        }

    private:
        static int Index(HudSide s) { return s == HudSide::Left ? 0 : 1; }
        ImVec2 m_origin, m_size;
        float m_dpi = 1.0f, m_margin = 12.0f, m_gap = 8.0f;
        float m_y[2] = { 0.0f, 0.0f }, m_x[2] = { 0.0f, 0.0f }, m_w[2] = { 300.0f, 300.0f }, m_bottom[2] = { 0.0f, 0.0f };
    };
}
