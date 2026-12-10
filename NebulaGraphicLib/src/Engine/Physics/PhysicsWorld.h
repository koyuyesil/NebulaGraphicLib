#pragma once

// Oyun nesneleri için öteleme dinamiği.
//
// Kuvvetler:
//  - Düzgün yerçekimi alanı: F = m g (SceneEnvironment::gravity).
//  - Newton'un evrensel çekim yasası: F_ij = G m_i m_j (x_j - x_i) / |x_j - x_i|³ (Newton 1687, Principia, III. kitap).
//    Cisimler nokta kütledir; yumuşatma (softening) yoktur.
// İntegrasyon: hız-Verlet (Verlet 1967; Swope ve ark. 1982, J. Chem. Phys. 76, 637). Simplektik ve zamanda
// tersinir olduğu için korunumlu sistemde enerji hatası sınırlı kalır, sürüklenmez (Hairer, Lubich & Wanner 2003).
// Zaman adımı sabittir ve kare süresinden bağımsızdır: biriktirici (accumulator) ile kare başına tam sayıda adım
// atılır (Fiedler 2004, "Fix Your Timestep!"). Böylece sonuç kare hızına bağlı değildir.
//
// Az sayıda nesne için CPU'da çalışır (GPU'ya gönderme ve geri okuma maliyeti hesaptan büyüktür). Çok sayıda
// parçacık için GPU'daki NBodySimulation kullanılır.

#include "../Scene/Scene.h"

#include <cstdint>
#include <vector>

namespace Nebula
{
    struct PhysicsDiagnostics
    {
        double time = 0.0;              // simüle edilen süre (s)
        uint64_t steps = 0;
        int bodyCount = 0;
        double kineticEnergy = 0.0;     // J
        double potentialEnergy = 0.0;   // J (düzgün alan + karşılıklı çekim)
        double baselineEnergy = 0.0;    // ölçümün başladığı andaki toplam enerji
        double baselineTime = 0.0;
        bool energyValid = false;
        bool energyConserved = true;    // kinematik bir cisim çekim kaynağıysa dış iş yapılır: enerji korunmaz
        double momentum[3] = { 0, 0, 0 };  // kg m/s
        bool fellBehind = false;        // son karede adım sınırı aşıldı: simülasyon gerçek zamandan yavaş
    };

    class PhysicsWorld
    {
    public:
        // Kare süresini biriktirir ve sabit adımlarla ilerler. Atılan adım sayısını döndürür.
        int Update(Scene& scene, double frameSeconds);
        // Tek bir sabit adım (duraklatılmış sahnede adım adım ilerletmek için).
        void Step(Scene& scene);
        // Saat, biriktirici ve enerji ölçümü sıfırlanır.
        void Reset();
        // Enerji ölçümünü şu anki duruma göre yeniden başlatır.
        void RestartMeasurement() { m_baselineDirty = true; }

        const PhysicsDiagnostics& GetDiagnostics() const { return m_diagnostics; }

    private:
        struct Body
        {
            Entity* entity = nullptr;
            double x[3]{}, v[3]{}, a[3]{}, a1[3]{};
            double m = 0.0;
            bool dynamic = true;
            bool uniform = true;
            bool mutual = true;
        };

        void Gather(Scene& scene);
        void ComputeAccelerations(const SceneEnvironment& env, bool next);
        void Measure(const SceneEnvironment& env);

        std::vector<Body> m_bodies;
        PhysicsDiagnostics m_diagnostics;
        double m_accumulator = 0.0;
        bool m_baselineDirty = true;
        double m_lastGravity[3] = { 0, 0, 0 };
        bool m_lastMutual = true;
        int m_lastBodyCount = -1;
    };
}
