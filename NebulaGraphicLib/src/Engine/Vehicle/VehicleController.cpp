#include "VehicleController.h"
#include "CabinWalk.h"

#include "Appendages.h"
#include "../Effects/ExhaustEffects.h"
#include "../Physics/StandardAtmosphere.h"

#include "PilotAssist.h"
#include "Thrusters.h"
#include "../Physics/CelestialFrame.h"
#include "../Physics/CapsuleContact.h"
#include "../Physics/Ephemeris.h"

#include <algorithm>
#include <cmath>

namespace Nebula::VehicleController
{
    namespace
    {
        // Yakalama zarfı (androjen halka; NASA IDSS, Rev. E §3.2'deki ilk temas koşullarından gevşek tutulur):
        constexpr double ContactTolerance = 0.02;   // m: kapı yüzeyleri arası eksenel boşluk
        constexpr double RingRadius = 0.8;          // m: halka teması (bunun dışında kapılar değmez)
        constexpr double CaptureLateral = 0.3;      // m
        constexpr double CaptureAngleDeg = 10.0;
        constexpr double CaptureClosing = 0.15;     // m/s
        constexpr double Restitution = 0.5;         // zarf dışı temasta halka çarpması (Newton çarpma yasası)
        constexpr double SeparationSpeed = 0.1;     // m/s: ayrılma yayları
        // Elle kumanda ölçeği (hassas kip): LM'de RATE SCALE 25°/s ↔ 5°/s; burada en büyük hızın beşte biri.
        constexpr double FineRateFraction = 0.2;
        constexpr double FineTranslateFraction = 0.25;

        Entity* FindNamed(Scene& scene, const std::string& name)
        {
            if (name.empty()) return nullptr;
            for (Entity& e : scene.Entities()) if (e.name == name) return &e;
            return nullptr;
        }

        // Otonom yaklaşma: kazanılacak hız → gövde ekseninde öteleme komutu (elle öteleme girdisi yoksa).
        void RendezvousTranslate(const VehicleComponent& v, const PilotAssist& pilot, const double R[9], double mass, VehicleCommand& cmd)
        {
            double g[3], thrust[3];
            VehicleDynamics::TranslateThrustAxes(v.spec, thrust);
            if (cmd.HasTranslate() || std::min({ thrust[0], thrust[1], thrust[2] }) <= 0.0 || !pilot.RendezvousCommand(g)) return;
            for (int k = 0; k < 3; ++k)
            {
                const double body = R[k] * g[0] + R[3 + k] * g[1] + R[6 + k] * g[2];   // Rᵀ g
                cmd.translate[k] = float(std::clamp(body * mass / (1.0 * thrust[k]), -1.0, 1.0));   // τ = 1 s
            }
        }

        void Initialize(Entity& e)
        {
            VehicleComponent& v = *e.vehicle;
            if (v.initialized) return;
            double R[9] = {};
            RotationMatrix(e.transform, R);
            v.state = VehicleDynamics::Initial(v.spec, R);
            v.initialized = true;
            for (double& f : v.appliedForce) f = 0.0;
        }

        // RCS eyleyicileri: araca bağlı grup 0 iticileri (konum kütle merkezine göre, itki yoksa rcsThruster, Isp rcsIsp).
        // Bir kez kurulur; dinamik kuvvet ve torku bunlardan türetir, alevler aynı düzeylerle yanar.
        void BindRcs(Scene& scene, Entity& e)
        {
            VehicleComponent& v = *e.vehicle;
            if (v.rcsBound) return;
            v.rcsBound = true;
            std::vector<Actuators::Actuator> items;
            v.rcsEntities.clear();
            for (const Entity& t : scene.Entities())
            {
                if (!t.active || !t.thruster || t.thruster->group != 0 || t.thruster->vehicle != e.name) continue;
                Actuators::Actuator a = Thrusters::ToActuator(*t.thruster, v.spec.rcsThruster);
                a.isp = v.spec.rcsIsp;
                items.push_back(a);
                v.rcsEntities.push_back(t.id);
            }
            v.spec.rcs.Assign(std::move(items));
        }

        // Bağlı katları araca göre konumla: gövde −Y yönünde offset, aynı yönelim ve hız.
        void PlaceStages(Scene& scene, const Entity& e, const double R[9])
        {
            const VehicleComponent& v = *e.vehicle;
            const Geometry::Vec3 euler = EulerZYX(R);
            for (size_t i = v.state.firstAttached; i < v.spec.stages.size(); ++i)
            {
                Entity* s = FindNamed(scene, v.spec.stages[i].entity);
                if (!s) continue;
                const StageSpec& st = v.spec.stages[i];
                const double o = -st.offset, sx = st.side[0], sz = st.side[1];
                const Geometry::DVec3& p = e.transform.position;
                s->transform.position = Geometry::DVec3{ p.x + R[0] * sx + R[1] * o + R[2] * sz, p.y + R[3] * sx + R[4] * o + R[5] * sz,
                    p.z + R[6] * sx + R[7] * o + R[8] * sz };
                s->transform.rotationDeg = euler;
                if (s->rigidBody && e.rigidBody)
                    for (int k = 0; k < 3; ++k) s->rigidBody->velocity[k] = e.rigidBody->velocity[k];
            }
        }

        // Ayrılan katlar kendi kütlesiyle serbest kalır. Ayırma yayları/motorları: alttaki kat 0,5 m/s geri (gövde −Y),
        // yan kat ayrıca yanal 0,5 m/s dışa (gövde X–Z'deki konumu yönünde).
        void ApplyConfiguration(VehicleComponent& v, const VehicleConfiguration& c)
        {
            v.spec.radius = c.radius;
            v.spec.height = c.height;
            v.spec.maxRate = c.maxRate;
            v.spec.coastSunTail = c.coastSunTail;
            v.spec.holdRateDeadband = c.holdRateDeadband;
            for (int k = 0; k < 3; ++k)
            {
                v.spec.holdDeadband[k] = c.holdDeadband[k];
                v.chaseForward[k] = static_cast<float>(c.chaseForward[k]);
                v.chaseUp[k] = static_cast<float>(c.chaseUp[k]);
            }
            v.chaseAxes = true;
            v.chasePitchDeg = static_cast<float>(c.chasePitchDeg);
            v.chaseSideDeg = static_cast<float>(c.chaseSideDeg);
            ++v.configuration;
        }

        void ReleaseStages(Scene& scene, Entity& e, int first, int count)
        {
            VehicleComponent& v = *e.vehicle;
            double R[9] = {};
            VehicleDynamics::BodyToWorld(v.state, R);
            for (int index = first; index >= 0 && index < first + count; ++index)
            {
                const StageSpec& st = v.spec.stages[index];
                Entity* s = FindNamed(scene, st.entity);
                if (!s || !s->rigidBody || !e.rigidBody) continue;
                s->rigidBody->mass = st.dryMass + v.state.stageFuel[index];
                if (VehicleDynamics::HasFreeFlight(st))
                {
                    // Fiziksel ayrılma: kat aracın hızı, yönelimi ve açısal hızıyla serbest kalır; ayırma motorları ve hava
                    // kuvvetleri FreeStageStep'te (her fizik adımında).
                    for (int k = 0; k < 3; ++k) s->rigidBody->velocity[k] = e.rigidBody->velocity[k];
                    v.freeStages.push_back(VehicleDynamics::ReleaseStage(st, index, v.state));
                    continue;
                }
                const double sn = std::hypot(st.side[0], st.side[1]);
                const double ox = sn > 0.0 ? st.side[0] / sn : 0.0, oz = sn > 0.0 ? st.side[1] / sn : 0.0;
                for (int k = 0; k < 3; ++k)
                    s->rigidBody->velocity[k] = e.rigidBody->velocity[k] - R[k * 3 + 1] * 0.5 + (R[k * 3] * ox + R[k * 3 + 2] * oz) * 0.5;
            }
            for (int index = std::max(first, 0); index < first + count && index < static_cast<int>(v.spec.stages.size()); ++index)
                if (v.spec.stages[static_cast<size_t>(index)].after) ApplyConfiguration(v, *v.spec.stages[static_cast<size_t>(index)].after);
        }

