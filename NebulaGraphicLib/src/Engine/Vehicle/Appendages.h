#pragma once

// Menteşeli eklentiler (AppendageComponent): ebeveyne bağlı, kinematik sürülen parçalar (güneş paneli kanatları, anten, kol).
//
//  - Yerleşim: R = R_ebeveyn · M_bağlantı · Rot(axis, θ) · Rot(trackAxis, φ), x = x_ebeveyn + R_ebeveyn · pivot (Rodrigues dönüşü).
//    Ebeveynin yönelimi dönüşümünden alınır (araçta her karede kuaterniyondan yazılır). Zincirde ebeveyn çocuktan önce çözülür (aynı karede hesaplanmış dünya dönüşü kullanılır).
//  - Açılma: θ(t) = θ_katlı + (θ_açık − θ_katlı)·s(u), u = (t − başlangıç)/süre, s(u) = 3u² − 2u³ (uçlarda sıfır açısal hız:
//    sönümlü yay/motor sürücülü menteşenin kinematik programı; mekanizma dinamiği modellenmez).
//  - Güneş izleme (SADM): Rot(a, φ)·n'nin Güneş yönü s ile iç çarpımı φ* = atan2(s·(a × n⊥), s·n⊥) ile en büyük
//    (n⊥ = n − (n·a)a); φ, trackRateDeg ile sınırlı hızla φ*'a döner. Yalnız açılma bittikten sonra.
//  - Dinamik (BodyProperties): parçaların gövde eksenindeki eylemsizlik tensörü I = Σ R I_c Rᵀ + m(|c|²E − c cᵀ), türevi
//    İ ve göreli açısal momentum h_rel = Σ (I_c ω_rel + m c × ċ), ḣ_rel (merkezi sonlu farklar). Araç dinamiği bunlarla
//    I ω̇ = τ − İ ω − ḣ_rel − ω × (I ω + h_rel) çözer (Hughes, "Spacecraft Attitude Dynamics" §3.3; VehicleDynamics.h):
//    açılırken eylemsizlik değişir ve gövde tepki torku alır. Parçaların kütlesi aracın kütlesine dahildir.

#include "../Scene/Scene.h"

#include <string>

namespace Nebula
{
    namespace Appendages
    {
        struct MassProperties
        {
            double mass = 0.0;
            double inertia[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };       // kg·m², gövde ekseni, aracın kökenine göre
            double inertiaRate[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };   // kg·m²/s
            double momentum[3] = { 0, 0, 0 };                       // h_rel (N·m·s)
            double momentumRate[3] = { 0, 0, 0 };                   // ḣ_rel (N·m)
        };
        // Araca (ad) bağlı eklenti zincirinin kütle özellikleri, verilen anda. Kütleli parça yoksa false.
        bool BodyProperties(const Scene& scene, const std::string& vehicle, double time, MassProperties& out);
        // time: sahne zamanı (s), dt: kare süresi (izleme hızı sınırı için).
        void Update(Scene& scene, double time, double dt);
        // Açılma oranı 0…1 (programa göre); eklenti yoksa −1.
        double DeployFraction(const AppendageComponent& a, double time);
    }
}
