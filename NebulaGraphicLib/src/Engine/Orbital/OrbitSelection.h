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

namespace Nebula
{
    namespace OrbitSelection
    {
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

        // Seçili hedef: oyuncunun açıkça seçtiği hedef (pilot hedefi, Tab) varsa o; yoksa kameranın izlediği nesne.
        inline EntityId Selected(EntityId explicitTarget, EntityId cameraFollow)
        {
            return explicitTarget != InvalidEntity ? explicitTarget : cameraFollow;
        }
    }
}
