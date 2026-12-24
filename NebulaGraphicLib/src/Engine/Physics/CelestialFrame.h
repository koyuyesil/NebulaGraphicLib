#pragma once

// Gök çerçevesi: sahne, bir gök cisminin (env.frameBody: Ay ya da Dünya) yüzeyindeki noktaya bağlı yerel ufuk
// çerçevesidir; cisimle birlikte döner (env.frameRotating) ya da eksenleri epochJd anında sabitlenir (dönmeyen, eylemsiz
// yönelimli; Dünya merkezli aktarım sahneleri) (+X doğu, +Y başucu, +Z güney; orijin yüzey noktası, cismin merkezi gravityFrame varlığı).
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

#include <vector>

namespace Nebula
{
    namespace CelestialFrame
    {
        // Ay yüzeyindeki noktanın yerel çerçevesi: toLocal (J2000 ekvatoral → yerel, satır düzeni), dönme modeli.
        struct Site
        {
            double toLocal[9] = {};
            double poleRaDeg = 0.0, poleDecDeg = 0.0, meridianDeg = 0.0, localAngleDeg = 0.0;
        };
        Site MoonSite(double jd, double latitudeDeg, double longitudeDeg);
        // Herhangi bir cismin (Ephemeris::Body sırası) yüzey noktası; IAU dönme modeli Ephemeris::Orientation'dan.
        Site BodySite(int body, double jd, double latitudeDeg, double longitudeDeg);
        // Sahnenin çerçevesi (env.frameBody, env.frameRotating): dönmeyen çerçevede yönelim epochJd anında sabittir.
        Site FrameSite(const SceneEnvironment& env, double jd);

        // Yerel çerçevenin açısal hızı (rad/s) ve ivmesi (rad/s²), yerel eksenlerde.
        void MoonSiteRotation(double jd, double latitudeDeg, double longitudeDeg, double omega[3], double omegaDot[3]);
        void BodySiteRotation(int body, double jd, double latitudeDeg, double longitudeDeg, double omega[3], double omegaDot[3]);
        // Sahne çerçevesinin ω ve ω̇'sı (dönmeyen çerçevede 0).
        void FrameRotation(const SceneEnvironment& env, double jd, double omega[3], double omegaDot[3]);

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
        // ---- Çekici cisimler ve etki alanı (yamalı konikler; Curtis §8.5, Bate–Mueller–White §7.4) ----
        // Merkez (dizin 0) ve sahnedeki kütleli doğal gök cisimleri. Konum/hız merkeze göreli, sahne eksenlerinde.
        // Etki alanı Laplace yarıçapı r = d (m/M)^(2/5); ana cisim: Ay → Dünya, Güneş → yok (sınırsız), diğerleri → Güneş.
        struct Attractor
        {
            const Entity* entity = nullptr;
            int body = -1;                       // Ephemeris::Body sırası
            double gm = 0.0;                     // m³/s² (sahnedeki kütleden: G·m)
            double radius = 0.0;                 // m: ortalama yarıçap
            double surfaceBound = 0.0;           // m: arazinin üst sınırı (merkezde SurfaceBound)
            double soi = 0.0;                    // m
            double r[3] = { 0, 0, 0 }, v[3] = { 0, 0, 0 };
        };
        std::vector<Attractor> Attractors(const Scene& scene, double jd);
        // Konumu (merkeze göreli) içeren en küçük etki alanının sahibi; hiçbiri içermiyorsa merkez (0).
        int DominantAttractor(const std::vector<Attractor>& list, const double r[3]);
        // Tek bir çekici cismin jd anındaki konumu ve hızı (sahne çerçevesinde, merkeze göreli).
        bool AttractorState(const Scene& scene, const Attractor& a, double jd, double r[3], double v[3]);
        // Bir varlığın baskın çekiciye göre yörünge durumu (sahne eksenlerinde): r = konum farkı, v = eylemsiz hız farkı
        // v_i = v_rel + ω × r (dönen çerçevede; Goldstein §4.10). attractorPosition: çekicinin sahnedeki konumu (çizim için).
        struct OrbitState
        {
            int index = -1;                      // Attractors listesindeki dizin (0: merkez)
            const Entity* body = nullptr;
            int bodyIndex = -1;                  // Ephemeris::Body sırası
            double gm = 0.0, radius = 0.0, soi = 0.0;
            double r[3] = { 0, 0, 0 }, v[3] = { 0, 0, 0 };
            double attractorPosition[3] = { 0, 0, 0 };
        };
        bool OrbitStateAbout(const Scene& scene, const Entity& e, double jd, OrbitState& out);
        // Aynısı, sahne konumu ve sahne hızı verilmiş bir nokta için (çekici listesi önceden hesaplanmış).
        bool OrbitStateAt(const Scene& scene, const std::vector<Attractor>& list, const FrameState& f, const double r[3],
            const double v[3], OrbitState& out);

        // Gök cismi bileşeninin merkeze göreli konumu (sahne eksenleri) ve gövde eksenleri jd anında.
        bool CelestialLocal(const SceneEnvironment& env, const CelestialBodyComponent& c, double jd, double pos[3],
            double x[3] = nullptr, double y[3] = nullptr, double z[3] = nullptr);

        // Dönüş matrisi (sütunlar: model X, Y, Z eksenlerinin sahne karşılığı) → motorun Euler açıları
        // (M = Rz(γ) Ry(β) Rx(α), derece).
        Geometry::Vec3 EulerFromColumns(const double x[3], const double y[3], const double z[3]);
    }
}
