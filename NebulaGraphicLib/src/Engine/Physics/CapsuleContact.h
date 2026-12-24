#pragma once

// Kapsül (küre süpürülmüş doğru parçası) çarpışması ve dönmeli rijit cisim darbesi.
//
//  - En yakın noktalar: iki doğru parçası arası (Ericson, "Real-Time Collision Detection", 2005, §5.1.9). İki kapsül
//    eksenleri arası uzaklık yarıçaplar toplamından küçükse temastadır; normal en yakın noktaları birleştirir.
//  - Darbe: anlık çarpışma, temas noktasında bağıl hız v_r = (v_b + ω_b × r_b) − (v_a + ω_a × r_a). Normal darbe
//    j = −(1 + e) v_r·n / (1/m_a + 1/m_b + n·[(I_a⁻¹ (r_a × n)) × r_a + (I_b⁻¹ (r_b × n)) × r_b]) (Mirtich 1996, "Impulse-based
//    Dynamic Simulation of Rigid Body Systems", doktora tezi, böl. 4; Baraff, SIGGRAPH 2001 ders notları "Rigid Body
//    Simulation", denk. 8-18). Teğet darbe Coulomb konisiyle sınırlanır: |j_t| ≤ μ j (aynı etkin kütle teğet yönde).
//  - Sızma giderme: konum, ters kütle oranında normal boyunca ayrılır (Baumgarte'siz doğrudan izdüşüm; Catto 2006).
// Gövdeler: kütle merkezi dünya konumu, hız, açısal hız (dünya ekseni) ve dünya eksenindeki ters eylemsizlik tensörü.

namespace Nebula
{
    namespace CapsuleContact
    {
        struct Capsule
        {
            double a[3] = {}, b[3] = {};   // eksen uçları (dünya)
            double radius = 0.0;
        };

        // En yakın noktalar; s, t ∈ [0, 1] parametreler. Dönüş: uzaklığın karesi.
        double ClosestSegments(const double p1[3], const double q1[3], const double p2[3], const double q2[3], double& s, double& t,
            double c1[3], double c2[3]);

        struct Contact
        {
            bool hit = false;
            double point[3] = { 0, 0, 0 };   // iki yüzeyin ortası
            double normal[3] = { 0, 1, 0 };  // a'dan b'ye birim
            double depth = 0.0;              // sızma (m, > 0)
        };
        Contact Test(const Capsule& a, const Capsule& b);

        struct Body
        {
            double x[3] = { 0, 0, 0 };        // kütle merkezi
            double v[3] = { 0, 0, 0 };
            double w[3] = { 0, 0, 0 };        // açısal hız (dünya)
            double invMass = 0.0;
            double invInertia[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };   // dünya ekseninde, satır düzeni
        };

        // Dünya ekseninde ters eylemsizlik: R diag(1/I) Rᵀ (R: gövde → dünya, satır düzeni; I asal eksenlerde).
        void WorldInverseInertia(const double R[9], const double inertia[3], double out[9]);
        // Gövde eksenindeki tam ters tensörden: R · I⁻¹ · Rᵀ.
        void WorldInverseInertiaTensor(const double R[9], const double inverseBody[9], double out[9]);

        // Normal + sürtünme darbesini uygular (yaklaşıyorsa). Dönüş: normal darbe büyüklüğü (N·s; ayrılıyorsa 0).
        double ResolveImpulse(Body& a, Body& b, const Contact& c, double restitution, double friction);

        // Sızmayı ters kütle oranında giderir (slop altında dokunmaz). Konum düzeltmeleri da, db (dünya).
        void SeparationShift(const Body& a, const Body& b, const Contact& c, double slop, double da[3], double db[3]);
    }
}
