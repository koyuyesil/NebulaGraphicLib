#pragma once

// Gerçek ölçek görüş açısı: ekrandaki görüntü, gözün gördüğü açıyla aynı açıyı kaplar; Güneş ve Ay (≈ 0,53°) ekranda da
// gerçek boylarında görünür. Görüntü alanının ekrandaki fiziksel yüksekliği h ve gözün ekrana uzaklığı D ise dikey görüş
// açısı φ = 2·atan(h / 2D) (perspektif izdüşümün tanımı: Real-Time Rendering 4. bs. §4.7.2; "doğru görüş açısı"
// Fundamentals of Computer Graphics 4. bs. §7.5). Daha geniş açı, ekrandaki her şeyi aynı oranda küçültür.

namespace Nebula::RealScale
{
    // Pencerenin bulunduğu ekranın fiziksel yüksekliği (m) ve aynı koordinatlarda piksel yüksekliği. Bilinmiyorsa false.
    bool MonitorHeight(void* nativeWindow, double& heightM, double& heightPx);
    // φ (derece): viewportPx görüntü alanı yüksekliği, screenPx ekranın piksel yüksekliği, screenHeightM fiziksel yükseklik.
    double VerticalFovDeg(double viewportPx, double screenPx, double screenHeightM, double eyeDistanceM);
}