        // ---- Ayrılmış katların çarpışması (Physics/CapsuleContact.h) ----------------------------------------------------
        // Gövdeler: araç (kendi kapsülleri + bağlı katlar; kütle merkezi varlığın kökeni, eylemsizlik VehicleDynamics::Inertia)
        // ve her serbest kat (kendi kapsülleri; merkez katın merkezi, eylemsizlik FreeStageInertia). Dönme hızları gövde
        // ekseninde saklanır; darbe dünya ekseninde hesaplanıp geri çevrilir.
        void StageHull(const StageSpec& st, std::vector<HullCapsule>& out)
        {
            out = st.hull;
            if (out.empty() && st.bodyDiameter > 0.0 && st.bodyLength > 0.0)
                out.push_back(HullCapsule{ -0.5 * st.bodyLength, 0.5 * st.bodyLength, 0.5 * st.bodyDiameter, 0.0, 0.0 });
        }

        // Gövde eksenindeki kapsülü dünyaya: merkez c (gövde ekseninde kayma o), dönüş R.
        CapsuleContact::Capsule ToWorld(const HullCapsule& h, const double o[3], const Geometry::DVec3& origin, const double R[9])
        {
            CapsuleContact::Capsule c;
            c.radius = h.radius;
            const double r = std::min(h.radius, 0.5 * std::fabs(h.y1 - h.y0));
            const double ya = std::min(h.y0, h.y1) + r, yb = std::max(h.y0, h.y1) - r;   // eksen uçları (yarıküreler içeride)
            const double pa[3] = { o[0] + h.x, o[1] + ya, o[2] + h.z }, pb[3] = { o[0] + h.x, o[1] + yb, o[2] + h.z };
            const double base[3] = { origin.x, origin.y, origin.z };
            for (int k = 0; k < 3; ++k)
            {
                c.a[k] = base[k] + R[k * 3] * pa[0] + R[k * 3 + 1] * pa[1] + R[k * 3 + 2] * pa[2];
                c.b[k] = base[k] + R[k * 3] * pb[0] + R[k * 3 + 1] * pb[1] + R[k * 3 + 2] * pb[2];
            }
            return c;
        }

        struct HullBody
        {
            Entity* entity = nullptr;
            FreeStageState* free = nullptr;   // nullptr: aracın kendisi
            double R[9] = {};
            double inertia[3] = {};
            double inverseBody[9] = {};            // serbest kat: tam ters tensör (gövde ekseni)
            std::vector<CapsuleContact::Capsule> capsules;
            CapsuleContact::Body body;
        };

        void StageContacts(Scene& scene, Entity& e)
        {
            VehicleComponent& v = *e.vehicle;
            if (v.freeStages.empty() || !e.rigidBody) return;
            std::vector<HullBody> bodies;
            {
                HullBody hb;
                hb.entity = &e;
                VehicleDynamics::BodyToWorld(v.state, hb.R);
                VehicleDynamics::Inertia(v.spec, v.state, hb.inertia);
                const double zero[3] = { 0, 0, 0 };
                for (const HullCapsule& h : v.spec.hull) hb.capsules.push_back(ToWorld(h, zero, e.transform.position, hb.R));
                std::vector<HullCapsule> hull;
                for (size_t i = v.state.firstAttached; i < v.spec.stages.size(); ++i)
                {
                    const StageSpec& st = v.spec.stages[i];
                    StageHull(st, hull);
                    const double o[3] = { st.side[0], -st.offset, st.side[1] };
                    for (const HullCapsule& h : hull) hb.capsules.push_back(ToWorld(h, o, e.transform.position, hb.R));
                }
                bodies.push_back(std::move(hb));
            }
            for (FreeStageState& fs : v.freeStages)
            {
                const StageSpec& st = v.spec.stages[fs.stage];
                Entity* s = FindNamed(scene, st.entity);
                if (!s || !s->active || !s->rigidBody) continue;
                HullBody hb;
                hb.entity = s;
                hb.free = &fs;
                VehicleState tmp;
                for (int k = 0; k < 4; ++k) tmp.q[k] = fs.q[k];
                VehicleDynamics::BodyToWorld(tmp, hb.R);
                double Ib[9];
                VehicleDynamics::FreeStageInertiaTensor(st, s->rigidBody->mass, Ib, hb.inverseBody);
                std::vector<HullCapsule> hull;
                StageHull(st, hull);
                const double zero[3] = { 0, 0, 0 };
                for (const HullCapsule& h : hull) hb.capsules.push_back(ToWorld(h, zero, s->transform.position, hb.R));
                if (!hb.capsules.empty()) bodies.push_back(std::move(hb));
            }
            for (HullBody& b : bodies)
            {
                const RigidBodyComponent& rb = *b.entity->rigidBody;
                const double omega[3] = { b.free ? b.free->omega[0] : v.state.omega[0], b.free ? b.free->omega[1] : v.state.omega[1],
                    b.free ? b.free->omega[2] : v.state.omega[2] };
                const Geometry::DVec3& p = b.entity->transform.position;
                b.body.x[0] = p.x; b.body.x[1] = p.y; b.body.x[2] = p.z;
                for (int k = 0; k < 3; ++k)
                {
                    b.body.v[k] = rb.velocity[k];
                    b.body.w[k] = b.R[k * 3] * omega[0] + b.R[k * 3 + 1] * omega[1] + b.R[k * 3 + 2] * omega[2];
                }
                b.body.invMass = rb.mass > 0.0 && !rb.kinematic ? 1.0 / rb.mass : 0.0;
                if (b.body.invMass > 0.0)
                {
                    if (b.free) CapsuleContact::WorldInverseInertiaTensor(b.R, b.inverseBody, b.body.invInertia);
                    else CapsuleContact::WorldInverseInertia(b.R, b.inertia, b.body.invInertia);
                }
            }
            const double restitution = std::clamp(scene.environment.restitution, 0.0, 1.0);
            constexpr double Friction = 0.3, Slop = 0.005;   // μ (metal–metal, kuru), sızma toleransı (m)
            for (size_t i = 0; i < bodies.size(); ++i)
                for (size_t j = i + 1; j < bodies.size(); ++j)
                {
                    HullBody& a = bodies[i];
                    HullBody& b = bodies[j];
                    if (a.body.invMass == 0.0 && b.body.invMass == 0.0) continue;
                    bool touching = false;
                    for (const auto& ca : a.capsules)
                        for (const auto& cb : b.capsules)
                        {
                            const CapsuleContact::Contact c = CapsuleContact::Test(ca, cb);
                            if (!c.hit) continue;
                            touching = true;
                            // Ayrılırken iç içe olan kat (araçla çifti) bir kez ayrılana dek denenmez.
                            if (a.free == nullptr && !b.free->clearOfParent) continue;
                            const double jn = CapsuleContact::ResolveImpulse(a.body, b.body, c, restitution, Friction);
                            double da[3], db[3];
                            CapsuleContact::SeparationShift(a.body, b.body, c, Slop, da, db);
                            for (int k = 0; k < 3; ++k) { a.body.x[k] += da[k]; b.body.x[k] += db[k]; }
                            for (HullBody* hb : { &a, &b })
                            {
                                const double* d = hb == &a ? da : db;
                                Geometry::DVec3& pos = hb->entity->transform.position;
                                pos.x += d[0]; pos.y += d[1]; pos.z += d[2];
                                if (hb->free)
                                {
                                    ++hb->free->contacts;
                                    hb->free->contactImpulse = std::max(hb->free->contactImpulse, jn);
                                }
                            }
                        }
                    if (a.free == nullptr && !touching) b.free->clearOfParent = true;
                }
            // Hızları geri yaz (açısal: dünya → gövde, ωᵦ = Rᵀ ω).
            for (HullBody& b : bodies)
            {
                if (b.body.invMass == 0.0) continue;
                for (int k = 0; k < 3; ++k) b.entity->rigidBody->velocity[k] = b.body.v[k];
                double* omega = b.free ? b.free->omega : v.state.omega;
                for (int k = 0; k < 3; ++k) omega[k] = b.R[k] * b.body.w[0] + b.R[3 + k] * b.body.w[1] + b.R[6 + k] * b.body.w[2];
            }
            // Araç gövdesi kaydıysa bağlı katları yeniden konumla.
            PlaceStages(scene, e, bodies.front().R);
        }

