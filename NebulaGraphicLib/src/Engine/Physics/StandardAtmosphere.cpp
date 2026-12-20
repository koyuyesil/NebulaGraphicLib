#include "StandardAtmosphere.h"

#include "CelestialFrame.h"
#include "Ephemeris.h"
#include "../Math/Geodesy.h"

#include <cmath>

namespace Nebula
{
    namespace
    {
        // U.S. Standard Atmosphere 1976, Tablo 4 ve Denk. 18, 23, 33a/b, 42, 50.
        constexpr double Rstar = 8314.32;        // J/(kmol·K)
        constexpr double M0 = 28.9644;           // kg/kmol
        constexpr double G0 = 9.80665;           // m/s²
        constexpr double R0 = 6356766.0;         // m: jeopotansiyel yükseklik için Dünya yarıçapı
        constexpr double Gamma = 1.4;
        constexpr double Hb[8] = { 0.0, 11000.0, 20000.0, 32000.0, 47000.0, 51000.0, 71000.0, 84852.0 };   // m′
        constexpr double Lb[7] = { -0.0065, 0.0, 0.001, 0.0028, 0.0, -0.0028, -0.002 };                    // K/m′

        struct Layers
        {
            double T[8], P[8];
            Layers()
            {
                T[0] = 288.15; P[0] = StandardAtmosphere::SeaLevelPressure;
                for (int i = 0; i < 7; ++i)
                {
                    const double dH = Hb[i + 1] - Hb[i];
                    T[i + 1] = T[i] + Lb[i] * dH;
                    P[i + 1] = Lb[i] != 0.0 ? P[i] * std::pow(T[i] / T[i + 1], G0 * M0 / (Rstar * Lb[i]))
                                            : P[i] * std::exp(-G0 * M0 * dH / (Rstar * T[i]));
                }
            }
        };
        const Layers& Base() { static const Layers l; return l; }

        // 86 km üstü yoğunluk (kg/m³): Curtis Ek D.41 (U.S. Standard Atmosphere 1976 tablosu).
        constexpr double TableH[] = { 90e3, 100e3, 110e3, 120e3, 130e3, 140e3, 150e3, 180e3, 200e3, 250e3, 300e3, 350e3, 400e3,
            450e3, 500e3, 600e3, 700e3, 800e3, 900e3, 1000e3 };
        constexpr double TableRho[] = { 3.416e-6, 5.606e-7, 9.708e-8, 2.222e-8, 8.152e-9, 3.831e-9, 2.076e-9, 5.194e-10,
            2.541e-10, 6.073e-11, 1.916e-11, 7.014e-12, 2.803e-12, 1.184e-12, 5.215e-13, 1.137e-13, 3.070e-14, 1.136e-14,
            5.759e-15, 3.561e-15 };
        constexpr int TableN = sizeof(TableH) / sizeof(TableH[0]);

        StandardAtmosphere::Properties Lower(double h)
        {
            const Layers& l = Base();
            const double H = R0 * h / (R0 + h);
            int i = 0;
            while (i < 6 && H >= Hb[i + 1]) ++i;
            StandardAtmosphere::Properties p;
            p.temperature = l.T[i] + Lb[i] * (H - Hb[i]);
            p.pressure = Lb[i] != 0.0 ? l.P[i] * std::pow(l.T[i] / p.temperature, G0 * M0 / (Rstar * Lb[i]))
                                      : l.P[i] * std::exp(-G0 * M0 * (H - Hb[i]) / (Rstar * l.T[i]));
            p.density = p.pressure * M0 / (Rstar * p.temperature);
            p.speedOfSound = std::sqrt(Gamma * Rstar * p.temperature / M0);
            return p;
        }

