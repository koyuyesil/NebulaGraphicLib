#pragma once

// Rota öngörüsü: aracın itkisiz yolu, sahnedeki bütün çekici cisimlerle (N-cisim; Orbital/NBodyPropagator, fizik ve ray kademesiyle aynı
// kuvvet modeli). Harita görünümünde "Dünya'dan ayrılış → Ay'ın yanından geçiş → dönüş" çizgisidir. Tek cisimli konik (Orbital/OrbitPath)
// başka bir cismin yanından geçişi gösteremez; bu modül yalnız yol bir cismin etki küresine (Laplace; Bate–Mueller–White §7.4) girecekse
// sonuç verir. Cisimlerin konumu her örnekte o anın efemerisindendir: geçiş, cismin bugünkü değil geçiş anındaki yerindedir.
//
//  - Yapılmamış bir manevra varsa dürtüsel eşdeğeri anında eklenir (Curtis §6.2): yol planlanan yoldur.
//  - Ara değer (Position): Dormand–Prince adımlarının uçlarındaki konum, hız ve ivmeden beşinci derece Hermite (Hairer, Nørsett &
//    Wanner §II.6); çizgi bununla kameraya göre inceltilir. samples: etki küresi, en yakın an ve kadraj için seyrek örnekler.
//  - Eksenler eylemsizdir (J2000 ekvatoral); sahneye CelestialFrame::OrientationAt ile döndürülür.

#include "../Orbital/NBodyPropagator.h"
#include "../Scene/Scene.h"
#include "CelestialFrame.h"

#include <vector>

namespace Nebula
{
    struct ForecastImpulse
    {
        double time = -1.0;               // fizik saati (s); < 0: manevra yok
        double dv[3] = { 0, 0, 0 };       // eylemsiz, m/s
        bool burning = false;             // yanma sürüyor: time kalan yanmanın ortası, dv kalan itki
    };

    struct TrajectoryForecast
    {
        struct Sample
        {
            double time = 0.0;            // fizik saati (s)
            double r[3] = { 0, 0, 0 };    // merkeze göre, eylemsiz (m)
            double rel[3] = { 0, 0, 0 };  // yakınından geçilen cisme göre (m)
        };
        struct Knot                       // tümlev adımının ucu
        {
            double time = 0.0;
            double r[3] = {}, v[3] = {}, a[3] = {};   // araç, merkeze göre
            double b[3] = {}, bv[3] = {};             // yakınından geçilen cisim, merkeze göre
        };
        enum class Path { Craft, AroundBody, Body };
        enum class End { Horizon, Impact, Periapsis };

        bool valid = false;               // yol bir cismin etki küresine giriyor
        bool planned = false;             // yapılmamış manevrayı içeriyor
        double impulseTime = -1.0;
        bool burning = false;             // planlanan yanma sürüyor
        std::vector<Sample> samples;
        std::vector<Knot> knots;          // zamana göre sıralı; dürtüsel manevrada aynı anda iki uç
        size_t enter = 0, exit = 0;       // etki küresindeki örnek aralığı [enter, exit]
        EntityId center = InvalidEntity, body = InvalidEntity;
        int bodyIndex = -1;               // Ephemeris::Body
        double closestTime = 0.0, closestDistance = 0.0;   // s, m (cismin merkezine)
        bool closestPassed = false;       // en yakın an geride
        double bodyRadius = 0.0, centerRadius = 0.0;
        double bodyAtClosest[3] = { 0, 0, 0 };             // cismin o andaki yeri (merkeze göre, eylemsiz)
        End end = End::Horizon;
        double endTime = 0.0, endRadius = 0.0;             // Periapsis: dönüşteki yerberi; Impact: varış
        double returnPeriapsis = 0.0;     // m: merkeze dönüşte oskülatör yerberi yarıçapı (çarpmada da: yüzeyin altında); yalnız dönüyorsa
        bool returns = false;             // geçişten sonra yol merkeze dönüyor (yerberi ya da çarpma)
        double extent = 0.0;              // m: yolun merkeze en uzak noktası (kadraj için)

        // Yolun time anındaki noktası (knots aralığına kırpılır); i: aralık [knots[i-1], knots[i]].
        void Position(size_t i, double time, Path path, double out[3]) const;
        void Position(double time, Path path, double out[3]) const;
    };

    // Aracın merkeze göre eylemsiz durumu ve sahnedeki çekicilerle yayıcı (fizikle aynı kütleler ve basıklık); list[0] merkezdir.
    bool InertialState(const Scene& scene, const Entity& craft, double jd, Orbital::CartesianState& s);
    Orbital::NBodyPropagator ScenePropagator(const Scene& scene, const std::vector<CelestialFrame::Attractor>& list);

    // time: fizik saati. Yol hiçbir cismin etki küresine girmiyorsa valid = false.
    TrajectoryForecast ForecastTrajectory(const Scene& scene, const Entity& craft, double time, const ForecastImpulse& impulse = {}, double horizonDays = 15.0);

    // Öngörüyü saklar: itkisiz uçuşta yol değişmez, yeniden hesap ancak durum öngörüden saparsa (itki), plan değişirse ya da cisim geçilince.
    class TrajectoryForecaster
    {
    public:
        const TrajectoryForecast& Update(const Scene& scene, const Entity* craft, double time, const ForecastImpulse& impulse = {});
        const TrajectoryForecast& Current() const { return m_forecast; }
        void Reset() { *this = TrajectoryForecaster{}; }
        int Solves() const { return m_solves; }

    private:
        TrajectoryForecast m_forecast;
        EntityId m_craft = InvalidEntity;
        ForecastImpulse m_impulse;
        double m_time = -1.0, m_energy = 0.0;
        int m_solves = 0;
        int m_wait = 0;                   // itki sürerken kareler arası bekleme
    };
}
