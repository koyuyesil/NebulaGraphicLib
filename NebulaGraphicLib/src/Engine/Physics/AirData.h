#pragma once

// Hava verisi yapısı (StandardAtmosphere.h: Aerodynamics::Air doldurur; Scene.h VehicleComponent saklar).

namespace Nebula
{
    // Aracın hava verisi: merkez cismin atmosferi (yalnız Dünya: U.S. Standard Atmosphere 1976) ve cismin elipsoidine
    // göre yükseklik. Hava cisimle birlikte döner (rüzgâr yok; Vallado, "Fundamentals of Astrodynamics" 4. bs., §8.6.2):
    // dönen çerçevede havaya göreli hız sahne hızıdır, dönmeyende v − ω × r.
    struct AirData
    {
        bool valid = false;            // merkez cismin atmosferi var ve araç 1000 km'nin altında
        double altitude = 0.0;         // m: |r| − elipsoit yarıçapı (jeosentrik enlemde); geodezik yükseklikten farkı
                                       // h·δ²/2 mertebesinde (δ ≤ e²/2 ≈ 0,0034 rad: normal ile yarıçap arası açı): 200 km'de ~1 m
        double geocentricLatitudeDeg = 0.0;
        double pressure = 0.0, density = 0.0, speedOfSound = 0.0;
        double airVelocity[3] = { 0, 0, 0 };   // aracın havaya göre hızı (sahne ekseni, m/s)
        double airspeed = 0.0, mach = 0.0;
        double dynamicPressure = 0.0;  // q = ½ ρ V² (Pa)
    };
}
