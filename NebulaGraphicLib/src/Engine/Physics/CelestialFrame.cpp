#include "CelestialFrame.h"

#include "../Math/CelestialMath.h"
#include "../Orbital/Kepler.h"
#include "../Orbital/SatelliteEphemeris.h"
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
                // Q düğümü RA = α₀ + 90° (IAU WGCCRE; kutup tam ICRF kutbunda da: CelestialMath::EquatorialToHorizon).
                const double node[3] = { -std::sin(a), std::cos(a), 0.0 };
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
            void OmegaAt(int body, double jd, double lat, double lon, double omega[3])
            {
                constexpr double Delta = 60.0;   // s
                const Site p = BodySite(body, jd + Delta / 86400.0, lat, lon), m = BodySite(body, jd - Delta / 86400.0, lat, lon),
                    c = BodySite(body, jd, lat, lon);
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
            return BodySite(static_cast<int>(Ephemeris::Body::Moon), jd, latitudeDeg, longitudeDeg);
        }

        Site BodySite(int body, double jd, double latitudeDeg, double longitudeDeg)
        {
            Site s;
            Ephemeris::Orientation(static_cast<Ephemeris::Body>(body), jd, s.poleRaDeg, s.poleDecDeg, s.meridianDeg);
            // Yerel meridyenin cisim ekvator düğümünden açısı = W + λ (doğu boylamı).
            s.localAngleDeg = std::fmod(s.meridianDeg + longitudeDeg + 720.0, 360.0);
            CelestialMath::EquatorialToHorizon(s.poleRaDeg, s.poleDecDeg, latitudeDeg, s.localAngleDeg, s.toLocal);
            return s;
        }

        void MoonSiteRotation(double jd, double latitudeDeg, double longitudeDeg, double omega[3], double omegaDot[3])
        {
            BodySiteRotation(static_cast<int>(Ephemeris::Body::Moon), jd, latitudeDeg, longitudeDeg, omega, omegaDot);
        }

        void BodySiteRotation(int body, double jd, double latitudeDeg, double longitudeDeg, double omega[3], double omegaDot[3])
        {
            OmegaAt(body, jd, latitudeDeg, longitudeDeg, omega);
            constexpr double Tau = 3600.0;   // s: ω yavaş değişir (Ay: periyodik terimler ≥ 27 gün; Dünya: sabit hız)
            double wp[3], wm[3];
            OmegaAt(body, jd + Tau / 86400.0, latitudeDeg, longitudeDeg, wp);
            OmegaAt(body, jd - Tau / 86400.0, latitudeDeg, longitudeDeg, wm);
            for (int k = 0; k < 3; ++k) omegaDot[k] = (wp[k] - wm[k]) / (2.0 * Tau);
        }

        Site FrameSite(const SceneEnvironment& env, double jd)
        {
            return BodySite(env.frameBody, env.frameRotating ? jd : env.epochJd, env.siteLatitudeDeg, env.siteLongitudeDeg);
        }

        void FrameRotation(const SceneEnvironment& env, double jd, double omega[3], double omegaDot[3])
        {
            if (!env.frameRotating)
            {
                for (int k = 0; k < 3; ++k) omega[k] = omegaDot[k] = 0.0;
                return;
            }
            BodySiteRotation(env.frameBody, jd, env.siteLatitudeDeg, env.siteLongitudeDeg, omega, omegaDot);
        }

        Geometry::Vec3 EulerFromColumns(const double cx[3], const double cy[3], const double cz[3])
        {
            // M = Rz(γ) Ry(β) Rx(α): M20 = −sin β, M21 = cos β sin α, M22 = cos β cos α, M10 = sin γ cos β, M00 = cos γ cos β
            const double beta = std::asin(std::clamp(-cx[2], -1.0, 1.0));
            const double alpha = std::atan2(cy[2], cz[2]), gamma = std::atan2(cx[1], cx[0]);
            return { float(alpha / Deg), float(beta / Deg), float(gamma / Deg) };
        }

        const Entity* FindCenter(const Scene& scene)
        {
            const std::string& name = scene.environment.gravityFrame;
            if (name.empty()) return nullptr;
            for (const Entity& e : scene.Entities())
                if (e.active && e.name == name && e.rigidBody && e.rigidBody->mass > 0.0) return &e;
            return nullptr;
        }

        double SurfaceRadius(const Entity& center)
        {
            if (!center.collider) return 0.0;
            const Geometry::Vec3& s = center.transform.scale;
            return double(center.collider->radius) * std::max({ std::fabs(s.x), std::fabs(s.y), std::fabs(s.z) });
        }

        double SurfaceBound(const Entity& center)
        {
            if (!center.collider) return 0.0;
            const ColliderComponent& c = *center.collider;
            if (!c.reliefMap.empty()) return std::max(c.reliefBase + 65535.0 * c.reliefScale, SurfaceRadius(center));
            return SurfaceRadius(center);
        }

        FrameState OrientationAt(const SceneEnvironment& env, double jd)
        {
            FrameState f;
            if (!env.celestialFrame)
            {
                for (int k = 0; k < 3; ++k) f.omega[k] = env.frameOmega[k];
                return f;
            }
            const Site site = FrameSite(env, jd);
            std::copy(site.toLocal, site.toLocal + 9, f.toLocal);
            return f;
        }

        FrameState FrameAt(const SceneEnvironment& env, double jd)
        {
            FrameState f = OrientationAt(env, jd);
            if (env.celestialFrame)
            {
                double omegaDot[3];
                FrameRotation(env, jd, f.omega, omegaDot);
            }
            return f;
        }

        void LocalToInertial(const FrameState& f, const double r[3], const double v[3], double ri[3], double vi[3])
        {
            double wr[3], vv[3];
            Cross(f.omega, r, wr);
            for (int k = 0; k < 3; ++k) vv[k] = v[k] + wr[k];
            for (int k = 0; k < 3; ++k)
            {
                ri[k] = f.toLocal[k] * r[0] + f.toLocal[3 + k] * r[1] + f.toLocal[6 + k] * r[2];
                vi[k] = f.toLocal[k] * vv[0] + f.toLocal[3 + k] * vv[1] + f.toLocal[6 + k] * vv[2];
            }
        }

        void InertialToLocal(const FrameState& f, const double ri[3], const double vi[3], double r[3], double v[3])
        {
            CelestialMath::Apply(f.toLocal, ri, r);
            CelestialMath::Apply(f.toLocal, vi, v);
            double wr[3];
            Cross(f.omega, r, wr);
            for (int k = 0; k < 3; ++k) v[k] -= wr[k];
        }

        bool CelestialLocal(const SceneEnvironment& env, const CelestialBodyComponent& cb, double jd, double pos[3], double x[3], double y[3], double z[3])
        {
            double eq[3], bx[3], by[3], bz[3];
            const auto center = static_cast<Ephemeris::Body>(std::clamp(env.frameBody, 0, static_cast<int>(Ephemeris::Body::Count) - 1));
            if (cb.body >= 0 && cb.body < static_cast<int>(Ephemeris::Body::Count))
            {
                const auto body = static_cast<Ephemeris::Body>(cb.body);
                const Ephemeris::BodyInfo& info = Ephemeris::Info(body);
                // Merkez cisim: konum orijinde (sahnedeki yeri değişmez), yönelim tarihten (dönmeyen çerçevede döner)
                if (cb.body == env.frameBody) eq[0] = eq[1] = eq[2] = 0.0;
                else Ephemeris::Centric(center, body, jd, eq);
                BodyAxes(info.poleRa, info.poleDec, info.w0 + info.wRate * (jd - Ephemeris::JulianDateJ2000), bx, by, bz);
            }
            else
            {
                // Yapay uydu: ana cismin konumu + Kepler yörüngesi (J2000 ekvatoral).
                const auto parent = static_cast<Ephemeris::Body>(std::clamp(cb.parent, 0, static_cast<int>(Ephemeris::Body::Count) - 1));
                const double mu = Ephemeris::Info(parent).gm;
                Kepler::Elements el;
                el.a = cb.semiMajorAxis; el.e = cb.eccentricity; el.inclinationDeg = cb.inclinationDeg;
                el.raanDeg = cb.raanDeg; el.argPeriapsisDeg = cb.argPeriapsisDeg; el.meanAnomalyDeg = cb.meanAnomalyDeg;
                if (el.a <= 0.0) return false;
                Kepler::State s;
                if (env.oblateness) s = Orbital::SatelliteEphemeris::State(parent, el, env.epochJd, jd);   // J2 + Ay + Güneş
                else
                {
                    s = Kepler::FromElements(mu, el);
                    Kepler::Propagate(mu, s, (jd - env.epochJd) * 86400.0, s);
                }
                double p[3] = { 0.0, 0.0, 0.0 };
                if (parent != center) Ephemeris::Centric(center, parent, jd, p);
                for (int k = 0; k < 3; ++k) eq[k] = p[k] + s.r[k];
                // LVLH: X hız yönü (yörünge düzleminde, radyale dik), Y radyal, Z yörünge normali.
                for (int k = 0; k < 3; ++k) by[k] = s.r[k];
                Normalize(by);
                Cross(s.r, s.v, bz);
                Normalize(bz);
                Cross(by, bz, bx);
            }
            const FrameState f = OrientationAt(env, jd);
            CelestialMath::Apply(f.toLocal, eq, pos);
            if (x) CelestialMath::Apply(f.toLocal, bx, x);
            if (y) CelestialMath::Apply(f.toLocal, by, y);
            if (z) CelestialMath::Apply(f.toLocal, bz, z);
            return true;
        }

        bool LocalState(const Scene& scene, const Entity& e, double jd, double r[3], double v[3])
        {
            const Entity* center = FindCenter(scene);
            if (!center) return false;
            const Geometry::DVec3 c = center->transform.position;
            const SceneEnvironment& env = scene.environment;
            if (e.celestial && env.celestialFrame)
            {
                constexpr double Delta = 30.0;   // s
                double p0[3], p1[3];
                if (!CelestialLocal(env, *e.celestial, jd, r) || !CelestialLocal(env, *e.celestial, jd - Delta / 86400.0, p0) ||
                    !CelestialLocal(env, *e.celestial, jd + Delta / 86400.0, p1))
                    return false;
                for (int k = 0; k < 3; ++k) v[k] = (p1[k] - p0[k]) / (2.0 * Delta);
                return true;
            }
            r[0] = e.transform.position.x - c.x; r[1] = e.transform.position.y - c.y; r[2] = e.transform.position.z - c.z;
            for (int k = 0; k < 3; ++k) v[k] = e.rigidBody ? e.rigidBody->velocity[k] : 0.0;
            return true;
        }

        namespace
        {
            int PrimaryOf(int body)
            {
                if (body == static_cast<int>(Ephemeris::Body::Sun)) return -1;
                if (body == static_cast<int>(Ephemeris::Body::Moon)) return static_cast<int>(Ephemeris::Body::Earth);
                return static_cast<int>(Ephemeris::Body::Sun);
            }

            double LaplaceRadius(int body, double jd)
            {
                const int primary = PrimaryOf(body);
                if (primary < 0) return HUGE_VAL;
                double d[3];
                Ephemeris::Centric(static_cast<Ephemeris::Body>(primary), static_cast<Ephemeris::Body>(body), jd, d);
                const double ratio = Ephemeris::Info(static_cast<Ephemeris::Body>(body)).gm / Ephemeris::Info(static_cast<Ephemeris::Body>(primary)).gm;
                return std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) * std::pow(ratio, 0.4);
            }
        }

        std::vector<Attractor> Attractors(const Scene& scene, double jd)
        {
            std::vector<Attractor> list;
            const Entity* center = FindCenter(scene);
            if (!center) return list;
            const SceneEnvironment& env = scene.environment;
            Attractor c;
            c.entity = center;
            c.body = env.celestialFrame ? env.frameBody : -1;
            c.gm = Scene::GravitationalConstant * center->rigidBody->mass;
            c.radius = SurfaceRadius(*center);
            c.surfaceBound = SurfaceBound(*center);
            c.soi = c.body >= 0 ? LaplaceRadius(c.body, jd) : HUGE_VAL;
            list.push_back(c);
            if (!env.celestialFrame) return list;
            for (const Entity& e : scene.Entities())
            {
                if (!e.active || !e.celestial || !e.rigidBody || e.rigidBody->mass <= 0.0 || &e == center) continue;
                const int body = e.celestial->body;
                if (body < 0 || body >= static_cast<int>(Ephemeris::Body::Count)) continue;   // yapay uydular çekmez sayılır
                Attractor a;
                a.entity = &e;
                a.body = body;
                a.gm = Scene::GravitationalConstant * e.rigidBody->mass;
                a.radius = a.surfaceBound = Ephemeris::Info(static_cast<Ephemeris::Body>(body)).radius;
                a.soi = LaplaceRadius(body, jd);
                if (!AttractorState(scene, a, jd, a.r, a.v)) continue;
                list.push_back(a);
            }
            return list;
        }

        int DominantAttractor(const std::vector<Attractor>& list, const double r[3])
        {
            int best = 0;
            double bestSoi = HUGE_VAL;
            for (size_t i = 0; i < list.size(); ++i)
            {
                const Attractor& a = list[i];
                const double d[3] = { r[0] - a.r[0], r[1] - a.r[1], r[2] - a.r[2] };
                const double dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                if (dist < a.soi && a.soi < bestSoi) { best = static_cast<int>(i); bestSoi = a.soi; }
            }
            return best;
        }

        bool AttractorState(const Scene& scene, const Attractor& a, double jd, double r[3], double v[3])
        {
            if (!a.entity) return false;
            if (a.entity == FindCenter(scene))
            {
                for (int k = 0; k < 3; ++k) r[k] = v[k] = 0.0;
                return true;
            }
            return LocalState(scene, *a.entity, jd, r, v);
        }

        bool OrbitStateAt(const Scene& scene, const std::vector<Attractor>& list, const FrameState& f, const double r[3],
            const double v[3], OrbitState& out)
        {
            const Entity* center = FindCenter(scene);
            if (!center || list.empty()) return false;
            const int index = DominantAttractor(list, r);
            if (index < 0) return false;
            const Attractor& a = list[static_cast<size_t>(index)];
            out.index = index;
            out.body = a.entity;
            out.bodyIndex = a.body;
            out.gm = a.gm;
            out.radius = a.radius;
            out.soi = a.soi;
            for (int k = 0; k < 3; ++k) out.r[k] = r[k] - a.r[k];
            const double wr[3] = { f.omega[1] * out.r[2] - f.omega[2] * out.r[1], f.omega[2] * out.r[0] - f.omega[0] * out.r[2],
                f.omega[0] * out.r[1] - f.omega[1] * out.r[0] };
            for (int k = 0; k < 3; ++k) out.v[k] = v[k] - a.v[k] + wr[k];
            const Geometry::DVec3& c = center->transform.position;
            out.attractorPosition[0] = c.x + a.r[0];
            out.attractorPosition[1] = c.y + a.r[1];
            out.attractorPosition[2] = c.z + a.r[2];
            return true;
        }

        bool OrbitStateAbout(const Scene& scene, const Entity& e, double jd, OrbitState& out)
        {
            double r[3], v[3];
            if (!FindCenter(scene) || !LocalState(scene, e, jd, r, v)) return false;
            const std::vector<Attractor> list = Attractors(scene, jd);
            return OrbitStateAt(scene, list, FrameAt(scene.environment, jd), r, v, out);
        }

        void Update(Scene& scene, double jd)
        {
            SceneEnvironment& env = scene.environment;
            if (!env.celestialFrame) return;
            Ephemeris::Use(env.ephemeris);   // okunamayan dosya: formüller (içerik denetimi bildirir)
            const Entity* center = nullptr;
            for (const Entity& e : scene.Entities()) if (e.name == env.gravityFrame) { center = &e; break; }
            if (!center) return;
            const Geometry::DVec3 c = center->transform.position;
            const Site site = FrameSite(env, jd);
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
            // Güneş yönü: motorun azimutu +Z'den +X'e (PbrRenderer), yükseklik ufuktan. Güneş merkezli çerçevede yön
            // tanımsızdır (Güneş nokta ışıktır), değiştirilmez.
            if (env.frameBody != static_cast<int>(Ephemeris::Body::Sun))
            {
                double eq[3], d[3];
                Ephemeris::Centric(static_cast<Ephemeris::Body>(env.frameBody), Ephemeris::Body::Sun, jd, eq);
                local(eq, d);
                Normalize(d);
                env.sunAzimuthDeg = float(std::atan2(d[0], d[2]) / Deg);
                env.sunElevationDeg = float(std::asin(std::clamp(d[1], -1.0, 1.0)) / Deg);
            }
            // Ay ışığı (Ay merkezli çerçevede ve Güneş merkezli çerçevede yok): yön çerçeve cisminin merkezinden (Ay'a
            // uzaklığın yanında araç konumunun ıraklık açısı < 0,5°). Aydınlık: Ay'ın görünür kadiri evre açısı α ile
            // m(α) = −12,73 + 0,026|α| + 4·10⁻⁹ α⁴ (ortalama uzaklıkta, Güneş 1 AU; Allen 1973, Krisciunas & Schaefer 1991),
            // uzaklıklarla ters kare düzeltmesi; Güneş'in kadiri −26,74. Oran E_Ay/E_Güneş = 10^(−0,4 (m_Ay − m_Güneş)).
            env.moonIlluminanceRatio = 0.0f;
            if (env.frameBody != static_cast<int>(Ephemeris::Body::Sun) && env.frameBody != static_cast<int>(Ephemeris::Body::Moon))
            {
                double moon[3], sun[3], d[3];
                Ephemeris::Centric(static_cast<Ephemeris::Body>(env.frameBody), Ephemeris::Body::Moon, jd, moon);
                Ephemeris::Centric(static_cast<Ephemeris::Body>(env.frameBody), Ephemeris::Body::Sun, jd, sun);
                local(moon, d);
                Normalize(d);
                env.moonAzimuthDeg = float(std::atan2(d[0], d[2]) / Deg);
                env.moonElevationDeg = float(std::asin(std::clamp(d[1], -1.0, 1.0)) / Deg);
                const double toSun[3] = { sun[0] - moon[0], sun[1] - moon[1], sun[2] - moon[2] };
                const double toObs[3] = { -moon[0], -moon[1], -moon[2] };
                const double rs = std::sqrt(toSun[0] * toSun[0] + toSun[1] * toSun[1] + toSun[2] * toSun[2]);
                const double ro = std::sqrt(toObs[0] * toObs[0] + toObs[1] * toObs[1] + toObs[2] * toObs[2]);
                if (rs > 0.0 && ro > 0.0)
                {
                    const double cosAlpha = (toSun[0] * toObs[0] + toSun[1] * toObs[1] + toSun[2] * toObs[2]) / (rs * ro);
                    const double alpha = std::acos(std::clamp(cosAlpha, -1.0, 1.0)) / Deg;
                    constexpr double Au = 1.495978707e11, MeanMoon = 3.844e8;
                    const double m = -12.73 + 0.026 * alpha + 4.0e-9 * alpha * alpha * alpha * alpha
                        + 5.0 * std::log10((rs / Au) * (ro / MeanMoon));
                    env.moonIlluminanceRatio = float(std::pow(10.0, -0.4 * (m + 26.74)));
                }
            }
            FrameRotation(env, jd, env.frameOmega, env.frameOmegaDot);

            // J2'li cisimler: merkez (env.frameBody) ve kütleli gök cisimleri; kutup sahne eksenlerinde.
            env.oblateBodies.clear();
            if (env.oblateness)
                for (const Entity& e : scene.Entities())
                {
                    const int body = &e == center ? env.frameBody : e.celestial ? e.celestial->body : -1;
                    if (!e.active || !e.rigidBody || e.rigidBody->mass <= 0.0 || body < 0 || body >= static_cast<int>(Ephemeris::Body::Count)) continue;
                    const Ephemeris::BodyInfo& info = Ephemeris::Info(static_cast<Ephemeris::Body>(body));
                    if (info.j2 == 0.0) continue;
                    SceneEnvironment::OblateBody o;
                    o.entity = e.id;
                    o.j2 = info.j2;
                    o.radius = info.j2Radius;
                    double bx[3], by[3], bz[3];
                    BodyAxes(info.poleRa, info.poleDec, 0.0, bx, by, bz);
                    local(by, o.pole);
                    env.oblateBodies.push_back(o);
                }

            for (Entity& e : scene.Entities())
            {
                if (!e.celestial) continue;
                double pl[3], xl[3], yl[3], zl[3];
                if (!CelestialLocal(env, *e.celestial, jd, pl, xl, yl, zl)) continue;
                e.transform.position = Geometry::DVec3{ c.x + pl[0], c.y + pl[1], c.z + pl[2] };
                e.transform.rotationDeg = EulerFromColumns(xl, yl, zl);
                if (e.rigidBody && e.rigidBody->kinematic)
                {
                    // Konum her karede efemeristen konur; hız (sahne çerçevesinde, merkezi fark ±30 s) fiziğin kare içinde
                    // cismi doğrusal ilerletmesi içindir (Dünya merkezli sahnede Ay ~1 km/s: 100×'te kare başına ~1,7 km).
                    // Kesme hatası |Δv|/v ≈ (n Δ)²/6 (n: açısal hız): Ay için ±30 s yeter (~10⁻⁹); alçak yörüngedeki yapay
                    // uyduda (n ≈ 1,1·10⁻³ rad/s) ±30 s hızı ~1,5 m/s küçültür, ±1 s ile ~2 mm/s (yakın uçuş, savaş: göreli hız).
                    const double Delta = e.celestial->body < 0 ? 1.0 : 30.0;   // s
                    double p0[3], p1[3];
                    if (CelestialLocal(env, *e.celestial, jd - Delta / 86400.0, p0) && CelestialLocal(env, *e.celestial, jd + Delta / 86400.0, p1))
                        for (int k = 0; k < 3; ++k) e.rigidBody->velocity[k] = (p1[k] - p0[k]) / (2.0 * Delta);
                    else
                        for (double& v : e.rigidBody->velocity) v = 0.0;
                }
            }
        }
    }
}
