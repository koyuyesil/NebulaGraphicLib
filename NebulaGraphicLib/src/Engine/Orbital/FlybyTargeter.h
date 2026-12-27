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
        // Verilen yönde (dir, birim) itkiyle bir cismin yanından geçiş: araç state anındaki hızına dir·Δv ekleyince body'ye en yakın
        // yaklaşması signedDistance olur (m, merkezine; işaret: body'ye göre açısal momentumun body'nin yörünge normali yönündeki
        // bileşeni, SolveFreeReturn ile aynı). Cismin konumu varış anındaki efemeristen gelir (NBodyPropagator). Tek bilinmeyenli
        // atış yöntemi: guess ≥ 0 ise onun çevresinden kesen (secant) yöntemiyle, olmazsa taramayla kuşatıp ikiye bölmeyle
        // (Press ve ark., Numerical Recipes §9.1–9.2).
        struct FlybyImpulse
        {
            bool ok = false;
            double dv = 0.0;              // m/s
            Approach approach;            // body'ye en yakın
        };
        FlybyImpulse SolveFlybyImpulse(const NBodyPropagator& propagator, double jd, const CartesianState& state, const double dir[3],
            Ephemeris::Body body, double centerGm, double signedDistance, double guess = -1.0);
        // İtkisiz yolun body'ye en yakın geçişi ve işaretli uzaklığı; kalkıştaki yakınlaşmalar (cismin uzaklığının yarısından
        // uzak yerel en küçükler) atlanır.
        bool FlybyDistance(const NBodyPropagator& propagator, double jd, const CartesianState& state, Ephemeris::Body body, double days,
            Approach& approach, double& signedDistance);

        // Yol düzeltmesi (iki hedef): itkiden sonra body'ye en yakın uzaklık closestDistance, ardından merkeze dönüşte yerberi yarıçapı
        // returnPeriapsis olur. Bilinmeyenler itkinin body'ye göre hareket düzlemindeki iki bileşenidir (hıza dik ve hız yönünde);
        // diferansiyel düzeltme: Newton + sonlu fark Jacobi (Vallado §12.4; Betts 2010 §1.2). Yerberi, dönüşte merkeze yeterince
        // yaklaşınca (body'nin uzaklığının 0,15'i) oskülatör konikten; bilinmeyeni düzgün tutmak için açısal momentum işaretiyle ölçülür
        // (dönüş body'nin dolanım yönünde). guess: önceki çözüm (3 bileşen) ya da boş.
        struct FlybyReturn
        {
            bool ok = false;
            double dv[3] = { 0, 0, 0 };   // eylemsiz, m/s
            Approach approach;
            double returnPeriapsis = 0.0; // m, merkeze
            double returnJd = 0.0;        // yerberiden önceki son örnek (yaklaşık dönüş anı)
        };
        FlybyReturn SolveFlybyReturn(const NBodyPropagator& propagator, double jd, const CartesianState& state, Ephemeris::Body body, double centerGm,
            double closestDistance, double returnPeriapsis, const double* guess = nullptr);
        // Oskülatör koniğin yerberi yarıçapı (Curtis §2.6).
        double PeriapsisRadius(const CartesianState& state, double gm);

        // Verilen α, v için itki sonrası durum (yukarıdaki geometriyle).
        CartesianState FreeReturnState(const NBodyPropagator& propagator, const FreeReturnTarget& target, double alphaRad, double speed);
    }
}