        double Norm(const double a[3]) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }
    }

    namespace StandardAtmosphere
    {
        Properties At(double h)
        {
            constexpr double Top = 86000.0;
            if (h < 0.0) h = 0.0;
            if (h <= Top) return Lower(h);
            Properties p;
            if (h > TableH[TableN - 1]) return p;
            const Properties top = Lower(Top);
            // Üstel ara değerleme: ln ρ komşu noktalar arasında doğrusal (86 km noktası katmanlı modelden).
            double h0 = Top, r0 = top.density, h1 = TableH[0], r1 = TableRho[0];
            for (int i = 0; i + 1 < TableN && h > TableH[i]; ++i) { h0 = TableH[i]; r0 = TableRho[i]; h1 = TableH[i + 1]; r1 = TableRho[i + 1]; }
            p.density = r0 * std::exp(std::log(r1 / r0) * (h - h0) / (h1 - h0));
            p.temperature = top.temperature;
            p.pressure = top.pressure * p.density / top.density;
            p.speedOfSound = top.speedOfSound;
            return p;
        }
    }

    namespace Aerodynamics
    {
        AirData Air(const Scene& scene, const Entity& e, double time)
        {
            AirData out;
            const SceneEnvironment& env = scene.environment;
            const Entity* center = env.celestialFrame ? CelestialFrame::FindCenter(scene) : nullptr;
            if (!center || !center->atmosphere || env.frameBody != static_cast<int>(Ephemeris::Body::Earth)) return out;
            const double jd = CelestialFrame::JulianDate(env, time);
            // Kutup yönü sahne eksenlerinde: J2000'deki kutup (IAU) → sahne (toLocal).
            double ra = 0.0, dec = 0.0, w = 0.0;
            Ephemeris::Orientation(Ephemeris::Body::Earth, jd, ra, dec, w);
            constexpr double Deg = 3.14159265358979323846 / 180.0;
            const double pi[3] = { std::cos(dec * Deg) * std::cos(ra * Deg), std::cos(dec * Deg) * std::sin(ra * Deg), std::sin(dec * Deg) };
            const CelestialFrame::FrameState f = CelestialFrame::OrientationAt(env, jd);
            double pole[3];
            for (int i = 0; i < 3; ++i) pole[i] = f.toLocal[i * 3] * pi[0] + f.toLocal[i * 3 + 1] * pi[1] + f.toLocal[i * 3 + 2] * pi[2];
            const double r[3] = { e.transform.position.x - center->transform.position.x, e.transform.position.y - center->transform.position.y,
                e.transform.position.z - center->transform.position.z };
            const double rn = Norm(r);
            if (rn <= 0.0) return out;
            const double s = (r[0] * pole[0] + r[1] * pole[1] + r[2] * pole[2]) / rn;   // sin φ (jeosentrik)
            // Jeodezik yükseklik (elipsoit normali boyunca; Geodesy::FromCartesian).
            const double a = center->atmosphere->equatorialRadius, b = center->atmosphere->polarRadius;
            out.altitude = Geodesy::FromCartesian(r, pole, a, b).height;
            out.geocentricLatitudeDeg = std::asin(std::fmax(-1.0, std::fmin(1.0, s))) / Deg;
            const StandardAtmosphere::Properties p = StandardAtmosphere::At(out.altitude);
            if (p.density <= 0.0) return out;
            out.pressure = p.pressure;
            out.density = p.density;
            out.speedOfSound = p.speedOfSound;
            double v[3] = { 0, 0, 0 };
            if (e.rigidBody)
                for (int k = 0; k < 3; ++k) v[k] = e.rigidBody->velocity[k] - (center->rigidBody ? center->rigidBody->velocity[k] : 0.0);
            if (!env.frameRotating)
            {
                // Dönmeyen çerçeve: hava ω × r hızıyla döner (ω = kutup × dönme hızı, IAU W hızı).
                const double omega = Ephemeris::Info(Ephemeris::Body::Earth).wRate * Deg / 86400.0;
                const double wv[3] = { pole[0] * omega, pole[1] * omega, pole[2] * omega };
                v[0] -= wv[1] * r[2] - wv[2] * r[1];
                v[1] -= wv[2] * r[0] - wv[0] * r[2];
                v[2] -= wv[0] * r[1] - wv[1] * r[0];
            }
            for (int k = 0; k < 3; ++k) out.airVelocity[k] = v[k];
            out.airspeed = Norm(v);
            out.mach = out.airspeed / out.speedOfSound;
            out.dynamicPressure = 0.5 * out.density * out.airspeed * out.airspeed;
            out.valid = true;
            return out;
        }

        void Drag(const AirData& air, double cdA, double out[3])
        {
            for (int k = 0; k < 3; ++k) out[k] = 0.0;
            if (!air.valid || cdA <= 0.0) return;
            const double f = -0.5 * air.density * air.airspeed * cdA;
            for (int k = 0; k < 3; ++k) out[k] = f * air.airVelocity[k];
        }
    }
}
