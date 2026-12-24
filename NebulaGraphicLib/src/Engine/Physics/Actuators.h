#pragma once

// Eyleyiciler (motor çekirdeği): rijit cisme gövdede sabit bir noktadan kuvvet uygulayan her şey — RCS nozulu, ana motor,
// pervane (drone, uçak), su jeti. Araca özgü değildir; aracın dinamiği (VehicleDynamics) ve görsel itici seçimi (Thrusters)
// bunu kullanır, başka nesneler de doğrudan kullanabilir.
//
//  - Kuvvet ve tork (Goldstein, "Classical Mechanics" 3. bs., §1.2; Wie, "Space Vehicle Dynamics and Control" 2. bs., §7.2):
//    düzeyi uᵢ ∈ [0, 1] olan eyleyici, kütle merkezine göre rᵢ noktasında Fᵢ = uᵢ F_max,i d̂ᵢ kuvveti ve
//    τᵢ = rᵢ × Fᵢ + κᵢ Fᵢ torku verir. κᵢ (m) tepki torkunun itkiye oranıdır: pervanede k_Q / k_T, dönüş yönüyle işaretli
//    (Beard & McLain, "Small Unmanned Aircraft" §4.3; Mahony vd., IEEE RAM 2012); roket nozulunda 0.
//  - Yakıt: ṁ = Σ uᵢ F_max,i / (Isp,i g₀) (Sutton & Biblarz, "Rocket Propulsion Elements" 9. bs., §2.3); Isp 0 ise eyleyici
//    itici madde harcamaz (elektrikli pervane).
//  - Denetim dağıtımı (control allocation; Bodson, "Evaluation of Optimization Methods for Control Allocation", JGCD 25(4)
//    2002; Durham, JGCD 16(4) 1993): istenen 6 bileşenli komut v (öteleme ve dönme, her eksenin kapasitesine göre kesir,
//    [−1, 1]) için B̃ x ≈ v, x ≥ 0 en küçük kareler çözümü (Lawson & Hanson, "Solving Least Squares Problems" 1974,
//    böl. 23, NNLS). B̃'nin satırları eksen kapasitesine bölünür: saf eksen komutu ±1 tam o eksenin en büyük saf kuvvet ya da
//    torkunu verir. Bir düzey 1'i aşarsa düzeyler yönü koruyarak ölçeklenir (doğrudan dağıtımın doyma kuralı, Durham 1993).
//  - Kapasite: her eksen ve yön için yalnız o eksende etki veren, en büyük düzeyi 1 olan bileşimin büyüklüğü (Reach); ± yönlerin
//    küçüğü eksen kapasitesidir, denetleyiciler (SAS, buluşma) kazançlarını bundan alır. Komut ölçeği ± yönlerin büyüğüdür:
//    tek yönlü eksende (drone'un dik itkisi) +1 tam itkidir. Saf ulaşılamayan eksen (drone'da toplu itkisiz sapma) ön ölçekte
//    (ortalama itki × ortalama kol) kalır; böyle kümelerde dönme toplu itkiyle birlikte komut edilir.
//  - Yönlendirilebilir motor (itki yönlendirme, TVC; yalpa / gimbal): itki yönü d̂, iki dik eksen çevresinde (a, b) açılarıyla
//    döndürülür; kuvvet ve tork tam dönmeyle hesaplanır. Dağıtım küçük açıda doğrusallaştırılır: ∂τ/∂δⱼ = rⱼ × T (êⱼ × d̂).
//    Ağırlıklı en küçük normlu çözüm δ = W Bᵀ (B W Bᵀ)⁻¹ (τ_istenen − τ₀), W = diag(δ_max²); sınırı aşan açı sınıra sabitlenip
//    kalan açılarla yeniden çözülür (yeniden dağıtılmış sözde ters, Bodson 2002 §3; Durham 1993). τ₀ sıfır açıdaki torktur
//    (itki çizgisi kütle merkezinden geçmiyorsa denge açısı kendiliğinden bulunur).
#include <cstddef>
#include <vector>

namespace Nebula
{
    namespace Actuators
    {
        constexpr double G0 = 9.80665;

