#include "SceneHandoff.h"

#include "../../Engine/Orbital/Kepler.h"
#include "../../Engine/Physics/CelestialFrame.h"
#include "../../Engine/Vehicle/Appendages.h"
#include "../../Engine/Vehicle/VehicleController.h"
#include "../../Engine/Vehicle/VehicleDynamics.h"

#include <unordered_map>
#include <set>
#include <string>
#include <vector>

namespace NebulaApp
{
    namespace
    {
        namespace CF = Nebula::CelestialFrame;

        void Mul(const double a[9], const double b[9], double out[9])
        {
            double r[9];
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    r[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
            for (int k = 0; k < 9; ++k) out[k] = r[k];
        }

        void MulTransposeB(const double a[9], const double b[9], double out[9])   // a · bᵀ
        {
            double r[9];
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    r[i * 3 + j] = a[i * 3] * b[j * 3] + a[i * 3 + 1] * b[j * 3 + 1] + a[i * 3 + 2] * b[j * 3 + 2];
            for (int k = 0; k < 9; ++k) out[k] = r[k];
        }

        // Bağlı katların ve eklentilerin varlıkları aracı izler: serbest cisim sayılmaz.
        std::set<std::string> Carried(const Nebula::Scene& scene)
        {
            std::set<std::string> out;
            for (const Nebula::Entity& e : scene.Entities())
            {
                if (e.appendage) out.insert(e.name);
                if (!e.vehicle) continue;
                const auto& stages = e.vehicle->spec.stages;
                for (size_t i = size_t(std::max(e.vehicle->state.firstAttached, 0)); i < stages.size(); ++i) out.insert(stages[i].entity);
            }
            return out;
        }

        template <class S>
        auto Named(S& scene, const std::string& name) -> decltype(&scene.Entities()[0])
        {
            for (auto& e : scene.Entities())
                if (e.name == name) return &e;
            return nullptr;
        }

        bool Free(const Nebula::Entity& e)
        {
            return e.active && e.rigidBody && !e.rigidBody->kinematic && !e.celestial && !e.appendage;
        }

        struct Frame
        {
            CF::FrameState f;
            double center[3] = { 0, 0, 0 };
        };

        Frame FrameOf(const Nebula::Scene& scene, double jd)
        {
            Frame out;
            out.f = CF::FrameAt(scene.environment, jd);
            if (const Nebula::Entity* c = CF::FindCenter(scene))
            {
                out.center[0] = c->transform.position.x; out.center[1] = c->transform.position.y; out.center[2] = c->transform.position.z;
            }
            return out;
        }

        // Sahne durumu → eylemsiz (merkeze göreli).
        void ToInertial(const Frame& fr, const Nebula::Entity& e, double ri[3], double vi[3])
        {
            const double r[3] = { e.transform.position.x - fr.center[0], e.transform.position.y - fr.center[1], e.transform.position.z - fr.center[2] };
            const double v[3] = { e.rigidBody->velocity[0], e.rigidBody->velocity[1], e.rigidBody->velocity[2] };
            CF::LocalToInertial(fr.f, r, v, ri, vi);
        }

        void FromInertial(const Frame& fr, const double ri[3], const double vi[3], Nebula::Entity& e)
        {
            double r[3], v[3];
            CF::InertialToLocal(fr.f, ri, vi, r, v);
            e.transform.position = Nebula::Geometry::DVec3{ r[0] + fr.center[0], r[1] + fr.center[1], r[2] + fr.center[2] };
            for (int k = 0; k < 3; ++k) e.rigidBody->velocity[k] = v[k];
        }

        // Yönelimi çerçeve dönüşüyle taşı: R_yeni = C · R_eski (Euler açıları ve araç kuaterniyonu).
        void Rotate(const double C[9], Nebula::Entity& e)
        {
            double R[9];
            Nebula::RotationMatrix(e.transform, R);
            Mul(C, R, R);
            e.transform.rotationDeg = Nebula::VehicleController::EulerZYX(R);
            if (e.vehicle) Nebula::VehicleDynamics::SetBodyToWorld(e.vehicle->state, R);
        }
    }

