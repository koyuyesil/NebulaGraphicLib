#pragma once

// VehicleController: VehicleComponent taşıyan aracı ControlChannel komutuyla sahnede yürütür (Aşama 5).
//
//  Kare başında (BeginFrame): etkin komut bileşene yazılır, ayrık istekler (yönelim kipi, hedef, plan, otonom yaklaşma)
//  pilot yardımcısına uygulanır.
//  Her fizik adımında (PhysicsWorld::preStep → StepPhysics, adım boyu h): araç dinamiği h kadar ilerler
//  (Engine/Vehicle/VehicleDynamics), itki dış kuvvete, toplam kütle rijit cisme, yönelim Transform'a yazılır; bağlı katlar
//  araca göre konumlanır. Böylece zaman hızlandırmada yönelim, itki ve yakıt fizikle aynı saatte ilerler.
//  Otomatik yönelim: pilot yardımcısının kipi (SAS, ileri, hedefe…) → AttitudeControl → PWPF; elle girilen eksen öncelikli.
//  Otonom yaklaşma: kazanılacak hız v_g gövde eksenine çevrilip öteleme komutu olur, u = m v_g / (τ T), τ = 1 s
//  (Ay modülü betiğindeki oransal yasa); elle öteleme girdisi varsa uygulanmaz.
//  Kenetlenme: iki kapı (DockingPortComponent) değince yakalama zarfı denetlenir (kapanma, yanal kayma, eksen açısı).
//  Zarf içinde: tam esnek olmayan çarpışma (momentum korunur), halka hizalar, araç taşıyıcıya sert bağlanır; taşıyıcının
//  kütlesi ve eylemsizliği yığına göre artar (paralel eksen). Zarf dışında: halka çarpması, Newton çarpma yasası (e = 0,5).
//  LVLH tutma: pilotsuz araç (ör. kenetlenme hedefi) ilk yönelimini yerel yörünge çerçevesine göre korur.
//  Kare sonunda (EndFrame): alevler ve pilot yardımcısının araç sınırları.

#include "../Control/VehicleControl.h"
#include "../Scene/Scene.h"

namespace Nebula
{
    class PilotAssist;

    namespace VehicleController
    {
        // Kare başı (fizikten önce, bütün araçlar): LVLH tutan araçların referans yönelimi ve dönme hızı.
        void PrepareFrame(Scene& scene, double time);
        // Etkin komutu araca bağlar ve ayrık istekleri pilot yardımcısına uygular (pilot nullptr olabilir).
        void BeginFrame(Scene& scene, Entity& vehicle, const VehicleCommand& command, PilotAssist* pilot, double time);
        // Bütün motor araçları için bir fizik adımı (PhysicsWorld::preStep içinden).
        void StepPhysics(Scene& scene, PilotAssist* pilot, double time, double h, bool infiniteFuel);
        // Kenetlenme: kenetliyken kat ayırma isteği (G) ayrılmadır.
        void Undock(Scene& scene, Entity& vehicle, PilotAssist* pilot);
        bool IsMated(const Entity& vehicle);
        // İki kapı değdiğinde merkezler arası uzaklık (kapılar eksen üzerindeyse); kapı yoksa 0.
        double PortContactDistance(const Entity& a, const Entity& b);
        // Görsel ve planlama çıktıları (alevler, araç sınırları).
        void EndFrame(Scene& scene, Entity& vehicle, PilotAssist* pilot, bool infiniteFuel);
        // Gözlem (insan HUD'u, otonomi düğümleri, dış yapay zekâ aynı yapıyı görür).
        VehicleObservation Observe(const Scene& scene, const Entity& vehicle, const PilotAssist* pilot, double time);
        // Motorun dönüş kuralı M = Rz(γ) Ry(β) Rx(α) için derece cinsinden (α, β, γ).
        Geometry::Vec3 EulerZYX(const double m[9]);
    }
}
