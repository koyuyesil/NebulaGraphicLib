#pragma once

// Lambert problemi: iki konum ve aradaki uçuş süresinden geçen iki cisim yörüngesinin uç hızları.
// Kaynak: H. D. Curtis, "Orbital Mechanics for Engineering Students" (3. bs.), §5.3, Algoritma 5.2 (evrensel
// değişkenler, Stumpff fonksiyonları). Tek tur (aktarım açısı < 360°) çözümü verir; çok turlu çözümler (Izzo 2015) yol
// haritası Aşama 7'de. z kökü, F(z) tek turda z'ye göre artan olduğundan ikiye bölmeyle kuşatılır, Newton ile inceltilir.
// Aktarım açısı 180°'ye çok yakınsa yörünge düzlemi belirsizdir: çözüm reddedilir.

namespace Nebula
{
    namespace Lambert
    {
        // r1, r2 (m), tof (s), mu (m³/s²). Yön: aktarım, (r1 × r2) · referenceNormal > 0 ise kısa yoldan (açı < 180°),
        // değilse uzun yoldan gider; böylece hareket referenceNormal etrafında saat yönünün tersinedir (ileri yön).
        // v1, v2: çıkış ve varış hızları. Çözüm yoksa false.
        bool Solve(double mu, const double r1[3], const double r2[3], double tof, const double referenceNormal[3], double v1[3], double v2[3]);
    }
}
