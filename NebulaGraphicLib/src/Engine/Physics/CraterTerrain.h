#pragma once

// Krater arazisi: küre çarpıştırıcısının (gök cismi) yüzeyine oyulmuş basit, taze (çanak biçimli) kraterler ve isteğe
// bağlı gerçek topoğrafya (ReliefMap: ölçülmüş yükseklik haritası, ör. LRO LOLA).
// Yüzey, yarıçapı yöne bağlı bir küredir: q(u) = (R + h(u)) u, u birim yön. h = topoğrafya + kraterlerin toplamı.
// Topoğrafya bikübik (C¹) örneklenir; kraterler haritanın çözemediği (piksel ~2 km) küçük ölçekli ayrıntıdır.
//
// TEK KRATERİN PROFİLİ (x = s / Rc; s merkezden yüzey üzerindeki yay uzaklığı, Rc kenar sırtı yarıçapı)
//  - Oranlar: Pike 1977 ("Size-dependence in the shape of fresh impact craters on the Moon", Proc. Lunar Sci. Conf. 8),
//    D < 15 km basit kraterler: sırttan tabana derinlik d = 0,196 D, sırt yüksekliği hr = 0,036 D (D = 2 Rc).
//  - İç: parabolik çanak h = h0 + (hr − h0) x², h0 = hr − d (taban, çevre düzlemin altında).
//  - Dış: fırlatılmış örtü (ejecta) kalınlığı hr x⁻³ (McGetchin, Settle & Head 1973, EPSL 20, 226); x = 3'te sıfıra
//    C¹ sürekli bağlanır: hr (27/24)(x⁻³ − 1/27 + (x − 3)/27).
//  - Sırt: iç ve dış eğrilerin kübik yumuşak minimumu (Quílez, "smooth minimum"), genişlik 0,04 Rc. Sırt keskin değil
//    yuvarlaktır (doğada da aşınmayla yuvarlanır); yüzey C² olduğu için en yakın nokta ve eğrilik iyi tanımlıdır.
//
// UZAKLIK: p noktasının yüzeye işaretli uzaklığı, en yakın yüzey noktası q üzerinden D = (p − q)·N (N dış normal).
// En yakın nokta Newton yöntemiyle bulunur (Nocedal & Wright, "Numerical Optimization", 2. bs., §3.3 ve §10.3): teğet
// açılarında min |q(u) − p|²; eğim Jᵀr analitik, Hessiyen eğimin merkezi farkı; başlangıç radyal izdüşüm, geri izlemeli adım. Yüzey kürenin R + hmax yarıçaplı sınır küresinin
// içindedir: uzaktaki noktalar için |p| − (R + hmax) alt sınırı kullanılır (çarpışma anı ve ışın için güvenli).
// TESVİYE: bölge içinde h = hp (sabit), geçişte h ← h + w (hp − h), w = 1 − (3t² − 2t³), t = (s − r) / b; ağırlık C¹
// olduğundan yüzey C¹ kalır (eğim: (1 − w) ∇h + (hp − h) w′ ŝ). hp mevcut aralıkta seçilirse hmin/hmax sınırları korunur.
// IŞIN: küre izleme (sphere tracing; Hart 1996, "Sphere tracing", The Visual Computer 12, 527): uzaklık alanı
// 1-Lipschitz olduğundan t += D(o + t d) adımı yüzeyi atlamaz.

#include "../Scene/Scene.h"
#include "ReliefMap.h"

#include <memory>
#include <vector>

namespace Nebula
{
    namespace CraterTerrain
    {
        // Pike 1977 oranları (Rc birimiyle) ve etki uzaklığı.
        constexpr double RimHeight = 0.072;              // hr / Rc  (0,036 D)
        constexpr double RimToFloor = 0.392;             // d / Rc   (0,196 D)
        constexpr double FloorHeight = RimHeight - RimToFloor; // h0 / Rc
        constexpr double Reach = 3.0;                    // x > 3: etkisiz
        constexpr double RimRounding = 0.04;             // yumuşak minimum genişliği (Rc birimi)

        // Tek kraterin boyutsuz profili f(x) = h / Rc ve türevi df/dx.
        double Profile(double x, double* slope = nullptr);

        struct Shape
        {
            const std::vector<CraterFeature>* craters = nullptr;
            const std::vector<TerrainPad>* pads = nullptr;   // tesviye bölgeleri (Height'in son adımı)
            double radius = 0.0;       // küre yarıçapı R (m)
            double maxHeight = 0.0;    // hmax ≥ 0 (m)
            double minHeight = 0.0;    // hmin ≤ 0 (m)
            double maxReach = 0.0;     // en büyük etki yarıçapı 3 Rc (m)
            std::shared_ptr<const ReliefMap> relief;   // gerçek topoğrafya (yoksa yalnız kraterler)
            std::shared_ptr<const ReliefPatch> patch;  // bölgesel ince topoğrafya (relief varken)
            double frame[9] = { 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0 }; // yerel → gövde (satır düzeni)
            // Cismin sahnedeki dönüşü (dünya → yerel, satır düzeni). Bütün sorgular (Height ve onu kullanan uzaklık, ışın)
            // dünya eksenindeki yönü önce yerel eksene çevirir: dönen gezegen (dönmeyen çerçevede Dünya) de çalışır.
            double orientation[9] = { 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0 };
            bool oriented = false;
            bool Valid() const { return ((craters && !craters->empty()) || relief) && radius > 0.0; }
        };
        // Sınırlar kraterlerden hesaplanır (hmax: sırtların toplamı üst sınırı değil, tek tek en büyüğü × örtüşme payı).
        Shape MakeShape(const std::vector<CraterFeature>& craters, double radius);
        // Çarpıştırıcıdan: kraterler + (varsa) topoğrafya haritası. Harita yüklenemezse yalnız kraterler (error yazılır).
        // Dönen şekil collider.craters'a işaret eder: çarpıştırıcı yaşadıkça geçerlidir.
        Shape MakeShape(const ColliderComponent& collider, double radius, std::string* error = nullptr);
        // Cismin dönme matrisi (gövde → dünya, satır düzeni; RotationMatrix). Birim matrisse dönüş kapatılır.
        void SetOrientation(Shape& shape, const double bodyToWorld[9]);

        // u birim yönündeki yükseklik h (m). grad: yüzey üzerinde birim yay uzunluğu başına eğim (u'ya dik vektör).
        double Height(const Shape& shape, const double u[3], double grad[3] = nullptr);
        // u yönündeki yüzey noktasının dış birim normali (grad verilirse tekrar hesaplanmaz).
        void SurfaceNormal(const Shape& shape, const double u[3], double h, const double grad[3], double n[3]);

        // p (küre merkezine göre) noktasının işaretli uzaklığı (m; içeride negatif) ve uzaklık alanının eğimi n
        // (= en yakın noktadaki dış normal). q verilirse en yakın yüzey noktası yazılır. Sınır küresinden farFrom metreden
        // uzaktaysa alt sınır |p| − (R + hmax) döner (exact = false).
        double SignedDistance(const Shape& shape, const double p[3], double n[3], double q[3] = nullptr, double farFrom = -1.0,
            bool* exact = nullptr);

        // Işın: origin (küre merkezine göre) + t dir, dir birim. İlk kesişim 0 ≤ t ≤ maxDistance. Başlangıç yüzeyin
        // içindeyse false.
        bool Raycast(const Shape& shape, const double origin[3], const double dir[3], double maxDistance, double& t);
    }
}
