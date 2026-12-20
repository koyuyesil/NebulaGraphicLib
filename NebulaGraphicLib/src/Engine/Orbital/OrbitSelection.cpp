#include "OrbitSelection.h"

#include "../Physics/CelestialFrame.h"
#include "../Physics/Ephemeris.h"

#include <cmath>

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
            out.valid = true;
            return true;
        }
    }
}
