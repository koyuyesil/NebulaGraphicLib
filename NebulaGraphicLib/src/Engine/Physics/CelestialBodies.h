#pragma once

// Gök cisimleri kurulumu: Ay merkezli ve Dünya merkezli sahneler (ve ileride başka merkezler) aynı işlevleri kullanır.
//  - AddSkyBodies: merkez dışındaki bütün efemeris cisimleri (Güneş, Ay, gezegenler) gerçek boyut, uzaklık ve yönde.
//    Model: Assets/Models/GokCisimleri (oyunun Tools/generate_moon_assets.py; model +Y kutup, +X asal meridyen). Konum ve
//    yönelimi CelestialFrame::Update her karede tarihten koyar (JPL konumu, IAU WGCCRE dönme modeli). Kinematik ve
//    kütleli (GM/G): merkezli serbest düşen çerçevede gelgit ivmesi verir. HUD işareti ve gök haritası: MarkerComponent.
//  - AddCenterBody: merkez cisim. Topoğrafyalı küre çarpıştırıcısı (yükseklik haritası) + kütle; yüzeyi "planet:<ad>"
//    öbekli LOD ile çizilir (Runtime/Rendering/PlanetRenderer.h). Merkez gök bileşeni taşır: dönmeyen çerçevede yönelimi
//    tarihten konur (Dünya döner); cisimle dönen çerçevede birim kalır. Fizik ve çizim bu dönüşü kullanır
//    (CraterTerrain::SetOrientation).

#include "../Scene/Scene.h"
#include "Ephemeris.h"

#include <initializer_list>
#include <string>

namespace Nebula
{
    namespace CelestialBodies
    {
        // Model dosyası (Assets/Models/GokCisimleri/...) ve HUD işaret rengi (sRGB).
        std::string ModelPath(Ephemeris::Body body);
        const float* MarkerColor(Ephemeris::Body body);

        // Model ekseni (+X asal meridyen, +Y kuzey kutbu, +Z = X × Y) → gövde çerçevesi (x asal meridyen, z kuzey kutbu):
        // ColliderComponent::reliefFrame için (satır düzeni; sütunlar model eksenlerinin gövde çerçevesindeki halidir).
        void ModelToBodyFrame(double frame[9]);

        // Atmosferi olan cisimler (şimdilik Dünya; AtmosphereComponent varsayılanları). Atmosferin tabanı cismin referans
        // elipsoididir (Dünya: WGS 84), çarpıştırıcının ortalama yarıçapı değil: yüzey (kabartma haritası) elipsoide göre
        // ölçülür; atmosfer yoğunluğu ve bulut kabuğu yüksekliği de aynı elipsoide göre. Atmosfersiz cisimde false.
        bool AtmosphereOf(Ephemeris::Body body, AtmosphereComponent& out);

        // Merkez dışındaki bütün cisimler. withCollider: küre çarpıştırıcısı alacak cisimler (yarıçap = ölçek).
        void AddSkyBodies(Scene& scene, Ephemeris::Body center, std::initializer_list<Ephemeris::Body> withCollider = {});

        // Var olan cisme arazi verir (AddSkyBodies'in düz küre modeli yerine): ölçek 1, küre modeli kalkar, topoğrafyalı çarpıştırıcı
        // konur ve "<ad> yüzeyi" nesnesi eklenir ("planet:<ad>": öbekli LOD, çizilen yüzey = çarpışılan yüzey). Uzak cisimde
        // yalnız altı kök öbek çizilir; yaklaştıkça bölünür. Konum ve yönelim CelestialFrame'den gelmeye devam eder. Dönüş:
        // yüzey nesnesi (kaya alanı ve zemin ayrıntısı çağırıcıda), cisim bulunamazsa nullptr. İşaretçi sonraki CreateEntity'ye dek geçerli.
        Entity* AddTerrainSurface(Scene& scene, const std::string& name, const ColliderComponent& collider, const std::string& colorMap,
            float roughness);

        // Merkez cisim için topoğrafyalı yüzey. collider: yükseklik haritalı küre (radius, reliefMap, reliefBase,
        // reliefScale, reliefFrame); colorMap: eşdikdörtgen renk haritası. Ad Ephemeris adıdır (ör. "Dünya"); yüzey
        // nesnesi "<ad> yüzeyi". Dönüş: cisim nesnesinin dizini (CreateEntity başvuruları geçersiz kılabilir).
        size_t AddCenterBody(Scene& scene, Ephemeris::Body body, const ColliderComponent& collider, const Geometry::DVec3& position,
            const std::string& colorMap, float roughness, bool orientFromDate, bool marker = true);
    }
}