        void SeparateStage(Scene& scene, Entity& e)
        {
            VehicleComponent& v = *e.vehicle;
            int count = 0;
            const int index = VehicleDynamics::Separate(v.spec, v.state, &count);
            if (index < 0) return;
            ReleaseStages(scene, e, index, count);
            if (e.rigidBody) e.rigidBody->mass = VehicleDynamics::TotalMass(v.spec, v.state);
        }
    }

    Geometry::Vec3 EulerZYX(const double m[9])
    {
        constexpr double Deg = 180.0 / 3.14159265358979323846;
        const double beta = std::asin(std::clamp(-m[6], -1.0, 1.0));
        const double alpha = std::atan2(m[7], m[8]);
        const double gamma = std::atan2(m[3], m[0]);
        return { float(alpha * Deg), float(beta * Deg), float(gamma * Deg) };
    }

    void BeginFrame(Scene& scene, Entity& e, const VehicleCommand& command, PilotAssist* pilot, double time)
    {
        if (!e.vehicle) return;
        Initialize(e);
        VehicleComponent& v = *e.vehicle;
        v.command = command;
        v.burnEnd = command.burnTime >= 0.0 ? time + command.burnTime : -1.0;
        if (command.fineControl >= 0) v.fineControl = command.fineControl == 1;
        if (command.separateStage)
        {
            if (v.matedTo != InvalidEntity) Undock(scene, e, pilot);   // kenetliyken G: ayrıl
            else SeparateStage(scene, e);
        }
        v.command.separateStage = false;   // ayrık istek: fizik adımlarında tekrar uygulanmaz
        if (pilot && pilot->vehicle == e.id)
        {
            // Güdümün temas uzaklığı ve kenetlenme sınırları kapılardan ve yakalama zarfından (her karede: yaklaşma hangi
            // yoldan başlatılırsa başlatılsın — O tuşu, betik, otonomi, dış — aynı değerler).
            const Entity* target = scene.Find(pilot->target);
            const double contact = target ? PortContactDistance(e, *target) : 0.0;
            if (contact > 0.0)
            {
                RendezvousSettings& rs = pilot->RendezvousConfig();
                rs.contactDistance = contact;
                rs.dockSpeedLimit = CaptureClosing;
                rs.dockLateralLimit = CaptureLateral;
            }
        }
        if (pilot)
        {
            if (command.attitudeMode >= 0 && command.attitudeMode < static_cast<int>(AttitudeMode::Count))
                pilot->SetMode(static_cast<AttitudeMode>(command.attitudeMode));
            if (command.hasDirection && !command.HasRotate())
            {
                // Yön komutu: kip bir kez değişir (tutulan yönelim korunur), yön her karede güncellenir.
                if (pilot->mode != AttitudeMode::Direction) pilot->SetMode(AttitudeMode::Direction);
                for (int k = 0; k < 3; ++k) pilot->commandDirection[k] = command.direction[k];
            }
            if (command.cycleTarget != 0) pilot->CycleTarget(scene, command.cycleTarget);
            if (command.clearPlan) pilot->ClearPlan();
            if (command.makePlan) pilot->MakePlan(scene, time);
            if (command.stopRendezvous) pilot->StopRendezvous();
            if (command.startRendezvous && v.matedTo == InvalidEntity) pilot->StartRendezvous(time);
            if (pilot->vehicle == e.id && command.HasRotate()) pilot->ManualOverride();
        }
        // Karenin başındaki itki dış kuvvete yazılır (zaman hızlandırma ray kademesine izin verip vermemeyi buna bakarak
        // seçer); fizik adımları (StepPhysics) bunu adım adım günceller.
        if (e.rigidBody && v.matedTo == InvalidEntity)
        {
            VehicleCommand cmd = v.command;
            double R[9] = {};
            VehicleDynamics::BodyToWorld(v.state, R);
            if (pilot && pilot->vehicle == e.id) RendezvousTranslate(v, *pilot, R, VehicleDynamics::TotalMass(v.spec, v.state), cmd);
            if (v.fineControl) for (float& t : cmd.translate) t *= float(FineTranslateFraction);
            const bool ownFuel = v.state.fuel > 0.0;
            double tt[3];
            VehicleDynamics::TranslateThrustAxes(v.spec, tt);
            if (!ownFuel) tt[0] = tt[1] = tt[2] = 0.0;
            const double main = std::clamp(double(cmd.throttle), 0.0, 1.0) * VehicleDynamics::EngineThrust(v.spec, v.state);
            const double fb[3] = { cmd.translate[0] * tt[0], main + cmd.translate[1] * tt[1], cmd.translate[2] * tt[2] };
            for (int i = 0; i < 3; ++i)
            {
                const double f = R[i * 3] * fb[0] + R[i * 3 + 1] * fb[1] + R[i * 3 + 2] * fb[2];
                e.rigidBody->externalForce[i] += f - v.appliedForce[i];
                v.appliedForce[i] = f;
            }
        }
    }

