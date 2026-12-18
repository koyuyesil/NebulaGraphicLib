#pragma once

// Serbest dönüşlü Ay yakın geçişi (free return) hedeflemesi: Dünya çevresinde bir yerberi itkisinden (TLI) sonra, Ay'ın
// verilen uzaklığından verilen anda geçen ve itkisiz olarak Dünya'ya dönen yörünge.
//
//  - Bilinmeyenler: itki sonrası yerberi yönü α (Ay yörünge düzleminde, en yakın andaki Ay yönünden ölçülür) ve yerberi
//    hızı v. Yörünge düzlemi Ay'ın o anki yörünge düzlemidir (yön Ay'la aynı dolanım), hız yerberide konuma diktir.
//  - Kısıtlar: en yakın yaklaşma anı ve işaretli uzaklık (işaret: Ay'a göre açısal momentumun Ay yörünge normali
//    yönündeki bileşeni). Çözüm atış yöntemiyle (shooting) bulunur: N-cisim yayılımı (NBodyPropagator), Newton
//    yinelemesi, sonlu farklarla Jacobi matrisi (Bate, Mueller & White §7.4 yamalı konik ilk tahmin; Battin 1999 §7.7
//    "free-return"; Betts 2010 §1.2 atış yöntemi). İlk tahmin iki cisim (Kepler) yörüngesinin Ay'ın konumuna varışıdır.
//  - İki işaretin ikisi de çözülür; dönüşte Dünya'ya en yakın geçişi daha alçak olan (serbest dönüş, "8" biçimi) seçilir.

#include "NBodyPropagator.h"

namespace Nebula
{
    namespace Orbital
    {
        struct FreeReturnTarget
        {
            double jdPerigee = 0.0;       // itki anı (yerberi)
            double perigeeRadius = 0.0;   // m
            double jdClosest = 0.0;       // Ay'a en yakın an
            double closestRadius = 0.0;   // m, Ay merkezine
        };

        struct FreeReturnSolution
        {
            bool ok = false;
            CartesianState postBurn;      // itki sonrası, Dünya merkezli J2000
            double alphaDeg = 0.0, speed = 0.0;
            int sign = 0;                 // +1 / −1 (açıklama yukarıda)
            Approach approach;            // Ay'a en yakın
            double returnPerigeeRadius = 0.0;   // dönüşte Dünya'ya en yakın (m, merkeze)
            double returnPerigeeJd = 0.0;
            int iterations = 0;
            double timeError = 0.0, distanceError = 0.0;   // s, m
        };

        FreeReturnSolution SolveFreeReturn(const NBodyPropagator& propagator, const FreeReturnTarget& target);
        // Verilen α, v için itki sonrası durum (yukarıdaki geometriyle).
        CartesianState FreeReturnState(const NBodyPropagator& propagator, const FreeReturnTarget& target, double alphaRad, double speed);
    }
}
