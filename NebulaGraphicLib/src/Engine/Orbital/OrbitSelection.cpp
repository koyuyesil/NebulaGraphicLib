#include "OrbitSelection.h"

#include "../Physics/CelestialFrame.h"
#include "../Physics/Ephemeris.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace Nebula
{
    namespace OrbitSelection
    {
        namespace
        {
            using Ephemeris::Body;

            int BodyOf(const Scene& scene, const Entity& e)
            {
                if (e.celestial) return e.celestial->body;
                const Entity* center = CelestialFrame::FindCenter(scene);
                if (center && center->id == e.id) return scene.environment.frameBody;
                return -1;
            }

            EntityId EntityOfBody(const Scene& scene, int body)
            {
                if (body < 0) return InvalidEntity;
                for (const Entity& e : scene.Entities()) if (BodyOf(scene, e) == body) return e.id;
                return InvalidEntity;
            }

            void SetPrimary(const Scene& scene, Orbit& out)
            {
                out.primaryEntity = EntityOfBody(scene, out.primaryBody);
                if (out.primaryBody >= 0 && out.primaryBody < static_cast<int>(Body::Count))
                    out.primaryRadius = Ephemeris::Info(static_cast<Body>(out.primaryBody)).radius;
            }

            // Ana cisim: Ay → Dünya; Güneş → yok; diğer gezegenler → Güneş.
            int PrimaryOf(int body)
            {
                if (body == static_cast<int>(Body::Sun)) return -1;
                if (body == static_cast<int>(Body::Moon)) return static_cast<int>(Body::Earth);
                return static_cast<int>(Body::Sun);
            }
        }

        TargetKind Classify(const Scene& scene, const Entity& e)
        {
            const int body = BodyOf(scene, e);
            if (body >= 0 && body < static_cast<int>(Body::Count))
            {
                if (body == static_cast<int>(Body::Sun)) return TargetKind::Star;
                if (body == static_cast<int>(Body::Moon)) return TargetKind::NaturalSatellite;
                return TargetKind::Planet;
            }
            if (e.vehicle) return TargetKind::Spacecraft;
            if (e.rigidBody && !e.rigidBody->kinematic) return TargetKind::ArtificialSatellite;
            // Kepler öğeleriyle sürülen yapay nesne (celestial body −1; ör. ISS kinematik): yörüngesi de yapay uydu yörüngesidir.
            if (e.celestial && e.celestial->body < 0) return TargetKind::ArtificialSatellite;
            return TargetKind::None;
        }

        const char* KindName(TargetKind kind)
        {
            switch (kind)
            {
            case TargetKind::Star: return "Yıldız";
            case TargetKind::Planet: return "Gezegen";
            case TargetKind::NaturalSatellite: return "Doğal uydu";
            case TargetKind::ArtificialSatellite: return "Yapay uydu";
            case TargetKind::Spacecraft: return "Uzay aracı";
            default: return "";
            }
        }

        double TunnelHalfWidth(const Entity& target)
        {
            return target.orbitLine && target.orbitLine->tunnelHalfWidth > 0.0 ? target.orbitLine->tunnelHalfWidth : DefaultTunnelHalfWidth;
        }

        bool Compute(const Scene& scene, const Entity& target, double jd, Orbit& out)
        {
            namespace CF = CelestialFrame;
            out = Orbit{};
            if (!scene.environment.celestialFrame) return false;
            const Entity* center = CF::FindCenter(scene);
            if (!center) return false;
            out.kind = Classify(scene, target);
            if (out.kind == TargetKind::None || out.kind == TargetKind::Star) return false;

            double rl[3], vl[3];
            if (!CF::LocalState(scene, target, jd, rl, vl)) return false;
            const Math::DVec3 c = center->transform.position;

            if (out.kind == TargetKind::Planet || out.kind == TargetKind::NaturalSatellite)
            {
                // Efemeristen ana cisme göre durum (J2000 ekvatoral) → sahne eksenleri r = R r_i (CF::InertialToLocal).
                const int body = BodyOf(scene, target), primary = PrimaryOf(body);
                if (primary < 0) return false;
                constexpr double Delta = 30.0;   // s
                double p[3], p0[3], p1[3];
                Ephemeris::Centric(static_cast<Body>(primary), static_cast<Body>(body), jd, p);
                Ephemeris::Centric(static_cast<Body>(primary), static_cast<Body>(body), jd - Delta / 86400.0, p0);
                Ephemeris::Centric(static_cast<Body>(primary), static_cast<Body>(body), jd + Delta / 86400.0, p1);
                double vi[3];
                for (int k = 0; k < 3; ++k) vi[k] = (p1[k] - p0[k]) / (2.0 * Delta);
                const CF::FrameState f = CF::OrientationAt(scene.environment, jd);
                const double* R = f.toLocal;
                for (int k = 0; k < 3; ++k)
                {
                    out.r[k] = R[3 * k] * p[0] + R[3 * k + 1] * p[1] + R[3 * k + 2] * p[2];
                    out.v[k] = R[3 * k] * vi[0] + R[3 * k + 1] * vi[1] + R[3 * k + 2] * vi[2];
                }
                out.primaryBody = primary;
                out.gm = Ephemeris::Info(static_cast<Body>(primary)).gm;
                // Ana cisim sahnede olmayabilir (Güneş): konumu hedefin sahne konumundan geri bulunur.
                out.primaryPosition = Math::DVec3{ c.x + rl[0] - out.r[0], c.y + rl[1] - out.r[1], c.z + rl[2] - out.r[2] };
                out.maxRadius = 0.0;
                out.tunnel = false;
                SetPrimary(scene, out);
                out.valid = out.gm > 0.0;
                return out.valid;
            }

            // Yapay uydu ve uzay aracı: baskın çekiciye göre (yamalı konik; CF::OrbitStateAt).
            const std::vector<CF::Attractor> list = CF::Attractors(scene, jd);
            CF::OrbitState s;
            if (!CF::OrbitStateAt(scene, list, CF::FrameAt(scene.environment, jd), rl, vl, s) || s.gm <= 0.0) return false;
            for (int k = 0; k < 3; ++k) { out.r[k] = s.r[k]; out.v[k] = s.v[k]; }
            out.primaryBody = s.bodyIndex;
            out.gm = s.gm;
            out.primaryPosition = Math::DVec3{ s.attractorPosition[0], s.attractorPosition[1], s.attractorPosition[2] };
            // Özgül enerji ε = v²/2 − μ/r < 0: elips, tam kapalı. Değilse açık kol etki alanında biter.
            const double rn = std::sqrt(out.r[0] * out.r[0] + out.r[1] * out.r[1] + out.r[2] * out.r[2]);
            const double v2 = out.v[0] * out.v[0] + out.v[1] * out.v[1] + out.v[2] * out.v[2];
            const bool bound = rn > 0.0 && 0.5 * v2 - out.gm / rn < 0.0;
            out.maxRadius = bound ? 0.0 : (s.soi > 0.0 && std::isfinite(s.soi) ? s.soi : 0.0);
            // Tünel yalnız cismi kesmeyen yörüngede: yerberi r_p = h²/μ / (1 + e) > ortalama yarıçap (Curtis §2.5). Kalkışta
            // oskülatör yörünge gezegenin içinden geçer (balistik); onun tüneli uçuş yolu göstermez.
            const double h[3] = { out.r[1] * out.v[2] - out.r[2] * out.v[1], out.r[2] * out.v[0] - out.r[0] * out.v[2],
                out.r[0] * out.v[1] - out.r[1] * out.v[0] };
            const double h2 = h[0] * h[0] + h[1] * h[1] + h[2] * h[2];
            const double rv = out.r[0] * out.v[0] + out.r[1] * out.v[1] + out.r[2] * out.v[2];
            double ev[3];
            for (int k = 0; k < 3; ++k) ev[k] = ((v2 - out.gm / rn) * out.r[k] - rv * out.v[k]) / out.gm;
            const double e = std::sqrt(ev[0] * ev[0] + ev[1] * ev[1] + ev[2] * ev[2]);
            const double periapsis = h2 / out.gm / (1.0 + e);
            out.tunnel = rn > 0.0 && periapsis > s.radius;
            SetPrimary(scene, out);
            out.valid = true;
            return true;
        }
            double AutoRange(double cameraDistance)
        {
            const double want = std::max(1.0e6, 20.0 * cameraDistance);
            for (double step : RangeSteps) if (step >= want) return step;
            return 0.0;
        }

        double RangeOfSetting(int setting, double cameraDistance)
        {
            if (setting < 0) return AutoRange(cameraDistance);
            if (setting >= RangeStepCount) return 0.0;
            return RangeSteps[setting];
        }

        std::string RangeLabel(double range)
        {
            char b[32];
            if (range <= 0.0) return "sınırsız";
            if (range >= 0.5 * AstronomicalUnit) std::snprintf(b, sizeof b, "%g AU", range / AstronomicalUnit);
            else if (range >= 1.0e6)
            {
                // binlik ayırıcı: 10 000 km
                const long long km = static_cast<long long>(range / 1000.0 + 0.5);
                std::string t = std::to_string(km);
                for (int i = int(t.size()) - 3; i > 0; i -= 3) t.insert(size_t(i), " ");
                return t + " km";
            }
            else std::snprintf(b, sizeof b, "%g km", range / 1000.0);
            return b;
        }

        std::string RangeSettingName(int setting)
        {
            if (setting < 0) return "auto";
            if (setting >= RangeStepCount) return "all";
            char b[32];
            std::snprintf(b, sizeof b, "%.0f", RangeSteps[setting]);
            return b;
        }

        int ParseRangeSetting(const std::string& s)
        {
            if (s.empty() || s == "auto") return -1;
            if (s == "all") return RangeStepCount;
            const double v = std::atof(s.c_str());
            for (int i = 0; i < RangeStepCount; ++i) if (std::fabs(v - RangeSteps[i]) <= 1e-6 * RangeSteps[i]) return i;
            return -1;
        }

        double SurfaceDistance(const Entity& e, const Math::DVec3& from)
        {
            const double dx = e.transform.position.x - from.x, dy = e.transform.position.y - from.y, dz = e.transform.position.z - from.z;
            const double r = std::sqrt(dx * dx + dy * dy + dz * dz);
            const double body = e.marker ? e.marker->bodyRadius : 0.0;
            return std::max(0.0, r - std::max(0.0, body));
        }

        std::vector<const Entity*> Targets(const Scene& scene, const TargetQuery& q)
        {
            std::vector<const Entity*> out;
            if (!scene.environment.celestialFrame) return out;
            if (q.mapView && !q.hideOwn)
                if (const Entity* own = scene.Find(q.own)) out.push_back(own);
            if (q.display == OrbitDisplay::Off) return out;
            const Entity* sel = q.selected != InvalidEntity ? scene.Find(q.selected) : nullptr;
            if (sel && sel->id != q.own) out.push_back(sel);
            if (q.display == OrbitDisplay::All)
                for (const Entity& e : scene.Entities())
                    if (ShownInAll(scene, e, q.own) && (!sel || e.id != sel->id) && WithinRange(e, q.rangeFrom, q.range)) out.push_back(&e);
            return out;
        }

        double SphereOfInfluence(const Scene& scene, const Entity& target, const Orbit& orbit)
        {
            const int body = BodyOf(scene, target);
            if (body < 0 || !orbit.valid || orbit.gm <= 0.0) return 0.0;
            const double gmBody = Ephemeris::Info(static_cast<Body>(body)).gm;
            if (gmBody <= 0.0) return 0.0;
            const double rn = std::sqrt(orbit.r[0] * orbit.r[0] + orbit.r[1] * orbit.r[1] + orbit.r[2] * orbit.r[2]);
            const double v2 = orbit.v[0] * orbit.v[0] + orbit.v[1] * orbit.v[1] + orbit.v[2] * orbit.v[2];
            const double energy = 0.5 * v2 - orbit.gm / rn;   // özgül yörünge enerjisi
            if (rn <= 0.0 || energy >= 0.0) return 0.0;
            const double a = -orbit.gm / (2.0 * energy);
            return a * std::pow(gmBody / orbit.gm, 0.4);
        }

        void LineColor(const Entity& target, TargetKind kind, float out[4])
        {
            out[0] = 1.0f; out[1] = 0.8f; out[2] = 0.4f; out[3] = 0.55f;
            if (target.orbitLine) { for (int i = 0; i < 4; ++i) out[i] = target.orbitLine->color[i]; }
            else if (kind == TargetKind::Planet || kind == TargetKind::NaturalSatellite) { out[0] = 0.4f; out[1] = 1.0f; out[2] = 0.6f; }
            else if (kind == TargetKind::ArtificialSatellite) { out[0] = 0.45f; out[1] = 0.75f; out[2] = 1.0f; }
        }
    }
}
