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

        // Dönüş matrisi (sütunlar: model X, Y, Z eksenlerinin sahne karşılığı) → motorun Euler açıları
        // (M = Rz(γ) Ry(β) Rx(α), derece).
        Geometry::Vec3 EulerFromColumns(const double x[3], const double y[3], const double z[3]);
    }
}
