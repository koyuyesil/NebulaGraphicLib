#pragma once

// Bölüm devri (açık dünya geçişi): tek sahne. Oynanan sahne olduğu gibi sürer (araç, 3B modelleri, ayrılmış katlar,
// enkaz, saat); sonraki bölümün sahne dosyasından yalnız içerik alınır:
//  - Canlı sahnede adı olmayan varlıklar eklenir: yörüngedeki konuklar (iki cisim Kepler yayılımıyla canlı ana), eklentiler
//    (güneş paneli kanatları; açılma anı görev saatinde aynı kalacak biçimde kaydırılır), itici alevleri, işaretler.
//  - Aynı adlı varlıkta (oyuncunun aracı) model ve durum canlıdan kalır; bölümün betiği ve otonom programları (tırmanma,
//    apsis manevraları, giriş) ile araç ölçüleri ve RCS değerleri sonrakinden alınır; aynı adlı
//    alevler sırayla (ad + kaçıncı oluş) eşlenir, RCS birleşik sahnedeki iticilerden yeniden bağlanır.
//  - Saat sürer: çağırıcı fizik saatini liveTime'da bırakır (PhysicsWorld::SetTime).
// İki sahne de gök çerçeveli ve aynı merkez cisimli olmalıdır; değilse devir yapılmaz (normal yükleme).
// Sonuç next'e yazılır (birleşik sahne).

#include "../../Engine/Scene/Scene.h"

namespace NebulaApp
{
    struct HandoffResult
    {
        bool ok = false;
        // Canlı eksenlerden sonuç sahnesinin eksenlerine dönüş (tek sahnede birim): kameranın bakış yönü için.
        double rotation[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
        double shift = 0.0;   // s: yeni sahnenin zamanlı içeriğine eklenen (t_yeni = t_dosya + shift)
    };

    // live: oynanan sahne, liveTime: fizik saati; next: sonraki bölümün yüklenmiş sahnesi (yerinde değiştirilir).
    HandoffResult HandoffScene(const Nebula::Scene& live, double liveTime, Nebula::Scene& next);
}