    namespace
    {
        void Mul(const double A[9], const double B[9], double C[9])
        {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) C[i * 3 + j] = A[i * 3] * B[j] + A[i * 3 + 1] * B[3 + j] + A[i * 3 + 2] * B[6 + j];
        }
        void MulT(const double A[9], const double B[9], double C[9])   // Aᵀ B
        {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) C[i * 3 + j] = A[i] * B[j] + A[3 + i] * B[3 + j] + A[6 + i] * B[6 + j];
        }
        void Apply(const double R[9], const double x[3], double y[3])
        {
            for (int i = 0; i < 3; ++i) y[i] = R[i * 3] * x[0] + R[i * 3 + 1] * x[1] + R[i * 3 + 2] * x[2];
        }
        void ApplyT(const double R[9], const double x[3], double y[3])
        {
            for (int i = 0; i < 3; ++i) y[i] = R[i] * x[0] + R[3 + i] * x[1] + R[6 + i] * x[2];
        }
        void Cross(const double a[3], const double b[3], double c[3])
        {
            c[0] = a[1] * b[2] - a[2] * b[1]; c[1] = a[2] * b[0] - a[0] * b[2]; c[2] = a[0] * b[1] - a[1] * b[0];
        }
        double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        // Rodrigues: φ dönme vektörü (rad) → dönme matrisi.
        void Rotation(const double phi[3], double R[9])
        {
            const double t = std::sqrt(Dot(phi, phi));
            for (int k = 0; k < 9; ++k) R[k] = (k % 4 == 0) ? 1.0 : 0.0;
            if (t < 1e-15) return;
            const double k[3] = { phi[0] / t, phi[1] / t, phi[2] / t };
            const double c = std::cos(t), s = std::sin(t), C = 1.0 - c;
            R[0] = c + k[0] * k[0] * C;        R[1] = k[0] * k[1] * C - k[2] * s; R[2] = k[0] * k[2] * C + k[1] * s;
            R[3] = k[1] * k[0] * C + k[2] * s; R[4] = c + k[1] * k[1] * C;        R[5] = k[1] * k[2] * C - k[0] * s;
            R[6] = k[2] * k[0] * C - k[1] * s; R[7] = k[2] * k[1] * C + k[0] * s; R[8] = c + k[2] * k[2] * C;
        }
        void Pos(const Entity& e, double p[3]) { p[0] = e.transform.position.x; p[1] = e.transform.position.y; p[2] = e.transform.position.z; }
        void SetPos(Entity& e, const double p[3]) { e.transform.position = Geometry::DVec3{ p[0], p[1], p[2] }; }

        // Cismin yönelimi (gövde → dünya) ve dünya ekseninde açısal hızı.
        void Pose(const Entity& e, double R[9], double w[3])
        {
            if (e.vehicle && e.vehicle->initialized)
            {
                VehicleDynamics::BodyToWorld(e.vehicle->state, R);
                Apply(R, e.vehicle->state.omega, w);
            }
            else { RotationMatrix(e.transform, R); w[0] = w[1] = w[2] = 0.0; }
        }
        double MassOf(const Entity& e)
        {
            if (e.vehicle && e.vehicle->initialized) return VehicleDynamics::TotalMass(e.vehicle->spec, e.vehicle->state);
            return e.rigidBody ? e.rigidBody->mass : 0.0;
        }

        // ---- Kenetlenme (temas → yakalama → sert bağlantı) ---- (zarf sabitleri dosya başında)

        struct PortWorld { double p[3]; double n[3]; double v[3]; };
        PortWorld PortOf(const Entity& e)
        {
            PortWorld w;
            double R[9], om[3];
            Pose(e, R, om);
            const double pb[3] = { e.dockingPort->position[0], e.dockingPort->position[1], e.dockingPort->position[2] };
            const double ab[3] = { e.dockingPort->axis[0], e.dockingPort->axis[1], e.dockingPort->axis[2] };
            double r[3], c[3], x[3];
            Apply(R, pb, r);
            Apply(R, ab, w.n);
            const double ln = std::sqrt(Dot(w.n, w.n));
            for (double& q : w.n) q /= ln;
            Pos(e, x);
            Cross(om, r, c);
            for (int k = 0; k < 3; ++k)
            {
                w.p[k] = x[k] + r[k];
                w.v[k] = (e.rigidBody ? e.rigidBody->velocity[k] : 0.0) + c[k];
            }
            return w;
        }

        // Sert bağlantı: a (araç) b'ye. Momentum korunarak ortak hız (tam esnek olmayan çarpışma), halka geri çekilip
        // eksenleri hizalar (a'nın kapı ekseni b'ninkine ters, kapı merkezleri çakışık), b'nin kütle ve eylemsizliğine
        // a eklenir (yığın kütle merkezine göre paralel eksen teoremi).
        void Capture(Entity& a, Entity& b, PilotAssist* pilot)
        {
            VehicleComponent& v = *a.vehicle;
            const double ma = MassOf(a), mb = MassOf(b);
            for (int k = 0; k < 3; ++k)
            {
                const double vc = (ma * a.rigidBody->velocity[k] + mb * b.rigidBody->velocity[k]) / (ma + mb);
                a.rigidBody->velocity[k] = b.rigidBody->velocity[k] = vc;
            }
            const PortWorld pa = PortOf(a), pb = PortOf(b);
            // a'yı en küçük dönmeyle hizala: na → −nb
            double axis[3];
            const double want[3] = { -pb.n[0], -pb.n[1], -pb.n[2] };
            Cross(pa.n, want, axis);
            const double sn = std::sqrt(Dot(axis, axis)), cs = Dot(pa.n, want);
            const double ang = std::atan2(sn, cs);
            double phi[3] = { 0, 0, 0 };
            if (sn > 1e-12) for (int k = 0; k < 3; ++k) phi[k] = axis[k] / sn * ang;
            double Q[9], Ra[9], Ra2[9], Rb[9], wb[3];
            Rotation(phi, Q);
            VehicleDynamics::BodyToWorld(v.state, Ra);
            Mul(Q, Ra, Ra2);
            VehicleDynamics::SetBodyToWorld(v.state, Ra2);
            const double portBody[3] = { a.dockingPort->position[0], a.dockingPort->position[1], a.dockingPort->position[2] };
            double r[3], xa[3], xb[3];
            Apply(Ra2, portBody, r);
            for (int k = 0; k < 3; ++k) xa[k] = pb.p[k] - r[k];
            SetPos(a, xa);
            a.transform.rotationDeg = EulerZYX(Ra2);
            Pose(b, Rb, wb);
            Pos(b, xb);
            const double d[3] = { xa[0] - xb[0], xa[1] - xb[1], xa[2] - xb[2] };
            ApplyT(Rb, d, v.mateOffset);
            MulT(Rb, Ra2, v.mateRotation);
            ApplyT(Ra2, wb, v.state.omega);
            v.matedTo = b.id;
            for (double& f : v.appliedForce) f = 0.0;

            // Yığın: b'nin gövde ekseninde, yığın kütle merkezine göre (köşegen; kapılar eksen üzerinde iken tam).
            double ia[3];
            VehicleDynamics::Inertia(v.spec, v.state, ia);
            double iaB[3] = { 0, 0, 0 };   // a'nın eylemsizliği b eksenlerinde (köşegen)
            for (int i = 0; i < 3; ++i)
                for (int k = 0; k < 3; ++k) iaB[i] += v.mateRotation[i * 3 + k] * v.mateRotation[i * 3 + k] * ia[k];
            const double* o = v.mateOffset;
            double c[3], dc[3];
            for (int k = 0; k < 3; ++k) { c[k] = ma * o[k] / (ma + mb); dc[k] = o[k] - c[k]; }
            const double c2 = Dot(c, c), dc2 = Dot(dc, dc);
            for (int k = 0; k < 3; ++k)
                v.mateInertia[k] = mb * (c2 - c[k] * c[k]) + iaB[k] + ma * (dc2 - dc[k] * dc[k]);
            v.mateMass = ma;
            if (b.vehicle)
            {
                b.vehicle->state.attachedMass += ma;
                for (int k = 0; k < 3; ++k) b.vehicle->state.attachedInertia[k] += v.mateInertia[k];
                b.rigidBody->mass = VehicleDynamics::TotalMass(b.vehicle->spec, b.vehicle->state);
            }
            else b.rigidBody->mass += ma;
            if (pilot && pilot->vehicle == a.id) pilot->SetMode(AttitudeMode::Manual);
        }

        void FollowMate(Scene& scene, Entity& a)
        {
            VehicleComponent& v = *a.vehicle;
            Entity* b = scene.Find(v.matedTo);
            if (!b || !b->rigidBody) { v.matedTo = InvalidEntity; return; }
            double Rb[9], wb[3], xb[3], r[3], c[3], x[3], Ra[9];
            Pose(*b, Rb, wb);
            Pos(*b, xb);
            Apply(Rb, v.mateOffset, r);
            Cross(wb, r, c);
            for (int k = 0; k < 3; ++k) { x[k] = xb[k] + r[k]; a.rigidBody->velocity[k] = b->rigidBody->velocity[k] + c[k]; }
            SetPos(a, x);
            Mul(Rb, v.mateRotation, Ra);
            VehicleDynamics::SetBodyToWorld(v.state, Ra);
            ApplyT(Ra, wb, v.state.omega);
            a.transform.rotationDeg = EulerZYX(Ra);
            for (int k = 0; k < 3; ++k)
            {
                a.rigidBody->externalForce[k] -= v.appliedForce[k];
                v.appliedForce[k] = 0.0;
            }
            v.state.throttle = 0.0f;
            for (int k = 0; k < 3; ++k) v.state.translate[k] = v.state.rotate[k] = 0.0f;
        }

        // Kapı teması: zarf içindeyse yakalama, değilse halka çarpması (eksen boyunca itki, e = 0,5).
        void PortContacts(Scene& scene, PilotAssist* pilot)
        {
            for (Entity& a : scene.Entities())
            {
                if (!a.active || !a.vehicle || !a.dockingPort || !a.rigidBody || a.vehicle->matedTo != InvalidEntity) continue;
                for (Entity& b : scene.Entities())
                {
                    if (&a == &b || !b.active || !b.dockingPort || !b.rigidBody) continue;
                    if (b.vehicle && b.vehicle->matedTo != InvalidEntity) continue;
                    // Hafif olan ağıra bağlanır (eşitse büyük kimlikli): her çift bir kez, tek yönde denetlenir.
                    const double ma0 = MassOf(a), mb0 = MassOf(b);
                    if (ma0 > mb0 || (ma0 == mb0 && a.id < b.id)) continue;
                    const PortWorld pa = PortOf(a), pb = PortOf(b);
                    const double d[3] = { pa.p[0] - pb.p[0], pa.p[1] - pb.p[1], pa.p[2] - pb.p[2] };
                    const double axial = Dot(d, pb.n);
                    if (!a.vehicle->dockArmed)
                    {
                        if (axial > 0.3) a.vehicle->dockArmed = true;
                        continue;
                    }
                    const double lat[3] = { d[0] - axial * pb.n[0], d[1] - axial * pb.n[1], d[2] - axial * pb.n[2] };
                    const double lateral = std::sqrt(Dot(lat, lat));
                    if (axial > ContactTolerance || axial < -1.0 || lateral > RingRadius) continue;
                    const double vr[3] = { pa.v[0] - pb.v[0], pa.v[1] - pb.v[1], pa.v[2] - pb.v[2] };
                    const double vn = Dot(vr, pb.n);   // < 0: yaklaşıyor
                    const double angle = std::acos(std::clamp(-Dot(pa.n, pb.n), -1.0, 1.0)) * 57.29577951308232;
                    if (-vn <= CaptureClosing && lateral <= CaptureLateral && angle <= CaptureAngleDeg)
                    {
                        Capture(a, b, pilot);
                        break;
                    }
                    if (vn < 0.0)
                    {
                        const double ma = MassOf(a), mb = MassOf(b);
                        const double j = -(1.0 + Restitution) * vn / (1.0 / ma + 1.0 / mb);
                        for (int k = 0; k < 3; ++k)
                        {
                            a.rigidBody->velocity[k] += j / ma * pb.n[k];
                            b.rigidBody->velocity[k] -= j / mb * pb.n[k];
                        }
                    }
                }
            }
        }

        void HoldReferenceAt(const VehicleComponent& v, double time, double R[9])
        {
            double phi[3], Q[9];
            for (int k = 0; k < 3; ++k) phi[k] = v.holdRate[k] * (time - v.holdTime);
            Rotation(phi, Q);
            Mul(Q, v.holdReference, R);
        }
    }

    void PrepareFrame(Scene& scene, double time)
    {
        namespace CF = CelestialFrame;
        bool any = false;
        for (Entity& e : scene.Entities())
        {
            if (!e.active || !e.vehicle) continue;
            Initialize(e);
            BindRcs(scene, e);
            // GameplaySystem::PrePhysics dış kuvvetleri sıfırladı: aracın ve ayrılmış katlarının defteri de sıfırlanır (yoksa
            // sabit kuvvet f − f = 0 olur: ayırma motoru itkisi ve katın hava kuvveti ilk kareden sonra kaybolurdu).
            for (double& f : e.vehicle->appliedForce) f = 0.0;
            for (FreeStageState& fs : e.vehicle->freeStages)
                for (double& f : fs.applied) f = 0.0;
            any = any || e.vehicle->holdLvlh;
        }
        if (!any) return;
        const double jd = CF::JulianDate(scene.environment, time);
        const std::vector<CF::Attractor> list = CF::Attractors(scene, jd);
        const CF::FrameState f = CF::FrameAt(scene.environment, jd);
        for (Entity& e : scene.Entities())
        {
            if (!e.active || !e.vehicle || !e.vehicle->holdLvlh) continue;
            VehicleComponent& v = *e.vehicle;
            double r[3], vel[3];
            CF::OrbitState s;
            if (!CF::LocalState(scene, e, jd, r, vel) || !CF::OrbitStateAt(scene, list, f, r, vel, s)) continue;
            // LVLH (dünya eksenlerinde sütunlar): r̂ (radyal), ĥ × r̂ (V-bar), ĥ (yörünge normali)
            double h[3], er[3], ev[3], eh[3];
            Cross(s.r, s.v, h);
            const double rn = std::sqrt(Dot(s.r, s.r)), hn = std::sqrt(Dot(h, h));
            if (rn <= 0.0 || hn <= 0.0) continue;
            for (int k = 0; k < 3; ++k) { er[k] = s.r[k] / rn; eh[k] = h[k] / hn; }
            Cross(eh, er, ev);
            const double L[9] = { er[0], ev[0], eh[0], er[1], ev[1], eh[1], er[2], ev[2], eh[2] };
            if (!v.holdCaptured)
            {
                double R[9];
                VehicleDynamics::BodyToWorld(v.state, R);
                MulT(L, R, v.holdBodyToLvlh);
                v.holdCaptured = true;
            }
            Mul(L, v.holdBodyToLvlh, v.holdReference);
            for (int k = 0; k < 3; ++k) v.holdRate[k] = h[k] / (rn * rn);   // LVLH'nin açısal hızı (dairesel olmayanda anlık)
            v.holdTime = time;
        }
    }

    void StepPhysics(Scene& scene, PilotAssist* pilot, double time, double h, bool infiniteFuel)
    {
        for (Entity& e : scene.Entities())
        {
            if (!e.active || !e.vehicle || !e.rigidBody) continue;
            Initialize(e);
            VehicleComponent& v = *e.vehicle;
            if (v.matedTo != InvalidEntity) continue;   // bağlı araçlar ikinci geçişte taşıyıcıyı izler
            VehicleCommand cmd = v.command;
            if (v.burnEnd >= 0.0)
            {
                // Zamanlı kesme: kesmenin düştüğü adımda itki, adımın yanılan kesriyle ölçeklenir (aynı impuls ve yakıt).
                const float burning = static_cast<float>(std::clamp((v.burnEnd - time) / h, 0.0, 1.0));
                cmd.throttle *= burning;
                for (float& x : cmd.translate) x *= burning;
            }
            double R[9] = {};
            VehicleDynamics::BodyToWorld(v.state, R);
            const double mass = VehicleDynamics::TotalMass(v.spec, v.state);
            const bool assisted = pilot && pilot->vehicle == e.id;

            // Hareketli eklentiler (güneş paneli kanatları): adımın ortasındaki eylemsizlik, türevi ve göreli momentum.
            {
                Appendages::MassProperties mp;
                if (Appendages::BodyProperties(scene, e.name, time + 0.5 * h, mp))
                {
                    v.state.appendageMass = mp.mass;
                    for (int k = 0; k < 9; ++k) { v.state.appendageInertia[k] = mp.inertia[k]; v.state.appendageInertiaRate[k] = mp.inertiaRate[k]; }
                    for (int k = 0; k < 3; ++k) { v.state.appendageMomentum[k] = mp.momentum[k]; v.state.appendageMomentumRate[k] = mp.momentumRate[k]; }
                }
                else v.state.appendageMass = 0.0;
            }
            if (assisted) RendezvousTranslate(v, *pilot, R, mass, cmd);
            if (v.fineControl) for (float& t : cmd.translate) t *= float(FineTranslateFraction);   // hassas öteleme (ortalama itki)

            // Otomatik yönelim: pilot yardımcısının kipi ya da LVLH tutma; sürekli tork komutu, dinamikte PWPF darbelerine çevrilir.
            double u[3];
            bool hasAuto = false;
            AttitudeControlInput in;
            for (int k = 0; k < 9; ++k) in.bodyToWorld[k] = R[k];
            VehicleDynamics::Inertia(v.spec, v.state, in.inertia);
            VehicleDynamics::ControlTorqueAxes(v.spec, v.state, in.maxTorque, v.air.valid ? v.air.pressure : 0.0);
            for (int k = 0; k < 3; ++k) in.omega[k] = v.state.omega[k];
            in.axis[0] = 0.0; in.axis[1] = 1.0; in.axis[2] = 0.0;
            in.maxRate = v.spec.maxRate;
            if (cmd.HasRotate())
            {
                // Elle dönme: açısal hız komutu (RCAH, Apollo LM "rate command / attitude hold"): girdi [−1, 1] ×
                // hız ölçeği istenen gövde açısal hızıdır, dokunulmayan eksenlerde 0. Tork u = I (ω_c − ω) / (τ T_max),
                // τ = RateLoopTime (≤ 0,25 s); PWPF darbelerine çevrilir. Bırakınca pilot yardımcısı (SAS) o yönelimi tutar.
                const double scale = v.spec.maxRate * (v.fineControl ? FineRateFraction : 1.0);
                for (int k = 0; k < 3; ++k)
                {
                    const double wc = std::clamp(double(cmd.rotate[k]), -1.0, 1.0) * scale;
                    u[k] = std::clamp(in.inertia[k] * (wc - v.state.omega[k]) / (RateLoopTime(in.inertia[k], in.maxTorque[k]) * std::max(in.maxTorque[k], 1e-9)), -1.0, 1.0);
                    cmd.rotate[k] = 0.0f;
                }
                hasAuto = true;
            }
            else if (assisted) hasAuto = pilot->AttitudeCommand(scene, time, in, u);
            else if (cmd.hasDirection)
            {
                // Yön komutu (pilot yardımcısı olmayan araç: otonomi, betik, dış yapay zekâ): itki ekseni +Y verilen yöne.
                in.hasDirection = true;
                for (int k = 0; k < 3; ++k) in.direction[k] = cmd.direction[k];
                AttitudeControl(in, u);
                hasAuto = true;
            }
            else if (v.holdLvlh && v.holdCaptured && !cmd.HasRotate())
            {
                in.hasReference = true;
                HoldReferenceAt(v, time, in.reference);
                AttitudeControl(in, u);
                hasAuto = true;
            }

            // Hava (StandardAtmosphere.h): motorların dış basıncı ve sürükleme. Atmosfersiz sahnede ikisi de 0.
            const AirData air = Aerodynamics::Air(scene, e, time);
            v.air = air;
            const VehicleStepResult r = VehicleDynamics::Step(v.spec, v.state, cmd, hasAuto ? u : nullptr, h, infiniteFuel,
                air.valid ? air.pressure : 0.0);
            if (r.separated >= 0) ReleaseStages(scene, e, r.separated, r.separatedCount);
            double drag[3];
            Aerodynamics::Drag(air, v.spec.dragArea, drag);
            // İtki (ve sürükleme) bu adımın dış kuvveti: önceki adımın katkısı çıkarılır, yenisi eklenir (diğer kaynakların
            // kuvveti korunur).
            for (int k = 0; k < 3; ++k)
            {
                const double f = r.force[k] + drag[k];
                e.rigidBody->externalForce[k] += f - v.appliedForce[k];
                v.appliedForce[k] = f;
            }
            e.rigidBody->mass = VehicleDynamics::TotalMass(v.spec, v.state);
            double Rn[9];
            VehicleDynamics::BodyToWorld(v.state, Rn);
            e.transform.rotationDeg = EulerZYX(Rn);
            PlaceStages(scene, e, Rn);
        }
        // Ayrılmış katların serbest uçuşu: kuvvet rijit cismin dış kuvvetine (öncekinin yerine), yönelim Transform'a.
        for (Entity& e : scene.Entities())
        {
            if (!e.active || !e.vehicle) continue;
            for (FreeStageState& fs : e.vehicle->freeStages)
            {
                const StageSpec& st = e.vehicle->spec.stages[fs.stage];
                Entity* s = FindNamed(scene, st.entity);
                if (!s || !s->rigidBody || !s->active) continue;
                const AirData air = Aerodynamics::Air(scene, *s, time);
                double f[3];
                VehicleDynamics::FreeStageStep(st, fs, s->rigidBody->mass, air.airVelocity, air.valid ? air.density : 0.0, h, f);
                for (int k = 0; k < 3; ++k)
                {
                    s->rigidBody->externalForce[k] += f[k] - fs.applied[k];
                    fs.applied[k] = f[k];
                }
                VehicleState tmp;
                for (int k = 0; k < 4; ++k) tmp.q[k] = fs.q[k];
                double Rs[9];
                VehicleDynamics::BodyToWorld(tmp, Rs);
                s->transform.rotationDeg = EulerZYX(Rs);
            }
        }
        // Ayrılmış katlar ile araç arasındaki temaslar (kapsül gövdeler, dönmeli darbe).
        for (Entity& e : scene.Entities())
            if (e.active && e.vehicle && !e.vehicle->freeStages.empty()) StageContacts(scene, e);
        // Görsel efektler (duman, ayırma motorları): fiziği etkilemez.
        ExhaustEffects::Step(scene, time + h, h);
        // Kapı teması, ardından bağlı araçlar taşıyıcının bu adımdaki durumunu izler.
        PortContacts(scene, pilot);
        for (Entity& e : scene.Entities())
            if (e.active && e.vehicle && e.rigidBody && e.vehicle->matedTo != InvalidEntity) FollowMate(scene, e);
    }

    void Undock(Scene& scene, Entity& a, PilotAssist* pilot)
    {
        if (!a.vehicle || a.vehicle->matedTo == InvalidEntity) return;
        VehicleComponent& v = *a.vehicle;
        Entity* b = scene.Find(v.matedTo);
        v.matedTo = InvalidEntity;
        v.dockArmed = false;
        if (!b || !b->rigidBody || !a.rigidBody) return;
        if (b->vehicle)
        {
            b->vehicle->state.attachedMass = std::max(0.0, b->vehicle->state.attachedMass - v.mateMass);
            for (int k = 0; k < 3; ++k) b->vehicle->state.attachedInertia[k] = std::max(0.0, b->vehicle->state.attachedInertia[k] - v.mateInertia[k]);
            b->rigidBody->mass = VehicleDynamics::TotalMass(b->vehicle->spec, b->vehicle->state);
        }
        else b->rigidBody->mass = std::max(1e-6, b->rigidBody->mass - v.mateMass);
        v.mateMass = 0.0;
        // Ayrılma yayları: göreli hız SeparationSpeed, kapı ekseni boyunca, momentum korunur.
        const double ma = MassOf(a), mb = MassOf(*b);
        double n[3] = { 0, 1, 0 };
        if (b->dockingPort) { const PortWorld pb = PortOf(*b); for (int k = 0; k < 3; ++k) n[k] = pb.n[k]; }
        for (int k = 0; k < 3; ++k)
        {
            a.rigidBody->velocity[k] += mb / (ma + mb) * SeparationSpeed * n[k];
            b->rigidBody->velocity[k] -= ma / (ma + mb) * SeparationSpeed * n[k];
        }
        if (pilot && pilot->vehicle == a.id) { pilot->StopRendezvous(); pilot->SetMode(AttitudeMode::Coast); }
    }

    bool IsMated(const Entity& e) { return e.vehicle && e.vehicle->matedTo != InvalidEntity; }

    double PortContactDistance(const Entity& a, const Entity& b)
    {
        if (!a.dockingPort || !b.dockingPort) return 0.0;
        auto along = [](const DockingPortComponent& d) {
            const double n = std::sqrt(double(d.axis[0]) * d.axis[0] + double(d.axis[1]) * d.axis[1] + double(d.axis[2]) * d.axis[2]);
            return n > 0.0 ? (d.position[0] * d.axis[0] + d.position[1] * d.axis[1] + d.position[2] * d.axis[2]) / n : 0.0;
        };
        return along(*a.dockingPort) + along(*b.dockingPort);
    }

    void EndFrame(Scene& scene, Entity& e, PilotAssist* pilot, bool infiniteFuel)
    {
        if (!e.vehicle) return;
        Initialize(e);
        VehicleComponent& v = *e.vehicle;
        // Bu karede fizik adımı atılmadıysa (biriktirici) dış kuvvet bir sonraki karede yeniden kurulur: GameplaySystem
        // PrePhysics dış kuvvetleri sıfırlar, katkının kaydı da sıfırlanır.
        for (double& f : v.appliedForce) f = 0.0;
        const bool stageAttached = v.state.firstAttached < static_cast<int>(v.spec.stages.size());
        Thrusters::SetGroupLevel(scene, e.name, 1, stageAttached ? 0.0f : v.state.throttle);
        Thrusters::SetGroupLevel(scene, e.name, 2, stageAttached ? v.state.throttle : 0.0f);
        // Ayırma motorlarının alevleri (Thrusters::SeparationMotorGroup): yalnız serbest uçuştaki, motoru yanan katta.
        for (const StageSpec& st : v.spec.stages) Thrusters::SetGroupLevel(scene, st.entity, Thrusters::SeparationMotorGroup, 0.0f);
        for (const FreeStageState& fs : v.freeStages)
            if (fs.stage >= 0 && fs.stage < static_cast<int>(v.spec.stages.size()) && fs.burnLeft > 0.0)
                Thrusters::SetGroupLevel(scene, v.spec.stages[static_cast<size_t>(fs.stage)].entity, Thrusters::SeparationMotorGroup, 1.0f);
        // Katın kendi alevleri (itici varlığı katın adına bağlı, grup 1): kat etkin zincirdeyse ve yakıtı varsa gaz düzeyinde.
        {
            const int last = VehicleDynamics::SustainerStage(v.spec, v.state);
            for (int i = 0; i < static_cast<int>(v.spec.stages.size()); ++i)
            {
                const bool burning = i >= v.state.firstAttached && i <= last && v.state.stageFuel[i] > 0.0 && v.spec.stages[i].thrust > 0.0;
                Thrusters::SetGroupLevel(scene, v.spec.stages[i].entity, 1, burning ? v.state.throttle : 0.0f);
                // Yönlendirilebilir motorların alevleri: katın j. alevi j. motorun lülesinde, egzoz motor açısıyla döner.
                const StageSpec& st = v.spec.stages[i];
                if (st.engines.empty()) continue;
                size_t j = 0;
                for (Entity& f : scene.Entities())
                {
                    if (!f.thruster || f.thruster->group != 1 || f.thruster->vehicle != st.entity) continue;
                    if (j >= st.engines.size()) break;
                    const EngineMount& em = st.engines[j];
                    Actuators::GimbalEngine g;
                    const std::vector<double>& ang = i < static_cast<int>(v.state.gimbal.size()) ? v.state.gimbal[i] : std::vector<double>{};
                    double d[3];
                    Actuators::GimbalDirection(g, 2 * j < ang.size() ? ang[2 * j] : 0.0, 2 * j + 1 < ang.size() ? ang[2 * j + 1] : 0.0, d);
                    for (int k = 0; k < 3; ++k)
                    {
                        f.thruster->direction[k] = float(-d[k]);
                        f.thruster->mount[k] = float(em.position[k] - d[k] * em.exitDistance);
                    }
                    ++j;
                }
            }
        }
        if (v.rcsBound && !v.rcsEntities.empty())
        {
            // Alevler dinamiğin son adımda uyguladığı düzeylerle yanar (aynı iticiler).
            for (size_t i = 0; i < v.rcsEntities.size(); ++i)
                if (Entity* t = scene.Find(v.rcsEntities[i]); t && t->thruster)
                    t->thruster->level = i < v.state.rcsLevels.size() ? v.state.rcsLevels[i] : 0.0f;
        }
        else
        {
            const double t[3] = { v.state.translate[0], v.state.translate[1], v.state.translate[2] };
            const double r[3] = { v.state.rotate[0], v.state.rotate[1], v.state.rotate[2] };
            Thrusters::Select(scene, e.name, t, r);
        }
        if (pilot && pilot->vehicle == e.id)
        {
            const double mass = VehicleDynamics::TotalMass(v.spec, v.state);
            double tt[3];
            VehicleDynamics::TranslateThrustAxes(v.spec, tt);
            pilot->limits.rcsAccel = std::min({ tt[0], tt[1], tt[2] }) / mass;
            pilot->limits.mainAccel = VehicleDynamics::MainAccel(v.spec, v.state);
            pilot->limits.deltaV = infiniteFuel ? 0.0 : std::max(VehicleDynamics::DeltaV(v.spec, v.state), 1e-3);
            pilot->limits.maxRate = v.spec.maxRate;
        }
    }

    VehicleObservation Observe(const Scene& scene, const Entity& e, const PilotAssist* pilot, double time)
    {
        (void)scene;
        VehicleObservation o;
        o.time = time;
        o.position[0] = e.transform.position.x; o.position[1] = e.transform.position.y; o.position[2] = e.transform.position.z;
        if (e.rigidBody) for (int k = 0; k < 3; ++k) o.velocity[k] = e.rigidBody->velocity[k];
        if (e.cabin)
        {
            o.hasCabin = true;
            o.cabinSeat = e.cabin->seat;
            for (int k = 0; k < 2; ++k) o.cabinPosition[k] = e.cabin->position[k];
            const PaddleGame& g = e.cabin->game;
            o.cabinConsole = CabinWalk::AtConsole(*e.cabin);
            o.gamePhase = static_cast<int>(g.phase); o.gameLevel = g.level; o.gameSmash = g.smash;
            for (int k = 0; k < 2; ++k)
            {
                o.gameScore[k] = g.score[k]; o.gameBall[k] = g.ball[k]; o.gameBallVelocity[k] = g.velocity[k]; o.gamePaddle[k] = g.paddle[k];
            }
        }
        if (e.vehicle)
        {
            const VehicleComponent& v = *e.vehicle;
            VehicleDynamics::BodyToWorld(v.state, o.bodyToWorld);
            for (int k = 0; k < 3; ++k) o.omega[k] = v.state.omega[k];
            o.mass = VehicleDynamics::TotalMass(v.spec, v.state);
            o.fuel = VehicleDynamics::TotalFuel(v.spec, v.state);
            const double start = VehicleDynamics::StartFuel(v.spec);
            o.fuelFraction = start > 0.0 ? o.fuel / start : 0.0;
            o.deltaV = VehicleDynamics::DeltaV(v.spec, v.state);
            o.mainAccel = VehicleDynamics::MainAccel(v.spec, v.state);
            double tt[3];
            VehicleDynamics::TranslateThrustAxes(v.spec, tt);
            o.rcsAccel = std::min({ tt[0], tt[1], tt[2] }) / o.mass;
            o.throttle = v.state.throttle;
            o.stagesAttached = static_cast<int>(v.spec.stages.size()) - v.state.firstAttached;
            o.fineControl = v.fineControl;
            o.engineThrust = VehicleDynamics::EngineThrust(v.spec, v.state);
            o.engineMassFlow = VehicleDynamics::EngineMassFlow(v.spec, v.state);
            const int sustainer = VehicleDynamics::SustainerStage(v.spec, v.state);
            o.sustainerFuel = sustainer >= 0 ? v.state.stageFuel[sustainer] : v.state.fuel;
            const int first = v.state.firstAttached;
            if (first < static_cast<int>(v.spec.stages.size()))
            {
                const StageSpec& st = v.spec.stages[first];
                o.boosterAttached = st.parallel && st.thrust > 0.0;
                o.inertStageNext = st.thrust <= 0.0;
                o.inertStageTime = st.jettisonTime;
                for (int i = first; i < static_cast<int>(v.spec.stages.size()) && v.spec.stages[i].parallel; ++i)
                    if (v.spec.stages[i].thrust > 0.0) o.boosterFuel += v.state.stageFuel[i];
            }
            o.hasAir = v.air.valid;
            if (o.hasAir)
            {
                o.airAltitude = v.air.altitude; o.airPressure = v.air.pressure; o.airDensity = v.air.density;
                o.mach = v.air.mach; o.dynamicPressure = v.air.dynamicPressure;
                for (int k = 0; k < 3; ++k) o.airVelocity[k] = v.air.airVelocity[k];
            }
            o.docked = v.matedTo != InvalidEntity;
        }
        if (pilot && pilot->vehicle == e.id)
        {
            o.attitudeMode = static_cast<int>(pilot->mode);
            const RelativeState& rel = pilot->Relative();
            o.hasTarget = rel.valid;
            for (int k = 0; k < 3; ++k) { o.targetRelative[k] = rel.r[k]; o.targetRelativeVelocity[k] = rel.v[k]; }
            o.targetDistance = rel.distance; o.targetClosingSpeed = rel.closingSpeed;
            const OrbitSummary& orb = pilot->Orbit();
            o.hasOrbit = orb.valid;
            o.altitude = orb.altitude; o.periapsisAltitude = orb.periapsisAltitude; o.apoapsisAltitude = orb.apoapsisAltitude;
            o.eccentricity = orb.eccentricity; o.inclinationDeg = orb.inclinationDeg;
            for (int k = 0; k < 3; ++k) o.localUp[k] = orb.up[k];
            o.planPhase = static_cast<int>(pilot->Plan().phase);
            for (int k = 0; k < 3; ++k) o.planDv[k] = pilot->Plan().dv[k];
            const RendezvousStatus& rv = pilot->Rendezvous();
            o.rendezvousPhase = static_cast<int>(rv.phase);
            for (int k = 0; k < 3; ++k) o.velocityToGain[k] = rv.velocityToGain[k];
        }
        // Merkeze göre eylemsiz durum ve eksen dönüşümü (gök çerçevesi)
        if (scene.environment.celestialFrame)
            if (const Entity* center = CelestialFrame::FindCenter(scene); center && center->rigidBody)
            {
                const double jd = CelestialFrame::JulianDate(scene.environment, time);
                double r[3], v[3];
                if (CelestialFrame::LocalState(scene, e, jd, r, v))
                {
                    const CelestialFrame::FrameState f = CelestialFrame::FrameAt(scene.environment, jd);
                    CelestialFrame::LocalToInertial(f, r, v, o.inertialPosition, o.inertialVelocity);
                    for (int k = 0; k < 9; ++k) o.sceneFromInertial[k] = f.toLocal[k];
                    o.centerGm = Scene::GravitationalConstant * center->rigidBody->mass;
                    o.centerBody = scene.environment.celestialFrame ? scene.environment.frameBody : -1;
                    o.julianDate = jd;
                    static_assert(VehicleObservation::BodyCount == static_cast<int>(Ephemeris::Body::Count));
                    if (o.centerBody >= 0 && o.centerBody < VehicleObservation::BodyCount) o.attractorGm[o.centerBody] = o.centerGm;
                    for (const Entity& a : scene.Entities())
                        if (a.active && a.celestial && a.rigidBody && a.rigidBody->mass > 0.0 && a.id != center->id && a.celestial->body >= 0 && a.celestial->body < VehicleObservation::BodyCount)
                            o.attractorGm[a.celestial->body] = Scene::GravitationalConstant * a.rigidBody->mass;
                    o.centerOblate = false;
                    for (const SceneEnvironment::OblateBody& b : scene.environment.oblateBodies) o.centerOblate = o.centerOblate || b.entity == center->id;
                    double ra = 0.0, dec = 0.0, w = 0.0;
                    Ephemeris::Orientation(static_cast<Ephemeris::Body>(scene.environment.frameBody), jd, ra, dec, w);
                    constexpr double D = 3.14159265358979323846 / 180.0;
                    const double p[3] = { std::cos(dec * D) * std::cos(ra * D), std::cos(dec * D) * std::sin(ra * D), std::sin(dec * D) };
                    for (int i = 0; i < 3; ++i) o.centerPole[i] = f.toLocal[i * 3] * p[0] + f.toLocal[i * 3 + 1] * p[1] + f.toLocal[i * 3 + 2] * p[2];
                    o.hasInertial = true;
                }
            }
        return o;
    }
}
