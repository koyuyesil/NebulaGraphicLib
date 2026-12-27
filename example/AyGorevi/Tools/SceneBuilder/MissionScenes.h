#pragma once

// Geliştirici aracı: görev sahnelerinin İLK sürümünü hesaplar (yörünge çözümü elle yazılamaz). Düzenleyiciye ve oyuna
// bağlanmaz. Sahnenin aslı Scenes/**/*.nscene dosyasıdır; araç var olan dosyanın üzerine yalnız --force ile yazar.
//
// Tarihî görev bölümlerinin sahneleri (içerik). Tarih ve olaylar görev paketinden (Missions/<Görev>/mission.json), başlangıç
// durumları fizikle hedeflenir (Engine/Orbital/FlybyTargeter, NBodyPropagator); uçuş verisi (SPK/CSV) kullanılmaz.

#include "Engine/Orbital/FlybyTargeter.h"
#include "Engine/Scene/Scene.h"

namespace NebulaApp
{
    enum class ArtemisSection { Launch, Orbit, Tli, Flyby, Return };

    // Artemis II serbest dönüş yörüngesi (NASA olay zamanlarıyla hedeflenmiş): TLI yerberi anı, itki sonrası durum, Ay'a en
    // yakın geçiş. Paket okunamazsa ok = false.
    struct ArtemisTrajectory
    {
        bool ok = false;
        Nebula::Orbital::FreeReturnTarget target;
        Nebula::Orbital::FreeReturnSolution solution;
        double heoPerigeeSpeed = 0.0;   // TLI öncesi yüksek Dünya yörüngesi (185 × 70 000 km) yerberi hızı
    };
    // Bölümlerin kuvvet modeli: JPL DE440 konumları ve Dünya'nın J2'si. Planlama (yayıcı) ve sahne (fizik) aynı modeli kullanır.
    constexpr const char* ArtemisEphemeris = "Assets/Ephemerides/de440_1968_2040.neph";
    Nebula::Orbital::NBodyPropagator ArtemisPropagator();
    void ApplyArtemisModel(Nebula::Scene& scene);
    ArtemisTrajectory SolveArtemisTrajectory(const std::string& missionPath = "Missions/ArtemisII/mission.json");

    // Ay geçişi bölümünün başlangıç sapması: TLI hızında bu kadar eksik yanma (m/s, yerberide ileri yönde). Bölüm, Ay'a 10 saat
    // kala bu sapmalı yörüngede başlar; uçuş bilgisayarı (ya da oyuncu) düzeltme yanmasıyla Ay yüzeyinden
    // 6 544 km irtifada geçen ve Dünya'ya dönen yola girer. Sapma kurgudur: gerçek uçuşta ayrılış yanması çok isabetliydi.
    constexpr double ArtemisFlybyDispersion = 0.6;
    constexpr double ArtemisFlybyLeadHours = 10.0;

    // Kalkış bölümünün hedefi (NASA/IAC 2026 uçuş sonrası raporu, IAC-26 111000): MECO'dan sonraki ilk yörünge
    // 15,07 × 1 199,2 deniz mili (27,9 × 2 220,9 km). Kesme yüksekliği güdümün tasarım değeridir (kaynakta yok).
    constexpr double ArtemisInsertionPerigee = 27.91e3, ArtemisInsertionApogee = 2220.9e3, ArtemisCutoffAltitude = 160e3;

    // Bölümler arası durum aktarımı: kalkış bölümü oyun fiziğiyle (otonom tırmanma) çekirdek kat ayrılmasına dek uçurulur;
    // Orion + ICPS'in Dünya merkezli eylemsiz durumu, anı ve yakıtları yörünge bölümünün başlangıcıdır.
    struct ArtemisInsertion
    {
        bool ok = false;
        double jd = 0.0;                      // çekirdek ayrılması anı
        double missionTime = 0.0;             // s: kalkıştan
        Nebula::Orbital::CartesianState state;   // J2000, Dünya merkezli
        double orionFuel = 0.0, icpsFuel = 0.0;
    };
    ArtemisInsertion SimulateArtemisLaunch();

    // Yörünge bölümü: ICPS yerberi yükseltme (yerötede, 185 km'ye) ve yeröte yükseltme (yerberide, 70 000 km'ye) yanmaları,
    // ardından Orion'un ICPS'ten ayrılması (NASA SLS Reference Guide: yüksek Dünya yörüngesi 185 × 70 000 km).
    constexpr double ArtemisHeoPerigee = 185e3, ArtemisHeoApogee = 70000e3;

    // Dönüş bölümü: giriş arayüzünde (121,9 km) hedef uçuş yolu açısı ve bölüm başındaki sapma. NASA resmî açıyı
    // yayımlamadı; hedef tasarım değeridir (Apollo ay dönüşü koridoru −5,3°…−7,4° içinde, Apollo 11: −6,48°).
    constexpr double ArtemisEntryFpaDeg = -6.0, ArtemisReturnStartFpaDeg = -6.9, ArtemisEntryCorridorDeg = 0.4;
    struct ArtemisReturnState
    {
        bool ok = false;
        double jdInterface = 0.0;               // düzeltilmiş yolun EI anı (N-cisim)
        double jdStart = 0.0;                   // bölüm başı: EI − 5 sa 10 dk (RTC-3'e 10 dk)
        Nebula::Orbital::CartesianState start;  // J2000, Dünya merkezli
    };
    ArtemisReturnState SolveArtemisReturn();

    void BuildArtemisScene(Nebula::Scene& scene, ArtemisSection section);

    // Gökyüzü doğrulama sahnesi (görsel test): Dünya yüzeyinde gözlemci, atmosfer, Güneş, Ay, gezegenler, yıldızlar ve
    // Samanyolu; dönen gök çerçevesi. Yer ve an yakalama senaryosunda değiştirilir (Runtime/Capture/SkyTelemetry.h).
    // Varsayılan: Ankara, 2026-12-20 18:00 UTC.
    void BuildSkyValidationScene(Nebula::Scene& scene);

    // ISS savunması (kurgu oyun bölümü, Engine/Combat): 420 km dairesel yörüngede ISS (kinematik, Kepler), 400 m gerisinde oyuncunun
    // "Muhafız" devriye aracı (dört silah) ve etkin olmayan düşman şablonları (avcı uydu, kamikaze dron). Dalgalar
    // Missions/IssSavunma/dalgalar.json'dan (Runtime/Combat/EncounterDirector).
    // Bölümler aynı kadroyu kullanır (istasyonlar, uydular, düşman ve refakatçi şablonları); görev kuralları ve başlangıç değişir.
    enum class DefenseSection { Defense, Patrol, Endless };
    void BuildIssDefenseScene(Nebula::Scene& scene, DefenseSection section = DefenseSection::Defense);

    // Ana menü arka planı: Güneş merkezli gök çerçevesi, gezegenler şematik boyutta (Scenes/GunesSistemi.nscene).
    void BuildSolarSystemScene(Nebula::Scene& scene);
}