    HandoffResult HandoffScene(const Nebula::Scene& live, double liveTime, Nebula::Scene& next)
    {
        HandoffResult out;
        const Nebula::SceneEnvironment& le = live.environment;
        const Nebula::SceneEnvironment& ne = next.environment;
        if (!le.celestialFrame || !ne.celestialFrame || le.frameBody != ne.frameBody) return out;
        const double jdLive = le.epochJd + liveTime / 86400.0;
        const double jdNext = ne.epochJd;
        const double dt = (jdLive - jdNext) * 86400.0;   // sonraki bölüm dosyasının başlangıcından canlı ana
        out.shift = (jdNext - le.epochJd) * 86400.0;     // dosyadaki t_d anı canlı saatte t_d + shift

        // Sonraki bölümün dosyadaki (jdNext) çerçevesi ve merkez cismin kütleçekim parametresi.
        CF::Update(next, jdNext);
        const Frame fn = FrameOf(next, jdNext);
        double mu = 0.0;
        {
            const std::vector<CF::Attractor> list = CF::Attractors(next, jdNext);
            if (!list.empty()) mu = list[0].gm;
        }
        if (mu <= 0.0) return out;

        // Tek sahne: canlı sahne (araç, modelleri, ayrılmış katlar, enkaz) olduğu gibi sürer; sonraki bölümden yalnız canlı
        // sahnede olmayan içerik (konuk araçlar, eklentiler, itici alevleri) ve bölümün betiği/otonom programları eklenir.
        Nebula::Scene merged = live;
        merged.name = next.name;
        const Frame fl = FrameOf(live, jdLive);
        double guestRot[9];   // dosyadaki yönelim eylemsizde sabit tutulur: canlı eksenlere dönüş
        MulTransposeB(fl.f.toLocal, fn.f.toLocal, guestRot);
        const std::set<std::string> nextCarried = Carried(next);

        // Konuklar oyuncunun aracına göre yerleştirilir: sonraki bölüm dosyasındaki ortak araç (aynı adlı, araç bileşenli) ve
        // konuk canlı ana iki cisimle ilerletilir; konuğun ona göre göreli durumu canlı araca eklenir. Böylece canlı yörünge
        // hazır görevin öngördüğünden biraz farklı olsa da buluşma geometrisi (ör. 250 m yan) korunur.
        bool anchor = false;
        double anchorNext[6] = {}, anchorLive[6] = {};
        for (const Nebula::Entity& e : next.Entities())
        {
            const Nebula::Entity* l = e.vehicle ? Named(live, e.name) : nullptr;
            if (!l || !l->vehicle || !e.rigidBody || !l->rigidBody) continue;
            double ri[3], vi[3];
            ToInertial(fn, e, ri, vi);
            Nebula::Kepler::State s0, s1;
            for (int k = 0; k < 3; ++k) { s0.r[k] = ri[k]; s0.v[k] = vi[k]; }
            if (!Nebula::Kepler::Propagate(mu, s0, dt, s1)) continue;
            for (int k = 0; k < 3; ++k) { anchorNext[k] = s1.r[k]; anchorNext[3 + k] = s1.v[k]; }
            ToInertial(fl, *l, ri, vi);
            for (int k = 0; k < 3; ++k) { anchorLive[k] = ri[k]; anchorLive[3 + k] = vi[k]; }
            anchor = true;
            break;
        }

        // Ortak varlıklar adla, aynı adın kaçıncı geçişi olduğuna göre eşlenir (ör. 33 "Orion/alev" iticisi): sonraki
        // bölümde k. geçiş canlı sahnedeki k. geçişe; canlıda o kadar yoksa eklenir. Yalnız canlı sahnenin varlıklarında aranır.
        const size_t liveCount = merged.Entities().size();
        std::unordered_map<std::string, int> occurrences;
        for (const Nebula::Entity& src : next.Entities())
        {
            if (src.celestial) continue;
            const int occurrence = occurrences[src.name]++;
            Nebula::Entity* same = nullptr;
            for (size_t i = 0, k = 0; i < liveCount; ++i)
            {
                Nebula::Entity& e = merged.Entities()[i];
                if (e.name == src.name && static_cast<int>(k++) == occurrence) { same = &e; break; }
            }
            if (same)
            {
                // Ortak varlık (oyuncunun aracı): modeli ve durumu canlıdan; bölümün betiği ve otonom programları sonrakinden.
                if (src.script) same->script = src.script;
                if (src.vehicle && same->vehicle)
                {
                    Nebula::VehicleComponent& v = *same->vehicle;
                    v.ascent = src.vehicle->ascent;
                    v.maneuvers = src.vehicle->maneuvers;
                    v.entry = src.vehicle->entry;
                    // Denetim değerleri sonraki bölümden; RCS eyleyicileri birleşik sahnedeki iticilerden yeniden bağlanır
                    // (VehicleController::BindRcs): sonraki bölümde eklenen itici varlıkları da dinamiğe girer.
                    v.spec.radius = src.vehicle->spec.radius;   // aracın kendi eylemsizlik silindiri
                    v.spec.height = src.vehicle->spec.height;
                    v.spec.translateThrust = src.vehicle->spec.translateThrust;
                    v.spec.maxTorque = src.vehicle->spec.maxTorque;
                    v.spec.maxRate = src.vehicle->spec.maxRate;
                    v.spec.rcsThruster = src.vehicle->spec.rcsThruster;
                    v.spec.rcsIsp = src.vehicle->spec.rcsIsp;
                    v.spec.coastSunTail = src.vehicle->spec.coastSunTail;
                    for (int k = 0; k < 3; ++k) v.spec.holdDeadband[k] = src.vehicle->spec.holdDeadband[k];
                    v.spec.holdRateDeadband = src.vehicle->spec.holdRateDeadband;
                    v.chaseAxes = src.vehicle->chaseAxes;   // takip kamerası eksenleri (kalkışta dikey yığın, yörüngede Orion)
                    for (int k = 0; k < 3; ++k) { v.chaseForward[k] = src.vehicle->chaseForward[k]; v.chaseUp[k] = src.vehicle->chaseUp[k]; }
                    v.chasePitchDeg = src.vehicle->chasePitchDeg;
                    v.chaseSideDeg = src.vehicle->chaseSideDeg;
                    v.spec.rcs = Nebula::Actuators::Set{};
                    v.rcsEntities.clear();
                    v.rcsBound = false;
                    v.state.rcsLevels.clear();
                }
                continue;
            }
            // Yalnız sonraki bölümde olan: eklenir.
            Nebula::Entity& dst = merged.CreateEntity(src.name);
            const Nebula::EntityId id = dst.id;
            dst = src;
            dst.id = id;
            if (dst.appendage)
            {
                if (dst.appendage->deployStart >= 0.0) dst.appendage->deployStart += out.shift;
                continue;   // konumu ebeveynden (Appendages::Update)
            }
            if (dst.thruster) continue;   // aracı izler (Thrusters)
            double ri[3], vi[3];
            ToInertial(fn, src, ri, vi);
            if (Free(src) && !nextCarried.count(src.name))
            {
                // Yörüngedeki konuk: iki cisim (Kepler, evrensel değişken; Curtis Alg. 3.4) ile canlı ana.
                Nebula::Kepler::State s0, s1;
                for (int k = 0; k < 3; ++k) { s0.r[k] = ri[k]; s0.v[k] = vi[k]; }
                if (!Nebula::Kepler::Propagate(mu, s0, dt, s1)) continue;
                for (int k = 0; k < 3; ++k)
                {
                    ri[k] = s1.r[k] + (anchor ? anchorLive[k] - anchorNext[k] : 0.0);
                    vi[k] = s1.v[k] + (anchor ? anchorLive[3 + k] - anchorNext[3 + k] : 0.0);
                }
            }
            FromInertial(fl, ri, vi, dst);
            Rotate(guestRot, dst);
        }

        next = std::move(merged);
        CF::Update(next, jdLive);
        Nebula::Appendages::Update(next, liveTime, 0.0);
        out.ok = true;   // canlı eksenler korunur: rotation birim
        return out;
    }
}