        struct Actuator
        {
            double position[3] = { 0, 0, 0 };    // gövdede, kütle merkezine göre (m)
            double direction[3] = { 0, 1, 0 };   // cisme uygulanan kuvvetin yönü (gövde, birim; nozulda egzozun tersi)
            double maxForce = 0.0;               // N: düzey 1'deki itki
            double isp = 0.0;                    // s; 0: itici madde harcamaz
            double reactionTorque = 0.0;         // m: tepki torku / itki, kuvvet yönü boyunca (pervane ±k_Q/k_T; nozul 0)
        };

        struct Wrench
        {
            double force[3] = { 0, 0, 0 };       // N, gövde
            double torque[3] = { 0, 0, 0 };      // N·m, gövde, kütle merkezine göre
        };

        // Birim düzeydeki etki: column[0..2] kuvvet, column[3..5] tork.
        void Effect(const Actuator& a, double column[6]);
        Wrench Evaluate(const std::vector<Actuator>& actuators, const std::vector<float>& levels);
        // Kütle akışı (kg/s).
        double MassFlow(const std::vector<Actuator>& actuators, const std::vector<float>& levels);

        // Negatif olmayan en küçük kareler: min ‖B x − w‖² + λ‖x‖², x ≥ 0. B satır öncelikli m × n (m satır).
        void SolveNonNegative(const std::vector<double>& B, size_t rows, const double* w, std::vector<double>& x);

        struct GimbalEngine
        {
            double position[3] = { 0, 0, 0 };    // yalpa noktası (gövde, kütle merkezine göre, m)
            double direction[3] = { 0, 1, 0 };   // sıfır açıda kuvvet yönü (birim)
            double axis[2][3] = { { 1, 0, 0 }, { 0, 0, 1 } };   // dönme eksenleri (birim, direction'a dik)
            double maxAngle[2] = { 0, 0 };       // rad
            double thrust = 0.0;                 // N: şu anki itki
        };
        // Açılar (a, b): önce axis[0] çevresinde a, sonra axis[1] çevresinde b (Rodrigues dönmesi).
        void GimbalDirection(const GimbalEngine& e, double a, double b, double out[3]);
        // angles: motor başına iki açı (rad). Tam (doğrusallaştırılmamış) kuvvet ve tork.
        Wrench EvaluateGimbals(const std::vector<GimbalEngine>& engines, const std::vector<double>& angles);
        // İstenen tork (N·m, kütle merkezine göre) için açılar; sınırlar içinde.
        void AllocateGimbals(const std::vector<GimbalEngine>& engines, const double torque[3], std::vector<double>& angles);
        // Eksen başına saf tork kapasitesi (N·m): ilk açı sınırına varana dek saf eksen çözümü.
        void GimbalCapability(const std::vector<GimbalEngine>& engines, double capability[3]);

        // Bir nesnenin eyleyici kümesi: kapasite bir kez hesaplanır, dağıtım sonuçları komuta göre önbellekte tutulur
        // (PWPF darbeleri gibi ayrık komutlar her adımda yeniden çözülmez; sonuç aynıdır, belirlenimci).
        class Set
        {
        public:
            void Assign(std::vector<Actuator> actuators);
            bool Empty() const { return m_items.empty(); }
            size_t Size() const { return m_items.size(); }
            const std::vector<Actuator>& Items() const { return m_items; }
            // Eksen kapasiteleri (saf kuvvet N, saf tork N·m); denetlenemeyen eksende 0.
            const Wrench& Capability() const { return m_capability; }
            // Tek yönde saf ulaşılan en büyük etki (axis 0–2 kuvvet, 3–5 tork; positive: + yön).
            double Reach(int axis, bool positive) const { return m_reach[axis][positive ? 0 : 1]; }
            // command: { öteleme x, y, z, dönme x, y, z }, eksen kapasitesinin kesri. Dönen düzeyler [0, 1]; başvuru bir
            // sonraki Allocate çağrısına dek geçerlidir.
            const std::vector<float>& Allocate(const double command[6]) const;

        private:
            void Solve(const double command[6], std::vector<float>& levels) const;
            std::vector<Actuator> m_items;
            std::vector<double> m_columns;   // birim düzey etkileri, n × 6
            Wrench m_capability;
            double m_reach[6][2] = {};
            double m_rowScale[6] = { 1, 1, 1, 1, 1, 1 };   // B̃ satırı = B satırı × ölçek
            struct Entry { double command[6] = {}; std::vector<float> levels; };
            mutable std::vector<Entry> m_cache;
            mutable size_t m_next = 0;
        };
    }
}
