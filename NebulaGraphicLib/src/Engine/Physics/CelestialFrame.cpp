#include "CelestialFrame.h"

#include "../Math/CelestialMath.h"
#include "../Orbital/Kepler.h"
#include "Ephemeris.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace CelestialFrame
    {
        namespace
        {
            constexpr double Pi = 3.14159265358979323846;
            constexpr double Deg = Pi / 180.0;
            constexpr double Epsilon = 23.43928 * Deg;   // J2000 ekliptik eğikliği (Ephemeris.h ile aynı)

            // Cisim sabit çerçevenin eksenleri (J2000 ekvatoral): x asal meridyen, y kutup, z = x × y yönünün tersi
            // (model kuralı: +Y kutup, +X asal meridyen, +Z 90° B).
            void BodyAxes(double poleRa, double poleDec, double W, double x[3], double y[3], double z[3])
            {
                const double a = poleRa * Deg, d = poleDec * Deg;
                const double pole[3] = { std::cos(d) * std::cos(a), std::cos(d) * std::sin(a), std::sin(d) };
                double node[3] = { -pole[1], pole[0], 0.0 };
                const double nl = std::hypot(node[0], node[1]);
                if (nl < 1e-9) { node[0] = 1.0; node[1] = 0.0; } else { node[0] /= nl; node[1] /= nl; }
                const double ny[3] = { pole[1] * node[2] - pole[2] * node[1], pole[2] * node[0] - pole[0] * node[2], pole[0] * node[1] - pole[1] * node[0] };
                const double w = W * Deg;
                for (int k = 0; k < 3; ++k)
                {
                    x[k] = std::cos(w) * node[k] + std::sin(w) * ny[k];
                    y[k] = pole[k];
                    z[k] = -(-std::sin(w) * node[k] + std::cos(w) * ny[k]);
                }
            }

            void Cross(const double a[3], const double b[3], double o[3])
            {
                o[0] = a[1] * b[2] - a[2] * b[1];
                o[1] = a[2] * b[0] - a[0] * b[2];
                o[2] = a[0] * b[1] - a[1] * b[0];
            }

            void Normalize(double v[3])
            {
                const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
                if (l > 0.0) for (int k = 0; k < 3; ++k) v[k] /= l;
            }

            // Ω = −Ṙ Rᵀ (R: eylemsiz → yerel); ω = (Ω₂₁, Ω₀₂, Ω₁₀).
            void OmegaAt(double jd, double lat, double lon, double omega[3])
            {
                constexpr double Delta = 60.0;   // s
                const Site p = MoonSite(jd + Delta / 86400.0, lat, lon), m = MoonSite(jd - Delta / 86400.0, lat, lon), c = MoonSite(jd, lat, lon);
                double W[9];
                for (int r = 0; r < 3; ++r)
                    for (int col = 0; col < 3; ++col)
                    {
                        double s = 0.0;
                        for (int k = 0; k < 3; ++k) s += (p.toLocal[r * 3 + k] - m.toLocal[r * 3 + k]) / (2.0 * Delta) * c.toLocal[col * 3 + k];
                        W[r * 3 + col] = -s;
                    }
                // Çarpık simetrik kısım (sayısal simetri hatası ortalanır).
                omega[0] = 0.5 * (W[2 * 3 + 1] - W[1 * 3 + 2]);
                omega[1] = 0.5 * (W[0 * 3 + 2] - W[2 * 3 + 0]);
                omega[2] = 0.5 * (W[1 * 3 + 0] - W[0 * 3 + 1]);
            }
        }

        Site MoonSite(double jd, double latitudeDeg, double longitudeDeg)
        {
            Site s;
            Ephemeris::MoonOrientation(jd, s.poleRaDeg, s.poleDecDeg, s.meridianDeg);
            // Yerel meridyenin Ay ekvator düğümünden açısı = W + λ (doğu boylamı).
            s.localAngleDeg = std::fmod(s.meridianDeg + longitudeDeg + 720.0, 360.0);
            CelestialMath::EquatorialToHorizon(s.poleRaDeg, s.poleDecDeg, latitudeDeg, s.localAngleDeg, s.toLocal);
            return s;
        }

        void MoonSiteRotation(double jd, double latitudeDeg, double longitudeDeg, double omega[3], double omegaDot[3])
        {
            OmegaAt(jd, latitudeDeg, longitudeDeg, omega);
            constexpr double Tau = 3600.0;   // s: ω yavaş değişir (periyodik terimler ≥ 27 gün)
            double wp[3], wm[3];
            OmegaAt(jd + Tau / 86400.0, latitudeDeg, longitudeDeg, wp);
            OmegaAt(jd - Tau / 86400.0, latitudeDeg, longitudeDeg, wm);
            for (int k = 0; k < 3; ++k) omegaDot[k] = (wp[k] - wm[k]) / (2.0 * Tau);
        }

        Geometry::Vec3 EulerFromColumns(const double cx[3], const double cy[3], const double cz[3])
        {
            // M = Rz(γ) Ry(β) Rx(α): M20 = −sin β, M21 = cos β sin α, M22 = cos β cos α, M10 = sin γ cos β, M00 = cos γ cos β
            const double beta = std::asin(std::clamp(-cx[2], -1.0, 1.0));
            const double alpha = std::atan2(cy[2], cz[2]), gamma = std::atan2(cx[1], cx[0]);
            return { float(alpha / Deg), float(beta / Deg), float(gamma / Deg) };
        }

        void Update(Scene& scene, double jd)
        {
            SceneEnvironment& env = scene.environment;
            if (!env.celestialFrame) return;
            const Entity* center = nullptr;
            for (const Entity& e : scene.Entities()) if (e.name == env.gravityFrame) { center = &e; break; }
            if (!center) return;
            const Geometry::DVec3 c = center->transform.position;
            const Site site = MoonSite(jd, env.siteLatitudeDeg, env.siteLongitudeDeg);
            auto local = [&](const double eq[3], double out[3]) { CelestialMath::Apply(site.toLocal, eq, out); };

            // Yıldızlar ve gök haritası
            env.starPoleRaDeg = float(site.poleRaDeg);
            env.starPoleDecDeg = float(site.poleDecDeg);
            env.starLatitudeDeg = float(env.siteLatitudeDeg);
            env.starLocalAngleDeg = float(site.localAngleDeg);
            {
                const double pole[3] = { 0.0, -std::sin(Epsilon), std::cos(Epsilon) };
                local(pole, env.orbitPlaneNormal);
            }
            // Güneş yönü: motorun azimutu +Z'den +X'e (PbrRenderer), yükseklik ufuktan.
            {
                double eq[3], d[3];
                Ephemeris::MoonCentric(Ephemeris::Body::Sun, jd, eq);
                local(eq, d);
                Normalize(d);
                env.sunAzimuthDeg = float(std::atan2(d[0], d[2]) / Deg);
                env.sunElevationDeg = float(std::asin(std::clamp(d[1], -1.0, 1.0)) / Deg);
            }
            MoonSiteRotation(jd, env.siteLatitudeDeg, env.siteLongitudeDeg, env.frameOmega, env.frameOmegaDot);

            for (Entity& e : scene.Entities())
            {
                if (!e.celestial) continue;
                const CelestialBodyComponent& cb = *e.celestial;
                double eq[3], x[3], y[3], z[3];
                if (cb.body >= 0 && cb.body < static_cast<int>(Ephemeris::Body::Count))
                {
                    const auto body = static_cast<Ephemeris::Body>(cb.body);
                    if (body == Ephemeris::Body::Moon) continue;   // merkez cisim
                    const Ephemeris::BodyInfo& info = Ephemeris::Info(body);
                    Ephemeris::MoonCentric(body, jd, eq);
                    BodyAxes(info.poleRa, info.poleDec, info.w0 + info.wRate * (jd - Ephemeris::JulianDateJ2000), x, y, z);
                }
                else
                {
                    // Yapay uydu: ana cismin konumu + Kepler yörüngesi (J2000 ekvatoral).
                    const auto parent = static_cast<Ephemeris::Body>(std::clamp(cb.parent, 0, static_cast<int>(Ephemeris::Body::Count) - 1));
                    const double mu = Ephemeris::Info(parent).gm;
                    Kepler::Elements el;
                    el.a = cb.semiMajorAxis; el.e = cb.eccentricity; el.inclinationDeg = cb.inclinationDeg;
                    el.raanDeg = cb.raanDeg; el.argPeriapsisDeg = cb.argPeriapsisDeg; el.meanAnomalyDeg = cb.meanAnomalyDeg;
                    if (el.a <= 0.0) continue;
                    Kepler::State s = Kepler::FromElements(mu, el);
                    Kepler::Propagate(mu, s, (jd - env.epochJd) * 86400.0, s);
                    double p[3] = { 0.0, 0.0, 0.0 };
                    if (parent != Ephemeris::Body::Moon) Ephemeris::MoonCentric(parent, jd, p);
                    for (int k = 0; k < 3; ++k) eq[k] = p[k] + s.r[k];
                    // LVLH: X hız yönü (yörünge düzleminde, radyale dik), Y radyal, Z yörünge normali.
                    for (int k = 0; k < 3; ++k) y[k] = s.r[k];
                    Normalize(y);
                    Cross(s.r, s.v, z);
                    Normalize(z);
                    Cross(y, z, x);
                }
                double pl[3], xl[3], yl[3], zl[3];
                local(eq, pl);
                local(x, xl); local(y, yl); local(z, zl);
                e.transform.position = Geometry::DVec3{ c.x + pl[0], c.y + pl[1], c.z + pl[2] };
                e.transform.rotationDeg = EulerFromColumns(xl, yl, zl);
                if (e.rigidBody && e.rigidBody->kinematic)
                {
                    for (double& v : e.rigidBody->velocity) v = 0.0;   // konum her karede efemeristen konur
                }
            }
        }
    }
}
