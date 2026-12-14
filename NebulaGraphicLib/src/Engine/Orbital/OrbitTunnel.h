#pragma once

// Yörünge tüneli: bir Kepler elipsinin (ör. hedefin yörüngesi, bir tur) çevresinde kare kesitli tünel. Eylemsiz uzayda,
// merkez cisme göre sabittir (yörünge bir kez dondurulur). Motor modülü: pilot yardımcısı (sapma ve puan), sahne çizimi
// ve testler kullanır.
//
//  - Elips: perifokal taban P (yerberi yönü), Q = W × P, W = ĥ; r(E) = a (cos E − e) P + b sin E Q (Curtis §3.4).
//  - Çerçeve: düzlemsel eğride dönmesi en az çerçeve, düzlem normali W ile düzlem içi normal n = t × W'dir (Bishop 1975:
//    düzlemsel eğrinin binormali sabittir, dönmesi en az). u ekseni n (dışa), v ekseni W (yörünge normali).
//  - Sapma (Project): q noktasına elips üzerindeki en yakın nokta, f(E) = (r(E) − q)·r′(E) = 0 denkleminin Newton
//    çözümü (başlangıç: q'nun düzlemdeki kutup açısına karşılık gelen E). Kalan vektör t'ye diktir: u = (q − r)·n,
//    v = q·W, uzaklık √(u² + v²) kesindir.
//  - Çizim (Geometry): dört köşe boyunca hafif ışın çizgileri ve kesitlerde köşe L işaretleri. Örnekleme kameraya
//    uzaklığa uyarlanır: yay adımı Δs = √(8 ε d ρ) (kiriş sehimi Δs²/(8ρ) ≤ ε d, ρ eğrilik yarıçapı; ekran
//    uzayı geometrik hata; Akenine-Möller ve ark., "Real-Time Rendering", 4. bs., §19.9). Kesit aralığı uzaklığa göre
//    2'nin kuvvetleri basamaklarında seçilir ve yörüngeye bağlı E katlarına oturur (kamera kıpırdayınca kaymaz).

#include <vector>

namespace Nebula::OrbitTunnel
{
    struct Settings
    {
        double halfWidth = 30.0;            // m (kare kesitin yarı kenarı)
        double screenTolerance = 4e-4;      // rad: çizgi sehiminin uzaklığa oranı (≈ 0,5 piksel)
        double sectionAngle = 0.12;         // rad: kesitler arası, kameradan görünen açı (≈ uzaklığın 0,12'si)
        double minSection = 40.0;           // m: en sık kesit aralığı
        double arm = 0.3;                   // L kolu / kesit kenarı
    };

    struct Tunnel
    {
        bool valid = false;
        double mu = 0.0, epoch = 0.0, period = 0.0;
        double a = 0.0, b = 0.0, e = 0.0;
        double P[3] = { 1, 0, 0 }, Q[3] = { 0, 1, 0 }, W[3] = { 0, 0, 1 };
        double halfWidth = 30.0;
    };

    // Merkeze göre eylemsiz konum ve hızdan (yalnız elips). epoch: fizik saati (s).
    bool Build(double mu, const double r[3], const double v[3], double epoch, double halfWidth, Tunnel& out);

    // E eksantrik anomalisindeki nokta, birim teğet (hareket yönü) ve dışa düzlem içi normal.
    void Frame(const Tunnel& t, double E, double position[3], double tangent[3], double outward[3]);

    struct Offset
    {
        bool valid = false;
        double E = 0.0;        // en yakın noktanın eksantrik anomalisi
        double u = 0.0;        // m: düzlem içinde dışa (+: yukarı/dış)
        double v = 0.0;        // m: yörünge normali yönünde
        double distance = 0.0; // m
    };
    Offset Project(const Tunnel& t, const double q[3]);
    inline bool Inside(const Offset& o, double halfWidth)
    {
        return o.valid && (o.u < 0 ? -o.u : o.u) <= halfWidth && (o.v < 0 ? -o.v : o.v) <= halfWidth;
    }

    // Çizim geometrisi (merkeze göre eylemsiz, doğru parçası çiftleri). camera: kameranın merkeze göre eylemsiz konumu.
    void Geometry(const Tunnel& t, const Settings& s, const double camera[3], std::vector<double>& beams, std::vector<double>& marks);

    // Kameraya uyarlanmış yörünge çizgisi (tünelin ekseni; ya da herhangi bir elips), E0'dan başlayıp bir tur.
    void AdaptivePolyline(const Tunnel& t, double startE, const double camera[3], double tolerance, std::vector<double>& points);
}
