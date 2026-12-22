#pragma once

// Tuş düzeni paneli: sabit tuş düzeni (Engine/Control/KeyLayout) gruplu tablo olarak; tuş adları o anki klavye dilinde.
// F1 motorun her yerinde (oyuncu ve düzenleyici) açar / kapatır. Ayarlar menüsü de aynı tabloyu gösterir.

namespace NebulaApp
{
    // Geçerli ImGui penceresinin içine tablo (Ayarlar > Kontroller).
    void DrawKeyLayoutTable(float dpi);
    // Ekranın ortasında yüzen panel; Esc ya da F1 kapatır (open = false).
    void DrawKeyHelpWindow(bool& open, float dpi);
}
