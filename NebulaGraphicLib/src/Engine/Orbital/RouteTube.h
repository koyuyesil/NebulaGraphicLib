#pragma once
#include "../Math/Vector.h"

#include <cstddef>
#include <vector>

// Rota tüneli: bir yol (çoklu çizgi) boyunca kare kesitli tolerans tüneli. Motor modülüdür; HUD, sahne çizimi, betikler ve
// testler ortak kullanır.
//
// ÇERÇEVE: dönmesi en az çerçeve (rotation minimizing frame, Bishop 1975, "There is more than one way to frame a curve",
// Amer. Math. Monthly 82(3)). Frenet çerçevesinden farkı: eğriliğin sıfır olduğu düz kesimlerde tanımsız kalmaz ve eğri
// boyunca kendi ekseni etrafında gereksiz dönmez; tünel kesiti bükülmez. Ayrık hesap: çift yansıma yöntemi (Wang, Jüttler,
// Zheng & Liu 2008, "Computation of Rotation Minimizing Frames", ACM TOG 27(1), Algoritma 1). Her adım iki yansımadır;
// yerel hata O(h⁵), toplam O(h⁴) (aynı kaynak, §4).
//
// SAPMA: noktanın yola en yakın noktası (doğru parçalarına izdüşüm; Ericson, "Real-Time Collision Detection" §5.1.2) ve o
// noktadaki çerçevede kesit içi uzaklıklar (u: normal, v: binormal). Kare kesitte içeride olmak |u| ≤ w ve |v| ≤ w'dir.
namespace Nebula::RouteTube
{
    using Math::DVec3;

    struct Frame
    {
        DVec3 position;
        DVec3 tangent;      // birim
        DVec3 normal;       // birim, tangent'a dik (kesitin u ekseni)
        DVec3 binormal;     // tangent × normal (kesitin v ekseni)
        double arcLength = 0.0;   // yolun başından (m)
    };

    // Yol boyunca çerçeveler. initialNormal ilk teğete dik değilse dik bileşeni alınır; ona paralelse bir eksen seçilir.
    // Arka arkaya çakışan noktalar atlanır. İkiden az farklı nokta varsa boş döner.
    std::vector<Frame> Frames(const std::vector<DVec3>& points, const DVec3& initialNormal);

    struct Offset
    {
        bool valid = false;
        size_t segment = 0;       // en yakın doğru parçası: frames[segment] → frames[segment + 1]
        double along = 0.0;       // yol boyunca uzaklık (m)
        double u = 0.0, v = 0.0;  // kesitte normal ve binormal yönündeki sapma (m)
        double distance = 0.0;    // yola uzaklık √(u² + v²) (m)
        bool beyondEnd = false;   // en yakın nokta yolun ucunda (nokta yolun önünde ya da gerisinde)
    };

    // Noktanın yola göre sapması. Kesit çerçevesi en yakın parçanın iki ucundaki çerçevelerin arasında doğrusal
    // karıştırılıp yeniden diklenir (çerçeveler adım başına az döndüğünden ikinci dereceden doğru).
    Offset Project(const std::vector<Frame>& frames, const DVec3& point);

    inline bool Inside(const Offset& o, double halfWidth)
    {
        return o.valid && !o.beyondEnd && (o.u < 0 ? -o.u : o.u) <= halfWidth && (o.v < 0 ? -o.v : o.v) <= halfWidth;
    }

    // Tünelin tel kafesi: her `spacing` metrede bir kesit; kesitin dört köşesinde iki kollu L işareti (kol boyu
    // arm × 2w). Çıktı doğru parçası çiftleridir (a, b, a, b, …). İlk ve son kesit her zaman çizilir.
    void CornerMarks(const std::vector<Frame>& frames, double halfWidth, double spacing, double arm, std::vector<DVec3>& segments);

    // Tünel genişliği: problemin ölçeğinin (ör. başlangıç–varış doğru uzaklığı) belli bir oranı, alt ve üst sınırla
    // (gösterim ve tolerans ayarı; fiziksel değildir).
    struct Settings
    {
        double relativeHalfWidth = 0.002;   // ölçek uzunluğunun oranı
        double minHalfWidth = 25.0;         // m
        double maxHalfWidth = 5000.0;       // m
        double sections = 48.0;             // yol boyunca kesit sayısı
        double arm = 0.35;                  // L kolu / kesit kenarı
        double HalfWidth(double scaleLength) const
        {
            const double w = relativeHalfWidth * scaleLength;
            return w < minHalfWidth ? minHalfWidth : (w > maxHalfWidth ? maxHalfWidth : w);
        }
    };
}
