#pragma once

// Zaman hızlandırma (motor; oyuncu, düzenleyici ve betikler aynı sınıfı kullanır).
//
//  - Fiziksel kademeler (1×–100×): adım boyu h değişmez, kare başına daha çok adım atılır. Sonuç 1×'teki ile aynıdır
//    (belirlenimci; kare başına örneklenen girdi dışında). Kare başına gerçek süre bütçesi aşılırsa oynatma yavaşlar,
//    yörünge değişmez; gerçekleşen hız ayrıca gösterilir.
//  - Ray kademeleri (1000×–100 000×): itkisiz araçlar sabit adımlı fizik yerine doğrudan yörünge çözümüyle ilerler.
//    Tek çekici varsa kesin Kepler çözümü (Curtis §3.7); birden çok çekici ya da J2 varsa N-cisim denklemi uyarlamalı
//    adımlı Dormand–Prince 5(4) ile tümlenir (Orbital/NBodyPropagator). Kuvvet modeli fizikle aynıdır (gelgit ve J2
//    dahil); yalnız araçların birbirini çekmesi yoktur. 1× benzetimle farkı `j2` testinde ölçülür. Gök çerçevesi dönüyorsa
//    durum, IAU dönme modelinin tam dönüşümüyle eylemsiz eksenlere çevrilir: v_eylemsiz = v + ω × r, ilerletilir, yeni
//    anın eksenlerine geri çevrilir.
//  - Yüzeyde duran (kalıcı temastaki, hızı ~0) araçlar dönen çerçevede yerinde kalır (cisimle birlikte döner).
//  - Ray kademesinden çıkış (ve girişin reddi): itki, düzgün yerçekimi alanı, hava direnci, uçuşta olup az sonra yüzeye yakın
//    geçecek yörünge (etkin cisme göre yeriberi < arazinin üst sınırı + minAltitude ve oraya varışa minTimeToSurface'ten az var),
//    hareketli kinematik cisim. Çıkışta kademe en yüksek fiziksel kademeye iner.

#include "../Scene/Scene.h"

#include <string>

namespace Nebula
{
    class PhysicsWorld;

    class TimeWarp
    {
    public:
        static constexpr int LevelCount = 9;
        static constexpr double Levels[LevelCount] = { 1.0, 2.0, 5.0, 10.0, 50.0, 100.0, 1000.0, 10000.0, 100000.0 };
        static constexpr int FirstRailsLevel = 6;

        int Level() const { return m_level; }
        double Rate() const { return Levels[m_level]; }
        bool OnRails() const { return m_level >= FirstRailsLevel; }
        // Son karede gerçekleşen hız (simülasyon saniyesi / gerçek saniye; bütçe aşılırsa istenenin altında).
        double EffectiveRate() const { return m_effectiveRate; }
        // Kademe düşürme ya da reddin nedeni (boş: yok). Bir sonraki kademe değişikliğine kadar kalır.
        const std::string& Notice() const { return m_notice; }

        void Increase(const Scene& scene, const PhysicsWorld& physics);
        // why: otomatik düşürmede göstergeye yazılan neden (ör. yaklaşan yanma).
        void Decrease(const char* why = nullptr);
        void Reset();

        // Bir kare: fiziksel kademede PhysicsWorld::Update, ray kademesinde yörünge çözümü. Atılan fizik adımı sayısı.
        int Advance(Scene& scene, PhysicsWorld& physics, double frameSeconds);

        // Ray kademesine izin var mı? Değilse reason doldurulur.
        bool RailsAllowed(const Scene& scene, const PhysicsWorld& physics, std::string* reason) const;

        // Gerçek süre bütçesi (fiziksel kademelerde kare başına adım süresi sınırı).
        double wallBudget = 0.040;
        // Ray kademesinde yeriberinin arazinin üst sınırından en az yüksekliği (m).
        double minAltitude = 10000.0;
        // Yüzeye inen yolda ray kademesinin bırakıldığı en geç an (s, varıştan önce).
        double minTimeToSurface = 600.0;

    private:
        bool AdvanceRails(Scene& scene, PhysicsWorld& physics, double seconds);

        static constexpr double MaxFrameSeconds = 0.1;   // takılan karede ilerletilen en uzun gerçek süre
        int m_level = 0;
        double m_effectiveRate = 1.0;
        std::string m_notice;
    };
}
