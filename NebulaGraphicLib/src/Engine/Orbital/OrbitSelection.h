#pragma once

// Seçili hedefin yörünge çizimi kuralları (OrbitSelectionRenderer'ın motor tarafı; çizim Runtime/Rendering/SceneView).
//   Tek seçili hedef = tek yörünge = gerekiyorsa tek tünel.
//   Hedef türü         Yörünge                                       Tünel
//   Gezegen            Güneş merkezli, tam (kapalı)                  yok
//   Doğal uydu         ana gezegene göre, tam                        yok
//   Yapay uydu         ana cisme (baskın çekici) göre, tam           kamera yakınsa
//   Uzay aracı         yörünge merkezine (baskın çekici) göre, tam   kamera yakınsa
// Yörünge, anlık durumdan iki cisim koniğidir (oskülatör elemanlar; Curtis, "Orbital Mechanics for Engineering
// Students" §2–4; Vallado, "Fundamentals of Astrodynamics and Applications" §2.2). Elips her zaman tam kapalı çizilir
// (etki alanında kesilmez). Hiperbol/parabol fiziksel olarak kapanmaz: yerberi çevresindeki kol etki alanı sınırına dek.
// Gezegen ve doğal uydu durumları efemeristen (Physics/Ephemeris), hızlar merkezi farkla (±30 s).

#include "../Scene/Scene.h"
#include "../Math/Vector.h"

#include <string>
#include <vector>

namespace Nebula
{
    namespace OrbitSelection
    {
        // Uzaklık sözcüğü: cismin yakın yörünge bölgesinde (merkeze en çok 6,61 yarıçap; Dünya'da yer eşzamanlı yörünge, 42 164 km)
        // yüzeyden "irtifa", daha ötede cisme "uzaklık" (merkeze) yazılır.
        constexpr double AltitudeRadii = 6.61;
        inline bool UsesAltitude(double distance, double bodyRadius) { return bodyRadius > 0.0 && distance <= AltitudeRadii * bodyRadius; }

        enum class TargetKind { None, Star, Planet, NaturalSatellite, ArtificialSatellite, Spacecraft };

        // Sahnede hangi tür: gök cismi bileşeni (ya da sahnenin merkez cismi) → yıldız/gezegen/doğal uydu; araç bileşeni →
        // uzay aracı; diğer serbest rijit cisimler (yörüngedeki yapay nesneler, ayrılan katlar) → yapay uydu.
        TargetKind Classify(const Scene& scene, const Entity& e);
        const char* KindName(TargetKind kind);

        struct Orbit
        {
            bool valid = false;
            TargetKind kind = TargetKind::None;
            int primaryBody = -1;                    // Ephemeris::Body sırası (Güneş, gezegen ya da baskın çekici)
            EntityId primaryEntity = InvalidEntity;  // ana cismin sahnedeki nesnesi (yoksa InvalidEntity)
            double primaryRadius = 0.0;              // m: ana cismin ortalama yarıçapı (efemeris)
            double gm = 0.0;                         // m³/s²
            double r[3] = { 0, 0, 0 }, v[3] = { 0, 0, 0 };   // ana cisme göre, sahne eksenlerinde (v eylemsiz hız)
            Math::DVec3 primaryPosition;         // ana cismin sahnedeki (dünya) konumu
            double maxRadius = 0.0;                  // 0: kesilmez (elips tam kapalı); açık kolda etki alanı
            bool tunnel = false;                     // yakında tünel gösterilir (uydu/araç; yerberi cismin dışında)
        };
        // jd anında (sahne bu andayken). Gök çerçevesi ya da merkez yoksa, ya da tür yörüngesizse (yıldız) false.
        bool Compute(const Scene& scene, const Entity& target, double jd, Orbit& out);

        // Tünelin yarı genişliği (m): hedefin OrbitLineComponent'inde verilmişse o, yoksa varsayılan.
        constexpr double DefaultTunnelHalfWidth = 100.0;
        double TunnelHalfWidth(const Entity& target);
        // "Kamera yakın": kamera–hedef uzaklığı tünel yarı genişliğinin NearFactor katından az. Tünelin uzak kesitleri de
        // bu ölçekte soluklaşır (SceneView: 80 w); daha uzakta tünel yalnız çizgiye karışır, çizilmez.
        constexpr double NearFactor = 80.0;
        inline bool CameraIsNear(double cameraDistance, double halfWidth) { return cameraDistance < NearFactor * halfWidth; }

        // Yörünge gösterim kipi (oyuncu ayarı): kapalı, yalnız seçili hedef, tümü (gök cisimleri + işaretli nesneler).
        enum class OrbitDisplay { Off, Selected, All };
        inline OrbitDisplay ParseOrbitDisplay(const std::string& s)
        {
            return s == "off" ? OrbitDisplay::Off : (s == "all" ? OrbitDisplay::All : OrbitDisplay::Selected);
        }
        // "Tümü" kipinde çizilecek mi: yörüngesi olan gök cismi ya da işaretli (adı ekranda yazan) nesne; oyuncunun aracı hariç.
        inline bool ShownInAll(const Scene& scene, const Entity& e, EntityId own)
        {
            if (!e.active || e.id == own) return false;
            const TargetKind k = Classify(scene, e);
            if (k == TargetKind::Planet || k == TargetKind::NaturalSatellite) return true;
            return (k == TargetKind::Spacecraft || k == TargetKind::ArtificialSatellite) && e.marker.has_value();
        }

