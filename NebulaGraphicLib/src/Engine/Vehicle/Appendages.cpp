#include "Appendages.h"

#include "VehicleController.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace Nebula
{
    namespace Appendages
    {
        namespace
        {
            constexpr double Deg = 3.14159265358979323846 / 180.0;

            // Rodrigues: birim eksen a çevresinde θ dönüşü (satır düzeni).
            void AxisAngle(const float axis[3], double angle, double m[9])
            {
                double a[3] = { axis[0], axis[1], axis[2] };
                const double n = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
                if (n <= 0.0) { for (int k = 0; k < 9; ++k) m[k] = (k % 4 == 0) ? 1.0 : 0.0; return; }
                for (double& c : a) c /= n;
                const double c = std::cos(angle), s = std::sin(angle), t = 1.0 - c;
                m[0] = t * a[0] * a[0] + c;        m[1] = t * a[0] * a[1] - s * a[2]; m[2] = t * a[0] * a[2] + s * a[1];
                m[3] = t * a[0] * a[1] + s * a[2]; m[4] = t * a[1] * a[1] + c;        m[5] = t * a[1] * a[2] - s * a[0];
                m[6] = t * a[0] * a[2] - s * a[1]; m[7] = t * a[1] * a[2] + s * a[0]; m[8] = t * a[2] * a[2] + c;
            }

            void Mul(const double a[9], const double b[9], double out[9])
            {
                double r[9];
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                        r[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
                for (int k = 0; k < 9; ++k) out[k] = r[k];
            }

            void Apply(const double m[9], const double v[3], double out[3])
            {
                for (int k = 0; k < 3; ++k) out[k] = m[k * 3] * v[0] + m[k * 3 + 1] * v[1] + m[k * 3 + 2] * v[2];
            }

            struct Pose
            {
                double x[3] = { 0, 0, 0 };
                double R[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
            };

            // Ebeveyn pozundan eklentinin pozu: R = R_eb · M · Rot(axis, θ) · Rot(trackAxis, φ), x = x_eb + R_eb · pivot.
            Pose Child(const Pose& p, const AppendageComponent& a, double angleDeg, double trackDeg, bool withTrack = true)
            {
                double mount[9], hinge[9];
                {
                    TransformComponent t;
                    t.rotationDeg = { a.mountDeg[0], a.mountDeg[1], a.mountDeg[2] };
                    RotationMatrix(t, mount);
                }
                AxisAngle(a.axis, angleDeg * Deg, hinge);
                Pose out;
                Mul(p.R, mount, out.R);
                Mul(out.R, hinge, out.R);
                if (a.trackSun && withTrack)
                {
                    double track[9];
                    AxisAngle(a.trackAxis, trackDeg * Deg, track);
                    Mul(out.R, track, out.R);
                }
                const double pv[3] = { a.pivot[0], a.pivot[1], a.pivot[2] };
                double d[3];
                Apply(p.R, pv, d);
                for (int k = 0; k < 3; ++k) out.x[k] = p.x[k] + d[k];
                return out;
            }

            double AngleAt(const AppendageComponent& a, double time)
            {
                return a.stowedDeg + (a.deployedDeg - a.stowedDeg) * DeployFraction(a, time);
            }

            // İzleme açısının t anındaki değeri: son güncellemedeki açı ve hız (sabit hızla öteleme).
            double TrackAt(const AppendageComponent& a, double time)
            {
                return a.trackDeg + a.trackSpeedDeg * (time - a.trackTime);
            }

            void SunDirection(const SceneEnvironment& env, double s[3])
            {
                const double az = env.sunAzimuthDeg * Deg, el = env.sunElevationDeg * Deg;
                s[0] = std::cos(el) * std::sin(az); s[1] = std::sin(el); s[2] = std::cos(el) * std::cos(az);
            }

            struct BodyPart
            {
                const AppendageComponent* a = nullptr;
                Pose pose;
            };

            // Bir aracın (ad) eklenti zincirinin gövde eksenindeki (aracın kökenine göre) pozları, verilen anda.
            std::vector<BodyPart> SolveBody(const Scene& scene, const std::string& vehicle, double time)
            {
                std::unordered_map<std::string, Pose> solved;
                solved[vehicle] = Pose{};
                std::vector<const Entity*> pending;
                for (const Entity& e : scene.Entities())
                    if (e.active && e.appendage) pending.push_back(&e);
                std::vector<BodyPart> out;
                for (int pass = 0; pass < 8 && !pending.empty(); ++pass)
                {
                    std::vector<const Entity*> next;
                    for (const Entity* e : pending)
                    {
                        const AppendageComponent& a = *e->appendage;
                        auto it = solved.find(a.parent);
                        if (it == solved.end()) { next.push_back(e); continue; }
                        const Pose p = Child(it->second, a, AngleAt(a, time), TrackAt(a, time));
                        solved[e->name] = p;
                        out.push_back({ &a, p });
                    }
                    if (next.size() == pending.size()) break;   // kalanlar başka araca bağlı ya da ebeveynsiz
                    pending.swap(next);
                }
                return out;
            }

            // Gövde ekseninde, aracın kökenine göre: toplam eylemsizlik tensörü, parçaların kütle merkezleri ve dönüşleri.
            struct MassState
            {
                double I[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
                std::vector<std::array<double, 3>> c;
                std::vector<std::array<double, 9>> R;
                std::vector<const AppendageComponent*> parts;
                double mass = 0.0;
            };
            MassState Evaluate(const Scene& scene, const std::string& vehicle, double time)
            {
                MassState m;
                for (const BodyPart& p : SolveBody(scene, vehicle, time))
                {
                    if (p.a->mass <= 0.0) continue;
                    const double com[3] = { p.a->com[0], p.a->com[1], p.a->com[2] };
                    double d[3];
                    Apply(p.pose.R, com, d);
                    const std::array<double, 3> c{ p.pose.x[0] + d[0], p.pose.x[1] + d[1], p.pose.x[2] + d[2] };
                    // I = R diag(I_c) Rᵀ + m (|c|² E − c cᵀ) (paralel eksen teoremi).
                    const double* R = p.pose.R;
                    const double cc = c[0] * c[0] + c[1] * c[1] + c[2] * c[2];
                    for (int i = 0; i < 3; ++i)
                        for (int j = 0; j < 3; ++j)
                        {
                            double s = 0.0;
                            for (int k = 0; k < 3; ++k) s += R[i * 3 + k] * p.a->inertia[k] * R[j * 3 + k];
                            m.I[i * 3 + j] += s + p.a->mass * ((i == j ? cc : 0.0) - c[i] * c[j]);
                        }
                    m.mass += p.a->mass;
                    m.c.push_back(c);
                    std::array<double, 9> r{};
                    for (int k = 0; k < 9; ++k) r[k] = R[k];
                    m.R.push_back(r);
                    m.parts.push_back(p.a);
                }
                return m;
            }

            // h_rel(t) = Σ (I_c,i ω_i + m_i c_i × ċ_i); ω_i ve ċ_i komşu anlardan merkezi farkla ([ω]× = Ṙ Rᵀ).
            void RelativeMomentum(const MassState& a, const MassState& m0, const MassState& b, double eps, double h[3])
            {
                h[0] = h[1] = h[2] = 0.0;
                const size_t n = std::min({ a.c.size(), m0.c.size(), b.c.size() });
                for (size_t i = 0; i < n; ++i)
                {
                    const AppendageComponent& p = *m0.parts[i];
                    const double* R0 = m0.R[i].data();
                    double cd[3], Rd[9], W[9];
                    for (int k = 0; k < 3; ++k) cd[k] = (b.c[i][k] - a.c[i][k]) / (2.0 * eps);
                    for (int k = 0; k < 9; ++k) Rd[k] = (b.R[i][k] - a.R[i][k]) / (2.0 * eps);
                    for (int r = 0; r < 3; ++r)
                        for (int c = 0; c < 3; ++c)
                            W[r * 3 + c] = Rd[r * 3] * R0[c * 3] + Rd[r * 3 + 1] * R0[c * 3 + 1] + Rd[r * 3 + 2] * R0[c * 3 + 2];
                    const double w[3] = { 0.5 * (W[7] - W[5]), 0.5 * (W[2] - W[6]), 0.5 * (W[3] - W[1]) };
                    double wl[3], Iw[3], Iwb[3];
                    for (int k = 0; k < 3; ++k) wl[k] = R0[k] * w[0] + R0[3 + k] * w[1] + R0[6 + k] * w[2];   // Rᵀ ω
                    for (int k = 0; k < 3; ++k) Iw[k] = p.inertia[k] * wl[k];
                    Apply(R0, Iw, Iwb);
                    const double* c = m0.c[i].data();
                    const double cx[3] = { c[1] * cd[2] - c[2] * cd[1], c[2] * cd[0] - c[0] * cd[2], c[0] * cd[1] - c[1] * cd[0] };
                    for (int k = 0; k < 3; ++k) h[k] += Iwb[k] + p.mass * cx[k];
                }
            }
        }

        double DeployFraction(const AppendageComponent& a, double time)
        {
            if (a.deployStart < 0.0 || time <= a.deployStart) return 0.0;
            if (a.deployDuration <= 0.0) return 1.0;
            const double u = std::clamp((time - a.deployStart) / a.deployDuration, 0.0, 1.0);
            return u * u * (3.0 - 2.0 * u);
        }

        bool BodyProperties(const Scene& scene, const std::string& vehicle, double time, MassProperties& out)
        {
            out = MassProperties{};
            // Merkezi farklar, ε = 0,02 s (açılma programı C¹: ikinci türev uçlarda sıçrar, fark bunu 2ε boyunca yayar).
            constexpr double Eps = 0.02;
            MassState s[5];
            for (int i = 0; i < 5; ++i) s[i] = Evaluate(scene, vehicle, time + (i - 2) * Eps);
            if (s[2].mass <= 0.0) return false;
            out.mass = s[2].mass;
            for (int k = 0; k < 9; ++k)
            {
                out.inertia[k] = s[2].I[k];
                out.inertiaRate[k] = (s[3].I[k] - s[1].I[k]) / (2.0 * Eps);
            }
            double hm[3], hp[3];
            RelativeMomentum(s[1], s[2], s[3], Eps, out.momentum);
            RelativeMomentum(s[0], s[1], s[2], Eps, hm);
            RelativeMomentum(s[2], s[3], s[4], Eps, hp);
            for (int k = 0; k < 3; ++k) out.momentumRate[k] = (hp[k] - hm[k]) / (2.0 * Eps);
            return true;
        }

        void Update(Scene& scene, double time, double dt)
        {
            std::vector<Entity*> pending;
            for (Entity& e : scene.Entities())
                if (e.active && e.appendage) pending.push_back(&e);
            if (pending.empty()) return;
            std::unordered_map<std::string, Pose> solved;
            auto parentPose = [&](const std::string& name, Pose& out) {
                if (auto it = solved.find(name); it != solved.end()) { out = it->second; return true; }
                for (Entity& p : scene.Entities())
                {
                    if (p.name != name) continue;
                    if (p.appendage) return false;   // ebeveyn eklenti: önce o çözülmeli
                    // Araç dönüşümü her karede yönelim kuaterniyonundan yazılır (VehicleController::EndFrame, eklentilerden
                    // önce); sahne kurulurken de geçerli olduğu için dönüşüm kullanılır.
                    out.x[0] = p.transform.position.x; out.x[1] = p.transform.position.y; out.x[2] = p.transform.position.z;
                    RotationMatrix(p.transform, out.R);
                    return true;
                }
                return false;
            };
            double sun[3];
            SunDirection(scene.environment, sun);
            for (int pass = 0; pass < 8 && !pending.empty(); ++pass)
            {
                std::vector<Entity*> next;
                for (Entity* e : pending)
                {
                    AppendageComponent& a = *e->appendage;
                    Pose p;
                    if (!parentPose(a.parent, p)) { next.push_back(e); continue; }
                    a.angleDeg = float(AngleAt(a, time));
                    const double previous = a.trackDeg;
                    if (a.trackSun && DeployFraction(a, time) >= 1.0)
                    {
                        // Güneş yönü menteşe sonrası (izleme öncesi) çerçevede: s_c = Rᵀ s.
                        const Pose h = Child(p, a, a.angleDeg, 0.0, false);
                        double sc[3];
                        for (int k = 0; k < 3; ++k) sc[k] = h.R[k] * sun[0] + h.R[3 + k] * sun[1] + h.R[6 + k] * sun[2];
                        double ax[3] = { a.trackAxis[0], a.trackAxis[1], a.trackAxis[2] };
                        const double an = std::sqrt(ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2]);
                        if (an > 0.0)
                        {
                            for (double& c : ax) c /= an;
                            const double nd = a.normal[0] * ax[0] + a.normal[1] * ax[1] + a.normal[2] * ax[2];
                            const double np[3] = { a.normal[0] - nd * ax[0], a.normal[1] - nd * ax[1], a.normal[2] - nd * ax[2] };
                            const double b[3] = { ax[1] * np[2] - ax[2] * np[1], ax[2] * np[0] - ax[0] * np[2], ax[0] * np[1] - ax[1] * np[0] };
                            const double target = std::atan2(sc[0] * b[0] + sc[1] * b[1] + sc[2] * b[2], sc[0] * np[0] + sc[1] * np[1] + sc[2] * np[2]) / Deg;
                            double diff = std::remainder(target - a.trackDeg, 360.0);
                            const double step = a.trackRateDeg > 0.0f ? a.trackRateDeg * std::max(dt, 0.0) : std::fabs(diff);
                            diff = std::clamp(diff, -step, step);
                            a.trackDeg = float(std::remainder(a.trackDeg + diff, 360.0));
                        }
                    }
                    a.trackSpeedDeg = dt > 0.0 ? float(std::remainder(a.trackDeg - previous, 360.0) / dt) : 0.0f;
                    a.trackTime = time;
                    const Pose out = Child(p, a, a.angleDeg, a.trackDeg);
                    e->transform.position = Geometry::DVec3{ out.x[0], out.x[1], out.x[2] };
                    e->transform.rotationDeg = VehicleController::EulerZYX(out.R);
                    a.initialized = true;
                    solved[e->name] = out;
                }
                pending.swap(next);
            }
        }
    }
}
