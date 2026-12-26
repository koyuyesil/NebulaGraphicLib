#pragma once

// Kabindeki mürettebat: gezilebilir kabini olan aracın pilotu görünür bir karakterdir. Parçalar sahnede ayrı varlıklardır
// (CrewPartComponent: araç adı + iskelet parçası); duruşları her karede kabin durumundan hesaplanır (Engine/Animation/Humanoid) ve
// aracın dönüşümüyle dünyaya taşınır. Yalnız görseldir: çarpışması yoktur, pilotun kütlesi aracınkine dahildir.
//
//  - Gövdenin yönü: otururken koltuğun, yürürken başın yönü (üstel yaklaşma); ayakta dururken baş 45°'den fazla dönünce gövde de döner
//    (arkadan bakışta dönmez: kamera duran pilotun çevresinde dolaşır).
//  - Birinci şahısta miğfer çizilmez (kamera içindedir); bakınca kendi gövdesi, kolları ve bacakları görünür.

#include "../Animation/Humanoid.h"
#include "../Scene/Scene.h"

namespace Nebula
{
    namespace CabinCrew
    {
        // İskelet girdisi ve karakter çerçevesi (kabin ekseni: sağ, yukarı, ileri; köken zeminde).
        struct Stance { Humanoid::Input input; float origin[3] = { 0, 0, 0 }; float headingDeg = 0.0f; };
        Stance MakeStance(const CabinComponent& cabin);
        // Yön, oturma geçişi, yürüyüş ve nefes evresi.
        void Advance(CabinComponent& cabin, float dt);
        // Bütün araçların mürettebatı: evreleri ilerletir, parçaların dönüşümünü yazar.
        void Update(Scene& scene, float dt);
    }
}