        // ---- Gösterim uzaklığı (oyuncu ayarı, L tuşu) ----
        // İşaretler (▼ etiketleri), Tab adayları ve "tümü" kipindeki yörüngeler yalnız bu uzaklıktaki nesnelerle sınırlıdır;
        // böylece uydu sayısı artınca ekran dolmaz. Uzaklık nesnenin yüzeyine ölçülür (gök cisminde merkez − yarıçap).
        // 0: sınırsız. "Otomatik": kameranın uzaklığına göre (harita görünümünde uzaklaştıkça genişler).
        constexpr double AstronomicalUnit = 1.495978707e11;   // m (IAU 2012 B2)
        constexpr double RangeSteps[] = { 1.0e5, 5.0e5, 1.0e6, 1.0e7, 1.0e8, 1.0e9, AstronomicalUnit, 10.0 * AstronomicalUnit };
        constexpr int RangeStepCount = int(sizeof(RangeSteps) / sizeof(RangeSteps[0]));
        // Ayar sırası: −1 otomatik, 0..RangeStepCount−1 basamak, RangeStepCount sınırsız.
        double RangeOfSetting(int setting, double cameraDistance);
        // Otomatik: max(1000 km, 20 × kamera uzaklığı) değerini aşan ilk basamak; en büyüğü de aşılırsa sınırsız (0).
        double AutoRange(double cameraDistance);
        std::string RangeLabel(double range);                       // "100 km", "1 AU", "sınırsız"
        std::string RangeSettingName(int setting);                  // dosya: "auto", "100km" … "all"
        int ParseRangeSetting(const std::string& s);
        // Nesnenin yüzeyine uzaklık (m): gök cisminde (MarkerComponent.bodyRadius) merkez uzaklığı − yarıçap, en az 0.
        double SurfaceDistance(const Entity& e, const Math::DVec3& from);
        inline bool WithinRange(const Entity& e, const Math::DVec3& from, double range)
        {
            return range <= 0.0 || SurfaceDistance(e, from) <= range;
        }

        // Çizilecek yörüngeler (çizim ve HUD aynı listeyi kullanır): harita görünümünde oyuncunun aracı, kip kapalı değilse seçili
        // hedef (oyuncunun aracı değilse), "tümü" kipinde gösterim uzaklığındaki gök cisimleri ve işaretli nesneler.
        struct TargetQuery
        {
            EntityId selected = InvalidEntity, own = InvalidEntity;
            // Oyuncunun açıkça seçtiği hedef (pilot hedefi, Tab). Vurgu ve hız oku yalnız bunda; kameranın izlediği nesne
            // (selected'a düşen) vurgulanmaz.
            EntityId explicitTarget = InvalidEntity;
            bool mapView = false;
            bool hideOwn = false;        // haritada aracın koniği çizilmez (yerini rota öngörüsü alır; Physics/TrajectoryForecast)
            OrbitDisplay display = OrbitDisplay::Selected;
            double range = 0.0;          // 0: sınırsız ("tümü" kipinde)
            Math::DVec3 rangeFrom;       // uzaklığın ölçüldüğü nokta (oyuncunun aracı ya da kamera)
        };
        std::vector<const Entity*> Targets(const Scene& scene, const TargetQuery& q);
        // Etki küresi yarıçapı (m), Laplace: r_SOI = a (μ_cisim / μ_ana)^(2/5) (Bate, Mueller & White, "Fundamentals of
        // Astrodynamics" §7.4; Curtis, "Orbital Mechanics for Engineering Students" §8.2). Gök cismi değilse ya da
        // yörünge bağlı değilse 0. Kamera bir cismin etki küresindeyken o cismin kendi yörüngesi çizilmez (KSP): yerel
        // ölçekte düz bir çizgidir ve sahneyi ikiye böler.
        double SphereOfInfluence(const Scene& scene, const Entity& target, const Orbit& orbit);
        // Çizgi rengi: hedefin OrbitLineComponent'i; yoksa türe göre (gök cismi yeşil, yapay mavi, araç turuncu).
        void LineColor(const Entity& target, TargetKind kind, float out[4]);

        // Seçili hedef: oyuncunun açıkça seçtiği hedef (pilot hedefi, Tab) varsa o; yoksa kameranın izlediği nesne.
        inline EntityId Selected(EntityId explicitTarget, EntityId cameraFollow)
        {
            return explicitTarget != InvalidEntity ? explicitTarget : cameraFollow;
        }
    }
}
