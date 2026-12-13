#pragma once

// Gök çerçevesi: sahne, bir gök cisminin (bugün Ay) yüzeyindeki noktaya bağlı, cisimle birlikte dönen yerel ufuk
// çerçevesidir (+X doğu, +Y başucu, +Z güney; orijin yüzey noktası, cismin merkezi gravityFrame varlığı).
//
//  - Gök cisimleri (CelestialBodyComponent), Güneş yönü, yıldızlar ve ekliptik düzlemi her karede jd = epochJd + t/86400
//    anına göre konur: konumlar JPL düşük duyarlıklı efemeristen (Physics/Ephemeris.h), yönelimler IAU WGCCRE dönme
//    modellerinden. Yörüngedeki yapay cisimler (ör. ISS) ana cisimleri etrafında Kepler yörüngesindedir (Orbital/Kepler.h).
//  - Çerçevenin eylemsize göre açısal hızı ω ve açısal ivmesi ω̇ dönme modelinden türetilir: R(t) eylemsiz→yerel dönüşüm
//    ise cisim çerçevesinde [ω]× = −Ṙ Rᵀ. Türev merkezi farkla alınır (δ = 60 s; kesme hatası ~(δ|ω|)² ≈ 3·10⁻⁸ bağıl,
//    modelin kendi duyarlığının çok altında). PhysicsWorld dönen çerçeve ivmelerini uygular (Goldstein, "Classical
//    Mechanics", 3. bs., §4.10): a_rel = a − ω̇×r − 2ω×v − ω×(ω×r).
//  - Gök cisimlerinin konumu kare başına bir kez güncellenir (gelgit ivmesi kare içinde sabit kabul edilir: 100× hızda
//    bile bir karede Dünya Ay'a göre ~2 km yer değiştirir, gelgit ivmesinde 10⁻⁸ bağıl değişim).

#include "../Scene/Scene.h"

namespace Nebula
{
    namespace CelestialFrame
    {
        // Ay yüzeyindeki noktanın yerel çerçevesi: toLocal (J2000 ekvatoral → yerel, satır düzeni), dönme modeli.
        struct Site
        {
            double toLocal[9];
            double poleRaDeg = 0.0, poleDecDeg = 0.0, meridianDeg = 0.0, localAngleDeg = 0.0;
        };
        Site MoonSite(double jd, double latitudeDeg, double longitudeDeg);

        // Yerel çerçevenin açısal hızı (rad/s) ve ivmesi (rad/s²), yerel eksenlerde.
        void MoonSiteRotation(double jd, double latitudeDeg, double longitudeDeg, double omega[3], double omegaDot[3]);

        // Gök çerçevesinin güncel Jülyen günü: epochJd + simülasyon süresi.
        inline double JulianDate(const SceneEnvironment& env, double seconds) { return env.epochJd + seconds / 86400.0; }

        // Sahneyi jd anına getirir (env.celestialFrame kapalıysa hiçbir şey yapmaz).
        void Update(Scene& scene, double jd);

        // ---- Çerçeve dönüşümleri (TimeWarp, PilotAssist, rota planı ortak kullanır) ----
        // gravityFrame varlığı (kütleli rijit cisim); yoksa nullptr.
        const Entity* FindCenter(const Scene& scene);
        // Merkez cismin arazisinin üst sınırı (m): kabartma haritası 16 bit olduğundan reliefBase + 65535·reliefScale;
        // haritasızsa küre yarıçapı × ölçek. Çarpıştırıcı yoksa 0.
        double SurfaceBound(const Entity& center);
        // Merkez cismin ortalama yarıçapı (küre çarpıştırıcısı × ölçek; irtifa göstergeleri için).
        double SurfaceRadius(const Entity& center);

        // Sahne eksenleri ile eylemsiz (J2000 ekvatoral) eksenler arasındaki dönüşüm ve çerçevenin açısal hızı (sahne
        // eksenlerinde) jd anında. Gök çerçevesi kapalıysa birim dönüşüm ve env.frameOmega.
        struct FrameState
        {
            double toLocal[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
            double omega[3] = { 0, 0, 0 };
        };
        FrameState FrameAt(const SceneEnvironment& env, double jd);
        // Yalnız dönüşüm (ω hesaplanmaz; rota örnekleri gibi çok sayıda nokta için).
        FrameState OrientationAt(const SceneEnvironment& env, double jd);
        // Merkeze göreli sahne durumu (r, v: dönen çerçevede) → eylemsiz: r_i = Rᵀ r, v_i = Rᵀ (v + ω × r).
        void LocalToInertial(const FrameState& f, const double r[3], const double v[3], double ri[3], double vi[3]);
        // Eylemsiz → merkeze göreli sahne durumu: r = R r_i, v = R v_i − ω × r.
        void InertialToLocal(const FrameState& f, const double ri[3], const double vi[3], double r[3], double v[3]);

        // Bir varlığın merkeze göreli konumu ve sahne çerçevesindeki hızı jd anında (sahne şu an jd'deyken):
        // dinamik rijit cisim: konum + hız; gök cismi/yörüngedeki yapay cisim: modelden, hız merkezi farkla (±30 s);
        // diğerleri (sahnede sabit): hız 0. Merkez yoksa false.
        bool LocalState(const Scene& scene, const Entity& e, double jd, double r[3], double v[3]);
        // Gök cismi bileşeninin merkeze göreli konumu (sahne eksenleri) ve gövde eksenleri jd anında.
        bool CelestialLocal(const SceneEnvironment& env, const CelestialBodyComponent& c, double jd, double pos[3],
            double x[3] = nullptr, double y[3] = nullptr, double z[3] = nullptr);

        // Dönüş matrisi (sütunlar: model X, Y, Z eksenlerinin sahne karşılığı) → motorun Euler açıları
        // (M = Rz(γ) Ry(β) Rx(α), derece).
        Geometry::Vec3 EulerFromColumns(const double x[3], const double y[3], const double z[3]);
    }
}
