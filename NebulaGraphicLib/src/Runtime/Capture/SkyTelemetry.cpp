#include "SkyTelemetry.h"

#include "../../Engine/Graphics/Pbr/StarField.h"
#include "../../Engine/Physics/CelestialFrame.h"
#include "../../Engine/Physics/Ephemeris.h"
#include "../../Engine/Physics/ReliefMap.h"
#include "../../Engine/Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace NebulaApp
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846, Deg = Pi / 180.0;
        constexpr double WgsA = 6378137.0, WgsB = 6356752.314245;   // WGS 84

        void Horizon(const double d[3], double& az, double& alt)
        {
            // +X doğu, +Y başucu, +Z güney; azimut kuzeyden (−Z) doğuya (+X).
            const double n = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            alt = std::asin(std::clamp(d[1] / n, -1.0, 1.0)) / Deg;
            az = std::atan2(d[0], -d[2]) / Deg;
            if (az < 0.0) az += 360.0;
        }

        // Kamera izdüşümü (OrbitCamera::RelativeView + dikey görüş açısı): yön → piksel. Arkadaysa false.
        struct Projector
        {
            double f[3], r[3], u[3], tanHalf, w, h;
            explicit Projector(const OrbitCamera& c, uint32_t width, uint32_t height)
            {
                const Vec3 fw = c.Forward();
                const Vec3 up = c.firstPerson ? c.firstUp : Vec3{ 0, 1, 0 };
                f[0] = fw.x; f[1] = fw.y; f[2] = fw.z;
                // Sağ = f × yukarı; gerçek yukarı = sağ × f (sağ elli LookAt).
                r[0] = f[1] * up.z - f[2] * up.y; r[1] = f[2] * up.x - f[0] * up.z; r[2] = f[0] * up.y - f[1] * up.x;
                const double rn = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
                for (double& v : r) v /= rn > 0 ? rn : 1.0;
                u[0] = r[1] * f[2] - r[2] * f[1]; u[1] = r[2] * f[0] - r[0] * f[2]; u[2] = r[0] * f[1] - r[1] * f[0];
                tanHalf = std::tan(c.fovDeg * Deg * 0.5);
                w = width; h = height;
            }
            bool Project(const double d[3], double& px, double& py) const
            {
                const double z = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
                if (z <= 0.0) return false;
                const double x = (d[0] * r[0] + d[1] * r[1] + d[2] * r[2]) / z / tanHalf;
                const double y = (d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) / z / tanHalf;
                px = 0.5 * w + x * 0.5 * h;   // dikey görüş açısı: birim yükseklik/2
                py = 0.5 * h - y * 0.5 * h;
                return true;
            }
        };
    }

    bool ParseUtcToJulianDate(const std::string& text, double& jd)
    {
        int Y = 0, M = 0, D = 0, h = 0, m = 0;
        double s = 0.0;
        char c1 = 0, c2 = 0, c3 = 0, c4 = 0, c5 = 0;
        std::istringstream in(text);
        in >> Y >> c1 >> M >> c2 >> D >> c3 >> h >> c4 >> m;
        if (!in || c1 != '-' || c2 != '-' || (c3 != 'T' && c3 != ' ') || c4 != ':' || M < 1 || M > 12 || D < 1 || D > 31) return false;
        if (in >> c5 && c5 == ':') in >> s;
        // Meeus böl. 7 (Gregoryen takvim).
        if (M <= 2) { Y -= 1; M += 12; }
        const int A = Y / 100, B = 2 - A + A / 4;
        const double day = D + (h + (m + s / 60.0) / 60.0) / 24.0;
        jd = std::floor(365.25 * (Y + 4716)) + std::floor(30.6001 * (M + 1)) + day + B - 1524.5;
        return true;
    }

    bool ApplyObserverSite(Nebula::Scene& scene, double latitudeDeg, double longitudeDeg, double heightM, double utcJd,
        double simulationTime, DVec3& observer)
    {
        Nebula::SceneEnvironment& env = scene.environment;
        if (!env.celestialFrame || env.frameBody != static_cast<int>(Nebula::Ephemeris::Body::Earth)) return false;
        const Nebula::Entity* center = Nebula::CelestialFrame::FindCenter(scene);
        if (!center) return false;
        // Çerçeve yönü jeosentrik enlemle (MissionPresets BuildArtemisLaunch ile aynı): tan ψ = (b/a)² tan φ.
        const double psi = std::atan(WgsB * WgsB / (WgsA * WgsA) * std::tan(latitudeDeg * Deg));
        bool vehicles = false;
        for (const Nebula::Entity& e : scene.Entities()) vehicles = vehicles || (e.active && e.vehicle);
        if (vehicles && env.frameRotating)
        {
            // Araçlı sahne (ör. kalkış): çerçeve ve zaman sahnenin kendisinindir (araçlar yerel çerçevede uçar); gözlemci,
            // çerçeve yerinin (φ₀, λ₀) yerel doğu–yukarı–güney eksenlerinde kendi jeosentrik konumuna konur. utc yok sayılır.
            (void)utcJd; (void)simulationTime;
            const double p0 = env.siteLatitudeDeg * Deg, l0 = env.siteLongitudeDeg * Deg, l = longitudeDeg * Deg;
            const double s = std::sin(psi), c = std::cos(psi);
            double r = WgsA * WgsB / std::sqrt(WgsB * WgsB * c * c + WgsA * WgsA * s * s);
            if (center->collider && !center->collider->reliefMap.empty())
                if (auto relief = Nebula::ReliefMap::Get(center->collider->reliefMap, center->collider->reliefBase, center->collider->reliefScale))
                    r = std::max(r, relief->RadiusAt(psi, l));
            r += heightM;
            const double v[3] = { c * std::cos(l), c * std::sin(l), s };   // yer merkezli, Dünya'ya bağlı
            const double east[3] = { -std::sin(l0), std::cos(l0), 0.0 };
            const double north[3] = { -std::sin(p0) * std::cos(l0), -std::sin(p0) * std::sin(l0), std::cos(p0) };
            const double up[3] = { std::cos(p0) * std::cos(l0), std::cos(p0) * std::sin(l0), std::sin(p0) };
            auto dot = [&](const double a[3]) { return a[0] * v[0] + a[1] * v[1] + a[2] * v[2]; };
            observer = DVec3{ center->transform.position.x + r * dot(east), center->transform.position.y + r * dot(up),
                center->transform.position.z - r * dot(north) };
            return true;
        }
        env.siteLatitudeDeg = psi / Deg;
        env.siteLongitudeDeg = longitudeDeg;
        env.frameRotating = true;
        env.epochJd = utcJd - simulationTime / 86400.0;
        Nebula::CelestialFrame::Update(scene, utcJd);
        // Yer: elipsoit ile arazinin (kabartma haritası, merkezden yarıçap) büyüğü + yükseklik.
        const double s = std::sin(psi), c = std::cos(psi);
        double ground = WgsA * WgsB / std::sqrt(WgsB * WgsB * c * c + WgsA * WgsA * s * s);
        if (center->collider && !center->collider->reliefMap.empty())
            if (auto relief = Nebula::ReliefMap::Get(center->collider->reliefMap, center->collider->reliefBase, center->collider->reliefScale))
                ground = std::max(ground, relief->RadiusAt(psi, longitudeDeg * Deg));
        observer = DVec3{ center->transform.position.x, center->transform.position.y + ground + heightM, center->transform.position.z };
        return true;
    }

    bool BodyHorizon(const Nebula::Scene& scene, const std::string& name, const DVec3& eye, double& azimuthDeg, double& altitudeDeg)
    {
        for (const Nebula::Entity& e : scene.Entities())
            if (e.active && e.celestial && e.name == name)
            {
                const double d[3] = { e.transform.position.x - eye.x, e.transform.position.y - eye.y, e.transform.position.z - eye.z };
                Horizon(d, azimuthDeg, altitudeDeg);
                return true;
            }
        return false;
    }

    void LookAtHorizon(OrbitCamera& camera, double azimuthDeg, double altitudeDeg)
    {
        // Forward = −(cos p sin y, sin p, cos p cos y): yükseklik = −p, azimut = −y.
        camera.firstPerson = false;
        camera.yawDeg = static_cast<float>(-azimuthDeg);
        camera.pitchDeg = static_cast<float>(std::clamp(-altitudeDeg, -89.0, 89.0));
    }

    Json SkyToJson(const Nebula::Scene& scene, const OrbitCamera& camera, double simulationTime, uint32_t width, uint32_t height,
        const std::string& starCatalogPath, float starMagnitudeLimit)
    {
        Json sky = Json::MakeObject();
        const Nebula::SceneEnvironment& env = scene.environment;
        if (!env.celestialFrame) return sky;
        const double jd = Nebula::CelestialFrame::JulianDate(env, simulationTime);
        sky.Set("julianDate", jd);
        sky.Set("siteLatitudeGeocentricDeg", env.siteLatitudeDeg);
        sky.Set("siteLongitudeDeg", env.siteLongitudeDeg);
        const DVec3 eye = camera.EyeWorld();
        const Projector proj(camera, width, height);
        Json lookJ = Json::MakeObject();
        {
            const Vec3 f = camera.Forward();
            const double d[3] = { f.x, f.y, f.z };
            double az, alt;
            Horizon(d, az, alt);
            lookJ.Set("azimuthDeg", az);
            lookJ.Set("altitudeDeg", alt);
            lookJ.Set("verticalFovDeg", camera.fovDeg);
        }
        sky.Set("view", lookJ);

        Json bodies = Json::MakeArray();
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.active || !e.celestial || e.celestial->body < 0) continue;
            const double d[3] = { e.transform.position.x - eye.x, e.transform.position.y - eye.y, e.transform.position.z - eye.z };
            const double dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (dist < 1.0e7) continue;   // merkez cisim (üstünde durulan)
            double az, alt;
            Horizon(d, az, alt);
            const double radius = Nebula::Ephemeris::Info(static_cast<Nebula::Ephemeris::Body>(e.celestial->body)).radius;
            Json b = Json::MakeObject();
            b.Set("name", e.name);
            b.Set("azimuthDeg", az);
            b.Set("altitudeDeg", alt);
            b.Set("distanceKm", dist / 1000.0);
            b.Set("angularDiameterDeg", 2.0 * std::asin(std::min(radius / dist, 1.0)) / Deg);
            double px, py;
            if (proj.Project(d, px, py) && px >= 0 && py >= 0 && px < width && py < height)
            {
                b.Set("pixelX", px);
                b.Set("pixelY", py);
            }
            bodies.Push(b);
        }
        sky.Set("bodies", bodies);

        // Parlak yıldızlar: katalogdan, çiziminkinden ayrı yol (J2000 + özdevinim → FrameAt dönüşümü).
        Json stars = Json::MakeArray();
        std::ifstream f(starCatalogPath, std::ios::binary);
        if (f)
        {
            std::stringstream ss;
            ss << f.rdbuf();
            std::vector<Nebula::Pbr::StarRecord> catalog;
            if (Nebula::Pbr::StarField::ParseCatalog(ss.str(), catalog, nullptr))
            {
                const Nebula::CelestialFrame::FrameState frame = Nebula::CelestialFrame::FrameAt(env, jd);
                for (const Nebula::Pbr::StarRecord& s : catalog)
                {
                    if (s.vmag > starMagnitudeLimit) continue;
                    double eq[3], d[3];
                    Nebula::Pbr::StarField::ApparentDirection(s, jd, eq);
                    for (int r = 0; r < 3; ++r) d[r] = frame.toLocal[r * 3] * eq[0] + frame.toLocal[r * 3 + 1] * eq[1] + frame.toLocal[r * 3 + 2] * eq[2];
                    double az, alt, px, py;
                    Horizon(d, az, alt);
                    if (alt < 0.0 || !proj.Project(d, px, py) || px < 0 || py < 0 || px >= width || py >= height) continue;
                    Json j = Json::MakeObject();
                    j.Set("raDeg", s.raDeg);
                    j.Set("decDeg", s.decDeg);
                    j.Set("vmag", s.vmag);
                    j.Set("azimuthDeg", az);
                    j.Set("altitudeDeg", alt);
                    j.Set("pixelX", px);
                    j.Set("pixelY", py);
                    stars.Push(j);
                }
            }
        }
        sky.Set("stars", stars);
        return sky;
    }
}
