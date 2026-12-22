#include "PhysicsWorld.h"
#include "Oblateness.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <unordered_map>

namespace Nebula
{
    namespace
    {
        int BodyFlags(const RigidBodyComponent& rb)
        {
            return (rb.useGravity ? 1 : 0) | (rb.mutualGravity ? 2 : 0) | (rb.kinematic ? 4 : 0);
        }

        double Dot(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        void Cross(const double* a, const double* b, double* o)
        {
            o[0] = a[1] * b[2] - a[2] * b[1];
            o[1] = a[2] * b[0] - a[0] * b[2];
            o[2] = a[0] * b[1] - a[1] * b[0];
        }

        // Polinom p(t) = Σ c[k] t^k (Horner).
        double PolyEval(const double* c, int degree, double t)
        {
            double r = c[degree];
            for (int k = degree - 1; k >= 0; --k) r = r * t + c[k];
            return r;
        }

        // [lo, hi] aralığındaki gerçel kökler, artan sırada. Yöntem: türevin kökleri polinomu monoton parçalara
        // ayırır; her parçada en fazla bir kök vardır ve işaret değişimi varsa ikiye bölmeyle (bisection) makine
        // duyarlığına kadar bulunur (kök ayırma, ör. Press ve ark., "Numerical Recipes", 3. bs., §9.1 ve §9.5).
        // Dönen değer, kökün polinomun aralık başındaki işaretini koruyan tarafıdır: temas kökünde cisimler
        // henüz iç içe geçmemiştir.
        void PolyRootsInInterval(const double* c, int degree, double lo, double hi, std::vector<double>& roots)
        {
            while (degree > 0 && c[degree] == 0.0) --degree;
            if (degree <= 0) return;
            if (degree == 1)
            {
                const double t = -c[0] / c[1];
                if (t >= lo && t <= hi) roots.push_back(t);
                return;
            }
            double d[4];
            for (int k = 1; k <= degree; ++k) d[k - 1] = k * c[k];
            std::vector<double> splits;
            PolyRootsInInterval(d, degree - 1, lo, hi, splits);
            splits.push_back(hi);

            double prev = lo;
            double fPrev = PolyEval(c, degree, lo);
            if (fPrev == 0.0) roots.push_back(lo);
            for (double x : splits)
            {
                if (x <= prev) continue;
                const double fx = PolyEval(c, degree, x);
                if (fx == 0.0)
                {
                    roots.push_back(x);
                }
                else if (fPrev != 0.0 && ((fPrev < 0.0) != (fx < 0.0)))
                {
                    double l = prev, r = x, fl = fPrev;
                    for (int i = 0; i < 200; ++i)
                    {
                        const double m = 0.5 * (l + r);
                        if (m <= l || m >= r) break;
                        const double fm = PolyEval(c, degree, m);
                        if (fm == 0.0) { l = m; break; }
                        if ((fm < 0.0) == (fl < 0.0)) { l = m; fl = fm; }
                        else r = m;
                    }
                    roots.push_back(l);
                }
                prev = x;
                fPrev = fx;
            }
        }

        double PolyDerivative(const double* c, int degree, double t)
        {
            double r = 0.0;
            for (int k = degree; k >= 1; --k) r = r * t + k * c[k];
            return r;
        }

        // Yerel +Y ekseninin Transform dönüşüyle (Rz·Ry·Rx, bkz. TransformMatrix) döndürülmüş hali.
        void PlaneNormal(const TransformComponent& t, double n[3])
        {
            constexpr double DegToRad = 3.14159265358979323846 / 180.0;
            const double ax = t.rotationDeg.x * DegToRad, ay = t.rotationDeg.y * DegToRad, az = t.rotationDeg.z * DegToRad;
            const double cx = std::cos(ax), sx = std::sin(ax), cy = std::cos(ay), sy = std::sin(ay), cz = std::cos(az), sz = std::sin(az);
            n[0] = cz * sy * sx - sz * cx;
            n[1] = sz * sy * sx + cz * cx;
            n[2] = cy * sx;
            const double len = std::sqrt(Dot(n, n));
            for (int k = 0; k < 3; ++k) n[k] /= len;
        }

        // Giriş verisinin duyarlılığı: Transform ve ölçek float tutulur (göreli ~6e-8). Bu kadar küçük bir boşluk veya
        // iç içe geçme ölçülemez; editörde "değecek şekilde" yerleştirilen cisimler temas halinde sayılır.
        double InputGapTolerance(const double* xa, const double* xb, double size)
        {
            const double magnitude = size + std::sqrt(Dot(xa, xa)) + std::sqrt(Dot(xb, xb));
            return 4.0 * 5.96e-8 * magnitude; // 4 × FLT_EPSILON/2
        }

        double MaxAbsScale(const TransformComponent& t)
        {
            return std::max({ std::fabs(static_cast<double>(t.scale.x)), std::fabs(static_cast<double>(t.scale.y)),
                std::fabs(static_cast<double>(t.scale.z)) });
        }
    }

    void ColliderPlaneNormal(const TransformComponent& transform, double n[3]) { PlaneNormal(transform, n); }

    double ColliderWorldRadius(const Entity& entity)
    {
        return entity.collider ? std::fabs(static_cast<double>(entity.collider->radius)) * MaxAbsScale(entity.transform) : 0.0;
    }

    void PhysicsWorld::Reset()
    {
        m_accumulator = 0.0;
        m_diagnostics = PhysicsDiagnostics{};
        m_baselineDirty = true;
        m_lastBodyCount = -1;
        m_resting.clear();
    }

    int PhysicsWorld::Update(Scene& scene, double frameSeconds, double rate, double wallBudget)
    {
        const SceneEnvironment& env = scene.environment;
        const double h = env.fixedTimeStep > 1e-6 ? env.fixedTimeStep : 1e-6;
        rate = rate > 0.0 ? rate : 0.0;
        m_accumulator += frameSeconds * (env.timeScale > 0.0 ? env.timeScale : 0.0) * rate;
        m_contacts.clear();
        int steps = 0;
        const int maxSteps = (env.maxSubSteps > 0 ? env.maxSubSteps : 1) * static_cast<int>(std::ceil(std::max(rate, 1.0)));
        const auto start = std::chrono::steady_clock::now();
        while (m_accumulator >= h && steps < maxSteps)
        {
            if (wallBudget > 0.0 && steps > 0 && (steps & 7) == 0 &&
                std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() > wallBudget)
                break;
            Step(scene);
            m_accumulator -= h;
            ++steps;
        }
        // Adım sınırı aşıldıysa kalan süre atılır: simülasyon gerçek zamandan yavaş akar, ama her adım aynı
        // h ile atıldığı için sonuç değişmez (yalnızca oynatma hızı düşer).
        m_diagnostics.fellBehind = m_accumulator >= h;
        if (m_diagnostics.fellBehind) m_accumulator = 0.0;
        return steps;
    }

    void PhysicsWorld::AdvanceClock(double seconds)
    {
        m_diagnostics.time += seconds;
        m_accumulator = 0.0;
        m_contacts.clear();
        m_baselineDirty = true;
    }

    bool PhysicsWorld::IsResting(EntityId id) const
    {
        for (const RestingContact& c : m_resting)
            if (c.a == id || c.b == id) return true;
        return false;
    }

    void PhysicsWorld::Gather(Scene& scene)
    {
        m_bodies.clear();
        int colliders = 0;
        for (Entity& e : scene.Entities())
        {
            if (!e.active || (!e.rigidBody && !e.collider)) continue;
            Body b;
            b.entity = &e;
            b.rigid = e.rigidBody.has_value();
            if (b.rigid)
            {
                RigidBodyComponent& rb = *e.rigidBody;
                const Geometry::DVec3& p = e.transform.position;
                const bool moved = p.x != rb.writtenPosition.x || p.y != rb.writtenPosition.y || p.z != rb.writtenPosition.z;
                if (!rb.simSynced || moved)
                {
                    rb.simPosition[0] = p.x; rb.simPosition[1] = p.y; rb.simPosition[2] = p.z;
                    rb.writtenPosition = p;
                    rb.simSynced = true;
                    m_baselineDirty = true;
                }
                if (rb.velocity[0] != rb.writtenVelocity[0] || rb.velocity[1] != rb.writtenVelocity[1] ||
                    rb.velocity[2] != rb.writtenVelocity[2] || rb.mass != rb.writtenMass || BodyFlags(rb) != rb.writtenFlags)
                {
                    m_baselineDirty = true;
                }
                for (int k = 0; k < 3; ++k) { b.x[k] = rb.simPosition[k]; b.v[k] = rb.velocity[k]; }
                b.m = rb.mass > 0.0 ? rb.mass : 0.0;
                b.dynamic = !rb.kinematic;
                b.moving = true;
                b.uniform = rb.useGravity;
                b.mutual = rb.mutualGravity && b.m > 0.0;
                for (int k = 0; k < 3; ++k) b.f[k] = rb.externalForce[k];
                b.drag = std::max(rb.drag, 0.0);
            }
            else
            {
                const Geometry::DVec3& p = e.transform.position;
                b.x[0] = p.x; b.x[1] = p.y; b.x[2] = p.z;
            }
            if (e.collider)
            {
                ++colliders;
                const ColliderComponent& c = *e.collider;
                b.hasCollider = true;
                b.shape = c.shape;
                b.radius = std::fabs(static_cast<double>(c.radius)) * MaxAbsScale(e.transform);
                b.restitution = std::clamp(c.restitution, 0.0, 1.0);
                b.friction = std::max(c.friction, 0.0);
                if (c.IsTerrain())
                {
                    b.relief = CraterTerrain::MakeShape(c, b.radius);
                    double rot[9];
                    RotationMatrix(e.transform, rot);
                    CraterTerrain::SetOrientation(b.relief, rot);
                    b.terrain = b.relief.Valid();
                }
                if (c.shape == ColliderShape::Plane)
                {
                    // Sonsuz düzlem sonsuz kütlelidir: hareket etmez.
                    PlaneNormal(e.transform, b.n);
                    b.dynamic = false;
                    b.moving = false;
                    b.v[0] = b.v[1] = b.v[2] = 0.0;
                }
            }
            b.w = (b.dynamic && b.m > 0.0) ? 1.0 / b.m : 0.0;
            m_bodies.push_back(b);
        }
        if (static_cast<int>(m_bodies.size()) != m_lastBodyCount) m_baselineDirty = true;
        m_lastBodyCount = static_cast<int>(m_bodies.size());
        m_diagnostics.colliderCount = colliders;

        // Kalıcı temasları yeni dizinlere bağla; nesnesi veya çarpıştırıcısı kalmayan temas silinir.
        std::unordered_map<EntityId, int> index;
        for (int i = 0; i < static_cast<int>(m_bodies.size()); ++i) index[m_bodies[i].entity->id] = i;
        m_resting.erase(std::remove_if(m_resting.begin(), m_resting.end(), [&](RestingContact& c) {
            const auto ia = index.find(c.a), ib = index.find(c.b);
            if (ia == index.end() || ib == index.end()) return true;
            c.ia = ia->second;
            c.ib = ib->second;
            return !m_bodies[c.ia].hasCollider || !m_bodies[c.ib].hasCollider;
        }), m_resting.end());
    }

    void PhysicsWorld::WriteBack()
    {
        for (Body& b : m_bodies)
        {
            if (!b.rigid) continue;
            RigidBodyComponent& rb = *b.entity->rigidBody;
            for (int k = 0; k < 3; ++k)
            {
                rb.simPosition[k] = b.x[k];
                if (b.moving) rb.velocity[k] = b.v[k];
                rb.writtenVelocity[k] = rb.velocity[k];
            }
            rb.writtenMass = rb.mass;
            rb.writtenFlags = BodyFlags(rb);
            if (b.moving)
            {
                Geometry::DVec3& p = b.entity->transform.position;
                p = { b.x[0], b.x[1], b.x[2] };
                rb.writtenPosition = p;
            }
        }
    }

    void PhysicsWorld::AddOblateness(const double x[3], int skip, double a[3]) const
    {
        for (const OblateSource& s : m_oblate)
        {
            if (s.body == skip) continue;
            const double r[3] = { x[0] - s.x[0], x[1] - s.x[1], x[2] - s.x[2] };
            double j[3];
            OblatenessAcceleration(s.gm, s.j2, s.radius, s.pole, r, j);
            for (int k = 0; k < 3; ++k) a[k] += j[k];
        }
    }

    void PhysicsWorld::ComputeAccelerations(const SceneEnvironment& env, bool next)
    {
        const size_t n = m_bodies.size();
        for (Body& b : m_bodies)
        {
            double* a = next ? b.a1 : b.a;
            for (int k = 0; k < 3; ++k) a[k] = (b.dynamic && b.uniform) ? env.gravity[k] : 0.0;
            if (!b.dynamic || b.w <= 0.0) continue;
            // Dış kuvvet (oyun kodu): Newton'un 2. yasası a = F / m. Adım içinde sabittir; fizik modunun
            // sabit ivme varsayımıyla uyumludur.
            for (int k = 0; k < 3; ++k) a[k] += b.f[k] * b.w;
            // Karesel hava direnci F = -k |v| v (yalnız oyun modu; yaklaşık yöntem: adım başındaki hızla açık hesap).
            if (env.mode == SimulationMode::Game && b.drag > 0.0)
            {
                const double speed = std::sqrt(Dot(b.v, b.v));
                for (int k = 0; k < 3; ++k) a[k] -= b.drag * speed * b.v[k] * b.w;
            }
        }
        if (env.mutualGravity)
        {
            // Karşılıklı çekim NBodyGravity'de (CPU veya GPU fp64; sahne ayarı). Her cisme diğerlerinin alanı j artan
            // sırada toplanır. Kinematik cisim çeker ama ivmelenmez.
            const double G = Scene::GravitationalConstant;
            m_masses.clear();
            m_massIndex.clear();
            for (size_t i = 0; i < n; ++i)
            {
                const Body& b = m_bodies[i];
                if (!b.mutual) continue;
                PointMass p;
                for (int k = 0; k < 3; ++k) p.x[k] = b.x[k];
                p.gm = G * b.m;
                m_masses.push_back(p);
                m_massIndex.push_back(static_cast<int>(i));
            }
            IGravityAccelerator& gravity = (env.gravityBackend == ComputeBackend::Gpu && m_gpuGravity) ? *m_gpuGravity
                : static_cast<IGravityAccelerator&>(m_cpuGravity);
            m_diagnostics.gravityBackend = gravity.Backend();
            m_massAcc.assign(3 * m_masses.size(), 0.0);
            if (m_masses.size() > 1) gravity.Accelerations(m_masses.data(), m_masses.size(), m_massAcc.data());
            for (size_t q = 0; q < m_masses.size(); ++q)
            {
                Body& b = m_bodies[static_cast<size_t>(m_massIndex[q])];
                if (!b.dynamic) continue;
                double* a = next ? b.a1 : b.a;
                for (int k = 0; k < 3; ++k) a[k] += m_massAcc[3 * q + k];
            }
            // Basıklık (J2, Oblateness.h): kütleli her dinamik cisme. Kaynak kinematik gök cismi olduğundan tepkisi yoktur
            // (dış kuvvet; enerji ölçümü zaten kinematik kaynakta korunum aramaz).
            m_oblate.clear();
            if (env.oblateness && env.celestialFrame)
            {
                for (const SceneEnvironment::OblateBody& o : env.oblateBodies)
                    for (int index : m_massIndex)
                    {
                        const Body& b = m_bodies[static_cast<size_t>(index)];
                        if (b.entity->id != o.entity) continue;
                        OblateSource s;
                        s.body = index;
                        s.gm = G * b.m;
                        s.j2 = o.j2;
                        s.radius = o.radius;
                        for (int k = 0; k < 3; ++k) { s.x[k] = b.x[k]; s.pole[k] = o.pole[k]; }
                        m_oblate.push_back(s);
                        break;
                    }
                if (!m_oblate.empty())
                    for (int index : m_massIndex)
                    {
                        Body& b = m_bodies[static_cast<size_t>(index)];
                        if (b.dynamic) AddOblateness(b.x, index, next ? b.a1 : b.a);
                    }
            }
            // Serbest düşen referans çerçevesi: çerçevenin (referans cismin merkezinin) ivmesi a_ref her dinamik cisimden
            // çıkarılır. Dinamik cismin toplam ivmesi böylece Σ GMⱼ [(xⱼ − x)/|xⱼ − x|³ − (xⱼ − x_ref)/|xⱼ − x_ref|³]
            // olur: uzak cisimlerin (Güneş, Dünya) düzgün kısmı düşer, gelgit (üçüncü cisim) kısmı kalır. Fark iki ayrı
            // çift döngüden gelir; her terim ~10⁻³ m/s², sonuç ~10⁻⁷ m/s², double ile göreli hata ~10⁻¹³.
            if (!env.gravityFrame.empty())
            {
                // a_ref: referans cisminin merkezindeki çekim ivmesi = hesaplayıcının o cisim için verdiği ivme.
                int ref = -1;
                for (size_t q = 0; q < m_masses.size(); ++q)
                    if (m_bodies[static_cast<size_t>(m_massIndex[q])].entity->name == env.gravityFrame) { ref = static_cast<int>(q); break; }
                m_hasFrameRef = ref >= 0;
                if (ref >= 0)
                {
                    double aRef[3] = { m_massAcc[3 * ref + 0], m_massAcc[3 * ref + 1], m_massAcc[3 * ref + 2] };
                    const int refBody = m_massIndex[static_cast<size_t>(ref)];
                    AddOblateness(m_bodies[static_cast<size_t>(refBody)].x, refBody, aRef);   // merkezin başka basık cisme düşüşü
                    for (int k = 0; k < 3; ++k) m_frameRef[k] = aRef[k];
                    for (Body& b : m_bodies)
                    {
                        if (!b.dynamic || b.w <= 0.0) continue;
                        double* a = next ? b.a1 : b.a;
                        for (int k = 0; k < 3; ++k) a[k] -= aRef[k];
                    }
                }
            }
        }
        // Dönen çerçeve (gök çerçevesi, CelestialFrame.h): a_rel = a − ω̇×r − 2ω×v − ω×(ω×r), r = x − x_merkez
        // (Goldstein, "Classical Mechanics", 3. bs., §4.10). Konuma bağlı terimler burada; Coriolis terimi hıza bağlıdır:
        // adım başında (next = false) o anki hızla, adım sonunda tahmin hızıyla (yalnız temas çözümü için) eklenir.
        // Hız güncellemesi Advance'te örtük ve kesin çözülür.
        if (FrameRotates(env))
        {
            const int center = FrameCenter(env);
            const double* w = env.frameOmega;
            const double* wd = env.frameOmegaDot;
            const double c[3] = { center >= 0 ? m_bodies[static_cast<size_t>(center)].x[0] : 0.0,
                center >= 0 ? m_bodies[static_cast<size_t>(center)].x[1] : 0.0, center >= 0 ? m_bodies[static_cast<size_t>(center)].x[2] : 0.0 };
            for (int k = 0; k < 3; ++k) m_frameCenterPos[k] = c[k];
            m_diagnostics.energyConserved = false;   // eylemsiz olmayan çerçeve: K + U korunmaz
            for (Body& b : m_bodies)
            {
                if (!b.dynamic || b.w <= 0.0) continue;
                double* a = next ? b.a1 : b.a;
                const double* v = next ? b.vp : b.v;
                const double r[3] = { b.x[0] - c[0], b.x[1] - c[1], b.x[2] - c[2] };
                double wr[3], wwr[3], wdr[3], wv[3];
                Cross(w, r, wr);
                Cross(w, wr, wwr);
                Cross(wd, r, wdr);
                Cross(w, v, wv);
                for (int k = 0; k < 3; ++k) a[k] += -wdr[k] - wwr[k] - 2.0 * wv[k];
            }
        }
        if (env.mode == SimulationMode::Physics && !m_resting.empty()) SolveRestingContacts(next);
    }

    void PhysicsWorld::TestParticleAcceleration(const SceneEnvironment& env, const double x[3], const double v[3], double a[3]) const
    {
        for (int k = 0; k < 3; ++k) a[k] = env.gravity[k];
        if (env.mutualGravity && !m_masses.empty())
        {
            double f[3];
            FieldAt(m_masses.data(), m_masses.size(), x, f);
            for (int k = 0; k < 3; ++k) a[k] += f[k];
            if (env.oblateness) AddOblateness(x, -1, a);
            if (!env.gravityFrame.empty() && m_hasFrameRef)
                for (int k = 0; k < 3; ++k) a[k] -= m_frameRef[k];
        }
        if (FrameRotates(env))
        {
            const double* w = env.frameOmega;
            const double* wd = env.frameOmegaDot;
            const double r[3] = { x[0] - m_frameCenterPos[0], x[1] - m_frameCenterPos[1], x[2] - m_frameCenterPos[2] };
            double wr[3], wwr[3], wdr[3], wv[3];
            Cross(w, r, wr);
            Cross(w, wr, wwr);
            Cross(wd, r, wdr);
            Cross(w, v, wv);
            for (int k = 0; k < 3; ++k) a[k] += -wdr[k] - wwr[k] - 2.0 * wv[k];
        }
    }

    bool PhysicsWorld::FrameRotates(const SceneEnvironment& env)
    {
        return env.frameOmega[0] != 0.0 || env.frameOmega[1] != 0.0 || env.frameOmega[2] != 0.0 ||
            env.frameOmegaDot[0] != 0.0 || env.frameOmegaDot[1] != 0.0 || env.frameOmegaDot[2] != 0.0;
    }

    int PhysicsWorld::FrameCenter(const SceneEnvironment& env) const
    {
        if (env.gravityFrame.empty()) return -1;
        for (size_t i = 0; i < m_bodies.size(); ++i)
            if (m_bodies[i].entity->name == env.gravityFrame) return static_cast<int>(i);
        return -1;
    }

    // ---------------------------------------------------------------------------------------------
    // Fizik modu
    // ---------------------------------------------------------------------------------------------

    bool PhysicsWorld::ContactFrame(int a, int b, bool next, double n[3], double& gap, double& curvature) const
    {
        const Body& A = m_bodies[a];
        const Body& B = m_bodies[b];
        const double* va = next ? A.vp : A.v;
        const double* vb = next ? B.vp : B.v;
        curvature = 0.0;
        if (A.shape == ColliderShape::Plane)
        {
            for (int k = 0; k < 3; ++k) n[k] = A.n[k];
            const double d[3] = { B.x[0] - A.x[0], B.x[1] - A.x[1], B.x[2] - A.x[2] };
            gap = Dot(n, d) - B.radius;
            return true;
        }
        if (TerrainPair(a, b))
        {
            const double d[3] = { B.x[0] - A.x[0], B.x[1] - A.x[1], B.x[2] - A.x[2] };
            bool exact = true;
            gap = CraterTerrain::SignedDistance(A.relief, d, n, nullptr, std::max(4.0 * B.radius, 1.0), &exact) - B.radius;
            const double dv[3] = { vb[0] - va[0], vb[1] - va[1], vb[2] - va[2] };
            const double speed = std::sqrt(Dot(dv, dv));
            if (exact && speed > 0.0)
            {
                // d²D/dt² = n·Δa + Δvᵀ H Δv; H Δv̂ ≈ (∇D(d + ε Δv̂) − ∇D(d − ε Δv̂)) / 2ε  (merkezi fark, hata O(ε²)).
                constexpr double Epsilon = 1e-3; // m; yüzey eğrilik yarıçapı ≳ krater yarıçapı (≥ metreler)
                double dp[3], dm[3], np[3], nm[3];
                for (int k = 0; k < 3; ++k) { dp[k] = d[k] + Epsilon * dv[k] / speed; dm[k] = d[k] - Epsilon * dv[k] / speed; }
                CraterTerrain::SignedDistance(A.relief, dp, np);
                CraterTerrain::SignedDistance(A.relief, dm, nm);
                double hv = 0.0;
                for (int k = 0; k < 3; ++k) hv += (np[k] - nm[k]) / (2.0 * Epsilon) * dv[k] / speed;
                curvature = speed * speed * hv;
            }
            return true;
        }
        const double d[3] = { B.x[0] - A.x[0], B.x[1] - A.x[1], B.x[2] - A.x[2] };
        const double dist = std::sqrt(Dot(d, d));
        if (dist <= 0.0) return false;
        for (int k = 0; k < 3; ++k) n[k] = d[k] / dist;
        gap = dist - (A.radius + B.radius);
        // Mesafenin ikinci türevi: d²|d|/dt² = n·Δa + (|Δv|² - (n·Δv)²) / |d|  (merkezcil terim).
        const double dv[3] = { vb[0] - va[0], vb[1] - va[1], vb[2] - va[2] };
        const double vn = Dot(n, dv);
        curvature = (Dot(dv, dv) - vn * vn) / dist;
        return true;
    }

    void PhysicsWorld::OrderPair(int i, int j, int& a, int& b) const
    {
        const Body& Bi = m_bodies[i];
        const Body& Bj = m_bodies[j];
        if (Bi.shape == ColliderShape::Plane) a = i;
        else if (Bj.shape == ColliderShape::Plane) a = j;
        else if (Bj.terrain && !Bi.terrain) a = j;
        else a = i;
        b = a == i ? j : i;
    }

    double PhysicsWorld::TerrainContactTime(int a, int b, const double d0[3], const double dv[3], const double da[3], double horizon) const
    {
        const Body& A = m_bodies[a];
        const Body& B = m_bodies[b];
        const double tolerance = 1e-9 * std::max(1.0, B.radius);
        const double inputTolerance = InputGapTolerance(A.x, B.x, B.radius);
        // Adım içindeki bağıl hız üst sınırı: |Δv + Δa t| ≤ |Δv| + |Δa| T.
        const double vmax = std::sqrt(Dot(dv, dv)) + std::sqrt(Dot(da, da)) * horizon;
        if (!(vmax > 0.0)) return -1.0;
        const double far = std::max(4.0 * B.radius, 1.0);
        auto gapAt = [&](double t, double n[3]) {
            double p[3];
            for (int k = 0; k < 3; ++k) p[k] = d0[k] + dv[k] * t + 0.5 * da[k] * t * t;
            return CraterTerrain::SignedDistance(A.relief, p, n, nullptr, far) - B.radius;
        };
        double n[3];
        double g = gapAt(0.0, n);
        if (g < -std::max(tolerance, inputTolerance)) return -1.0;   // iç içe yerleştirilmiş: atlanır (panelde bildirilir)
        double t = 0.0;
        if (g <= tolerance)
        {
            // Temas halinde: yaklaşıyorsa ya da içe doğru ivmeleniyorsa olay şimdi.
            double nc[3], gc = 0.0, curvature = 0.0;
            ContactFrame(a, b, false, nc, gc, curvature);
            const double vn = Dot(nc, dv), an = Dot(nc, da) + curvature;
            if (vn < -1e-12 * std::max(std::sqrt(Dot(dv, dv)), 1e-12) || (vn <= 0.0 && an < 0.0)) return 0.0;
            // Ayrılıyor: temas bölgesinden (g ≤ tol) çıkana kadar süre ikiye katlanır (bölge ~tol / v_n kadar kısadır).
            // Sıçramanın tepesi bandın içinde kalırsa (v_n² / 2|a_n| ≤ tol) cisim bölgeden çıkmadan geri döner: g, −tol'un
            // altına indiği ilk aralıkta ikiye bölmeyle bulunan an geri dönüş temasıdır (olay atlanırsa cisim adımın
            // kalanında serbest düşüp araziye gömülür). Ardışık sıçramalar Zeno ölçütüyle kalıcı temasa bağlanır.
            double prev = 0.0;
            t = std::min(tolerance / vmax, horizon);
            for (int i = 0; i < 200; ++i)
            {
                g = gapAt(t, n);
                if (g > tolerance) break;
                if (g < -tolerance)
                {
                    double lo = prev, hi = t;
                    for (int it = 0; it < 200; ++it)
                    {
                        const double mid = 0.5 * (lo + hi);
                        if (mid <= lo || mid >= hi) break;
                        if (gapAt(mid, n) < -tolerance) hi = mid;
                        else lo = mid;
                    }
                    return lo > 0.0 ? lo : hi;   // olay zamanı ilerlemeli (aynı anda tekrar eden olay döngüsü olmaz)
                }
                if (t >= horizon) return -1.0;
                prev = t;
                t = std::min(2.0 * t, horizon);
            }
            if (g <= tolerance) return -1.0;
        }
        // Korunumlu ilerleme: g(t + g/v_max) ≥ 0.
        for (int i = 0; i < 64; ++i)
        {
            if (g <= tolerance) return t;
            t += g / vmax;
            if (t > horizon) return -1.0;
            g = gapAt(t, n);
        }
        if (g <= tolerance) return t;
        // Sıyırarak yaklaşma (yavaş yakınsama): eşit örnekleme (en az güvenli adım kadar) ve ikiye bölme.
        double lo = t, glo = g;
        const double sample = (horizon - t) / 64.0;
        for (int s = 0; s < 64 && lo < horizon; ++s)
        {
            double hi = std::min(lo + std::max(sample, glo / vmax), horizon);
            const double ghi = gapAt(hi, n);
            if (ghi <= tolerance)
            {
                for (int it = 0; it < 200; ++it)
                {
                    const double mid = 0.5 * (lo + hi);
                    if (mid <= lo || mid >= hi) break;
                    const double gm = gapAt(mid, n);
                    if (gm > tolerance) lo = mid;
                    else { hi = mid; if (gm >= -tolerance) break; }
                }
                return hi;
            }
            lo = hi;
            glo = ghi;
        }
        return -1.0;
    }

    bool PhysicsWorld::IsResting(int a, int b) const
    {
        for (const RestingContact& c : m_resting)
            if ((c.ia == a && c.ib == b) || (c.ia == b && c.ib == a)) return true;
        return false;
    }

    void PhysicsWorld::SolveRestingContacts(bool next)
    {
        // Signorini koşullu LCP: her temas için λ ≥ 0, a_n ≥ 0, λ a_n = 0 (Baraff 1994).
        // Projected Gauss-Seidel ile yakınsamaya kadar yinelenir (tek temasta ilk yinelemede kesin çözüm).
        struct Row { int a, b; double n[3]; double curvature; double k; };
        std::vector<Row> rows;
        rows.reserve(m_resting.size());
        for (RestingContact& c : m_resting)
        {
            Row r{ c.ia, c.ib, {}, 0.0, m_bodies[c.ia].w + m_bodies[c.ib].w };
            double gap = 0.0;
            if (r.k <= 0.0 || !ContactFrame(c.ia, c.ib, next, r.n, gap, r.curvature)) r.k = 0.0;
            rows.push_back(r);
            c.lambda = 0.0;
        }
        auto normalAcceleration = [&](const Row& r) {
            const double* aa = next ? m_bodies[r.a].a1 : m_bodies[r.a].a;
            const double* ab = next ? m_bodies[r.b].a1 : m_bodies[r.b].a;
            const double da[3] = { ab[0] - aa[0], ab[1] - aa[1], ab[2] - aa[2] };
            return Dot(r.n, da) + r.curvature;
        };
        for (int iteration = 0; iteration < 1000; ++iteration)
        {
            double maxChange = 0.0, scale = 1e-30;
            for (size_t i = 0; i < rows.size(); ++i)
            {
                const Row& r = rows[i];
                if (r.k <= 0.0) continue;
                const double an = normalAcceleration(r);
                RestingContact& c = m_resting[i];
                const double lambda = std::max(0.0, c.lambda - an / r.k);
                const double dl = lambda - c.lambda;
                c.lambda = lambda;
                Body& A = m_bodies[r.a];
                Body& B = m_bodies[r.b];
                double* aa = next ? A.a1 : A.a;
                double* ab = next ? B.a1 : B.a;
                for (int k = 0; k < 3; ++k)
                {
                    aa[k] -= dl * A.w * r.n[k];
                    ab[k] += dl * B.w * r.n[k];
                }
                maxChange = std::max(maxChange, std::fabs(dl) * r.k);
                scale = std::max(scale, std::fabs(lambda) * r.k);
            }
            if (maxChange <= 1e-14 * scale) break;
        }
        // λ Newton cinsindendir: Δλ = -a_n / (1/m_A + 1/m_B), cisme etkisi a = λ / m.
    }

    PhysicsWorld::Event PhysicsWorld::FindEarliestEvent(double horizon)
    {
        Event best;
        best.t = horizon;
        const int n = static_cast<int>(m_bodies.size());
        std::vector<double> roots;
        for (int i = 0; i < n; ++i)
        {
            const Body& Bi = m_bodies[i];
            if (!Bi.hasCollider) continue;
            for (int j = i + 1; j < n; ++j)
            {
                const Body& Bj = m_bodies[j];
                if (!Bj.hasCollider) continue;
                if (Bi.w + Bj.w <= 0.0) continue;                 // iki sonsuz kütle: dürtü tanımsız
                if (Bi.shape == ColliderShape::Plane && Bj.shape == ColliderShape::Plane) continue;
                // a: düzlem, arazi veya ilk küre; b: küre.
                int a = i, b = j;
                OrderPair(i, j, a, b);
                if (IsResting(a, b)) continue;
                const Body& A = m_bodies[a];
                const Body& B = m_bodies[b];
                const double* aa = A.dynamic ? A.a : nullptr;
                const double* ab = B.dynamic ? B.a : nullptr;

                // Bağıl hareket: d(t) = d0 + dv t + ½ da t² (adım içinde sabit ivme, Verlet konum güncellemesiyle aynı).
                double c[5] = { 0, 0, 0, 0, 0 };
                int degree = 0;
                double tolerance = 0.0, inputTolerance = 0.0, velocityScale = 0.0;
                const double d0[3] = { B.x[0] - A.x[0], B.x[1] - A.x[1], B.x[2] - A.x[2] };
                const double dv[3] = { B.v[0] - A.v[0], B.v[1] - A.v[1], B.v[2] - A.v[2] };
                double da[3] = { 0, 0, 0 };
                for (int k = 0; k < 3; ++k) da[k] = (ab ? ab[k] : 0.0) - (aa ? aa[k] : 0.0);
                if (TerrainPair(a, b))
                {
                    const double t = TerrainContactTime(a, b, d0, dv, da, best.t);
                    if (t >= 0.0 && (!best.found || t < best.t))
                    {
                        best.found = true;
                        best.t = t;
                        best.a = a;
                        best.b = b;
                    }
                    continue;
                }
                if (A.shape == ColliderShape::Plane)
                {
                    // g(t) = n·d(t) - r  (boşluk)
                    c[0] = Dot(A.n, d0) - B.radius;
                    c[1] = Dot(A.n, dv);
                    c[2] = 0.5 * Dot(A.n, da);
                    degree = 2;
                    tolerance = 1e-10 * std::max(B.radius, 1e-6);
                    inputTolerance = InputGapTolerance(A.x, B.x, B.radius);
                    velocityScale = std::sqrt(Dot(dv, dv));
                }
                else
                {
                    // f(t) = |d(t)|² - R²
                    const double R = A.radius + B.radius;
                    c[0] = Dot(d0, d0) - R * R;
                    c[1] = 2.0 * Dot(d0, dv);
                    c[2] = Dot(dv, dv) + Dot(d0, da);
                    c[3] = Dot(dv, da);
                    c[4] = 0.25 * Dot(da, da);
                    degree = 4;
                    tolerance = 1e-10 * std::max(R * R, 1e-12);
                    inputTolerance = 2.0 * R * InputGapTolerance(A.x, B.x, R);
                    velocityScale = 2.0 * R * std::sqrt(Dot(dv, dv));
                }
                // Giriş duyarlılığından fazla iç içe yerleştirilmiş: fiziksel durum değil, atlanır (panelde bildirilir).
                if (c[0] < -std::max(tolerance, inputTolerance)) continue;

                double t = -1.0;
                if (c[0] <= tolerance)
                {
                    // Temas halinde: yaklaşıyorsa ya da hızsız ama içe doğru ivmeleniyorsa olay şimdi.
                    if (c[1] < -1e-12 * std::max(velocityScale, 1e-12) || (c[1] <= 0.0 && c[2] < 0.0)) t = 0.0;
                }
                if (t < 0.0)
                {
                    roots.clear();
                    PolyRootsInInterval(c, degree, 0.0, best.t, roots);
                    for (double r : roots)
                    {
                        if (r <= 0.0 && c[0] <= tolerance) continue;
                        if (PolyDerivative(c, degree, r) < 0.0) { t = r; break; }
                    }
                }
                if (t >= 0.0 && (!best.found || t < best.t))
                {
                    best.found = true;
                    best.t = t;
                    best.a = a;
                    best.b = b;
                }
            }
        }
        return best;
    }

    void PhysicsWorld::Advance(const SceneEnvironment& env, double dt)
    {
        if (dt <= 0.0) return;
        // Hız-Verlet: x(t+dt) = x + v dt + a dt²/2;  v(t+dt) = v + (a(t) + a(t+dt)) dt / 2.
        // Hıza bağlı tek kuvvet (kalıcı temasın merkezcil terimi) tahmin hızıyla v + a dt hesaplanır.
        for (Body& b : m_bodies)
        {
            if (!b.moving) { for (int k = 0; k < 3; ++k) b.vp[k] = b.v[k]; continue; }
            for (int k = 0; k < 3; ++k)
            {
                const double acc = b.dynamic ? b.a[k] : 0.0;
                b.x[k] += b.v[k] * dt + 0.5 * acc * dt * dt;
                b.vp[k] = b.v[k] + acc * dt;
            }
        }
        ComputeAccelerations(env, true);
        const bool rotating = FrameRotates(env);
        for (Body& b : m_bodies)
        {
            if (!b.dynamic) continue;
            if (rotating && b.w > 0.0)
            {
                // Coriolis hıza doğrusal bağlıdır: v' = v + (a + ã' − 2ω×v') dt/2, ã' Coriolis'siz yeni ivme.
                // (I + [k]×) v' = b, k = ω dt; tersi (I − [k]× + k kᵀ) / (1 + |k|²) ile kapalı biçimde çözülür
                // (hız-Verlet'in hıza doğrusal kuvvetle örtük biçimi; Spreiter & Walter 1999, J. Comput. Phys. 152, 102).
                const double* w = env.frameOmega;
                double cor[3];
                Cross(w, b.vp, cor);
                double rhs[3], kk[3];
                for (int k = 0; k < 3; ++k)
                {
                    b.a1[k] += 2.0 * cor[k];                       // ã': tahmin hızıyla eklenen Coriolis çıkarılır
                    rhs[k] = b.v[k] + 0.5 * (b.a[k] + b.a1[k]) * dt;
                    kk[k] = w[k] * dt;
                }
                double kxr[3];
                Cross(kk, rhs, kxr);
                const double kd = Dot(kk, rhs), k2 = Dot(kk, kk);
                for (int k = 0; k < 3; ++k) b.v[k] = (rhs[k] - kxr[k] + kd * kk[k]) / (1.0 + k2);
                double wv[3];
                Cross(w, b.v, wv);
                for (int k = 0; k < 3; ++k) { b.a1[k] -= 2.0 * wv[k]; b.a[k] = b.a1[k]; }
                continue;
            }
            for (int k = 0; k < 3; ++k)
            {
                b.v[k] += 0.5 * (b.a[k] + b.a1[k]) * dt;
                b.a[k] = b.a1[k];
            }
        }
    }

    void PhysicsWorld::ResolveCollision(const SceneEnvironment& env, int a, int b)
    {
        Body& A = m_bodies[a];
        Body& B = m_bodies[b];
        const double k = A.w + B.w;
        double n[3], gap = 0.0, curvature = 0.0;
        if (k <= 0.0 || !ContactFrame(a, b, false, n, gap, curvature)) return;
        if ((!A.dynamic && A.moving) || (!B.dynamic && B.moving)) m_diagnostics.energyConserved = false; // kinematik: dış iş

        auto relativeNormalVelocity = [&]() {
            const double dv[3] = { B.v[0] - A.v[0], B.v[1] - A.v[1], B.v[2] - A.v[2] };
            return Dot(n, dv);
        };
        auto applyImpulse = [&](double J) {
            for (int i = 0; i < 3; ++i)
            {
                A.v[i] -= J * A.w * n[i];
                B.v[i] += J * B.w * n[i];
            }
        };

        const double e = std::clamp(env.restitution, 0.0, 1.0);
        const double vn = relativeNormalVelocity();
        if (vn < 0.0)
        {
            m_contacts.push_back({ A.entity->id, B.entity->id, -vn });
            // Newton çarpma yasası + momentum korunumu.
            applyImpulse(-(1.0 + e) * vn / k);
            m_diagnostics.dissipatedEnergy += 0.5 * (1.0 - e * e) * vn * vn / k;
            ++m_diagnostics.collisions;
        }

        // Kalıcı temasa geçiş: içe doğru ivme varken bağıl hız sıfırsa ya da bir sonraki uçuş Zeno süresinin altındaysa.
        double vn1 = relativeNormalVelocity();
        const double an = Dot(n, B.a) * (B.dynamic ? 1.0 : 0.0) - Dot(n, A.a) * (A.dynamic ? 1.0 : 0.0) + curvature;
        // İkinci ölçüt: sıçramanın tepe yüksekliği v_n² / 2|a_n| temas toleransının altındaysa cisim temas bölgesinden hiç
        // çıkmaz; o çözünürlükte duruştan ayırt edilemez (arazi temasında uçuş süresi ölçütünden önce gelir).
        const double contactTolerance = 1e-9 * std::max(1.0, B.radius);
        if (an < 0.0 && (vn1 <= 0.0 || 2.0 * vn1 / -an < ZenoTime || vn1 * vn1 / (2.0 * -an) <= contactTolerance))
        {
            if (vn1 != 0.0)
            {
                applyImpulse(-vn1 / k);
                if (vn1 > 0.0) m_diagnostics.dissipatedEnergy += 0.5 * vn1 * vn1 / k;
            }
            RestingContact c;
            c.a = A.entity->id;
            c.b = B.entity->id;
            c.ia = a;
            c.ib = b;
            m_resting.push_back(c);
        }
        ComputeAccelerations(env, false);
    }

    void PhysicsWorld::StepPrecise(const SceneEnvironment& env, double h)
    {
        ComputeAccelerations(env, false);

        // Kalıcı temas bakımı: ayrılan (kuvvet sıfır, dışa ivme veya dışa hız) ya da dışarıdan taşınan temaslar silinir.
        double drift = 0.0;
        bool removed = false;
        for (size_t i = 0; i < m_resting.size();)
        {
            const RestingContact& c = m_resting[i];
            double n[3], gap = 0.0, curvature = 0.0;
            bool keep = ContactFrame(c.ia, c.ib, false, n, gap, curvature);
            if (keep)
            {
                const Body& A = m_bodies[c.ia];
                const Body& B = m_bodies[c.ib];
                const double size = std::max(A.shape == ColliderShape::Plane ? B.radius : A.radius + B.radius, 1e-6);
                const double dv[3] = { B.v[0] - A.v[0], B.v[1] - A.v[1], B.v[2] - A.v[2] };
                const double da[3] = { B.a[0] - A.a[0], B.a[1] - A.a[1], B.a[2] - A.a[2] };
                const double vn = Dot(n, dv), an = Dot(n, da) + curvature;
                if (std::fabs(gap) > 1e-6 * size) keep = false;                         // editörde taşındı
                else if (vn > 1e-12 * std::max(1.0, std::sqrt(Dot(dv, dv)))) keep = false;
                else if (c.lambda <= 0.0 && an > 0.0) keep = false;
                if (keep) drift = std::max(drift, std::fabs(gap));
            }
            if (keep) ++i;
            else { m_resting.erase(m_resting.begin() + static_cast<std::ptrdiff_t>(i)); removed = true; }
        }
        if (removed) ComputeAccelerations(env, false);
        m_diagnostics.maxContactDrift = drift;

        // İç içe yerleştirilmiş çiftleri say (fizik modunda çözülmez; kullanıcıya bildirilir).
        int overlapping = 0;
        for (size_t i = 0; i < m_bodies.size(); ++i)
            for (size_t j = i + 1; j < m_bodies.size(); ++j)
            {
                const Body& A = m_bodies[i];
                const Body& B = m_bodies[j];
                if (!A.hasCollider || !B.hasCollider || (A.shape == ColliderShape::Plane && B.shape == ColliderShape::Plane)) continue;
                int a = 0, b = 0;
                OrderPair(static_cast<int>(i), static_cast<int>(j), a, b);
                double n[3], gap = 0.0, curvature = 0.0;
                const double size = std::max(m_bodies[a].shape == ColliderShape::Plane ? m_bodies[b].radius : A.radius + B.radius, 1e-6);
                if (ContactFrame(a, b, false, n, gap, curvature) &&
                    gap < -std::max(1e-10 * size, InputGapTolerance(m_bodies[a].x, m_bodies[b].x, size))) ++overlapping;
            }
        m_diagnostics.overlappingPairs = overlapping;

        // Olay güdümlü ilerleme: en erken temasa kadar ilerle, çarpışmayı çöz, adımın kalanıyla devam et.
        double remaining = h;
        int events = 0;
        m_diagnostics.eventLimitHit = false;
        while (remaining > 0.0)
        {
            const Event ev = FindEarliestEvent(remaining);
            if (!ev.found)
            {
                Advance(env, remaining);
                remaining = 0.0;
                break;
            }
            Advance(env, ev.t);
            remaining -= ev.t;
            ResolveCollision(env, ev.a, ev.b);
            if (++events >= MaxEventsPerStep)
            {
                m_diagnostics.eventLimitHit = true;
                break;
            }
        }
        // Kısıt kayması düzeltmesi (post-stabilization; Cline & Pai 2003, "Post-stabilization for rigid body simulation
        // with contact and constraints", ICRA; Ascher ve ark. 1995): ivme düzeyindeki Signorini kısıtı konumda adım başına
        // O(h³) kayma biriktirir (eğri yüzeyde kayarken belirgin). Adım sonunda her kalıcı temasta konum ve normal hız
        // kısıt manifolduna (g = 0, v_n = 0) kütle ağırlıklı izdüşürülür; kayma panelde düzeltme öncesi değerle gösterilir.
        for (const RestingContact& c : m_resting)
        {
            Body& A = m_bodies[c.ia];
            Body& B = m_bodies[c.ib];
            const double k = A.w + B.w;
            double n[3], gap = 0.0, curvature = 0.0;
            if (k <= 0.0 || !ContactFrame(c.ia, c.ib, false, n, gap, curvature)) continue;
            for (int i = 0; i < 3; ++i)
            {
                B.x[i] -= gap * B.w / k * n[i];
                A.x[i] += gap * A.w / k * n[i];
            }
            if (!ContactFrame(c.ia, c.ib, false, n, gap, curvature)) continue;
            const double dv[3] = { B.v[0] - A.v[0], B.v[1] - A.v[1], B.v[2] - A.v[2] };
            const double vn = Dot(n, dv);
            for (int i = 0; i < 3; ++i)
            {
                B.v[i] -= vn * B.w / k * n[i];
                A.v[i] += vn * A.w / k * n[i];
            }
        }
        m_diagnostics.time += h - remaining;
        m_diagnostics.restingContacts = static_cast<int>(m_resting.size());
    }

    // ---------------------------------------------------------------------------------------------
    // Oyun modu — yaklaşık yöntem (Catto 2006; Box2D)
    // ---------------------------------------------------------------------------------------------

    void PhysicsWorld::StepGame(const SceneEnvironment& env, double h)
    {
        m_resting.clear();
        ComputeAccelerations(env, false);

        // Yarı örtük Euler: önce hız, sonra (çarpışma çözümünden sonra) konum.
        for (Body& b : m_bodies)
            if (b.dynamic)
                for (int k = 0; k < 3; ++k) b.v[k] += b.a[k] * h;

        struct Contact
        {
            int a, b;
            double n[3];
            double k;
            double target;            // hedef bağıl normal hız (sekme veya Baumgarte)
            double friction;
            double lambdaN = 0.0;
            double lambdaT[3] = { 0, 0, 0 };
        };
        std::vector<Contact> contacts;
        double maxPenetration = 0.0;
        const int count = static_cast<int>(m_bodies.size());
        for (int i = 0; i < count; ++i)
        {
            for (int j = i + 1; j < count; ++j)
            {
                const Body& Bi = m_bodies[i];
                const Body& Bj = m_bodies[j];
                if (!Bi.hasCollider || !Bj.hasCollider || Bi.w + Bj.w <= 0.0) continue;
                if (Bi.shape == ColliderShape::Plane && Bj.shape == ColliderShape::Plane) continue;
                int a = i, b = j;
                OrderPair(i, j, a, b);
                const Body& A = m_bodies[a];
                const Body& B = m_bodies[b];

                Contact c{ a, b, {}, A.w + B.w, 0.0, 0.0 };
                double depth = 0.0;
                const double d[3] = { B.x[0] - A.x[0], B.x[1] - A.x[1], B.x[2] - A.x[2] };
                if (A.shape == ColliderShape::Plane)
                {
                    for (int k = 0; k < 3; ++k) c.n[k] = A.n[k];
                    depth = B.radius - Dot(c.n, d);
                }
                else if (TerrainPair(a, b))
                {
                    depth = B.radius - CraterTerrain::SignedDistance(A.relief, d, c.n, nullptr, B.radius + 1.0);
                }
                else
                {
                    const double dist = std::sqrt(Dot(d, d));
                    depth = A.radius + B.radius - dist;
                    if (dist > 0.0) for (int k = 0; k < 3; ++k) c.n[k] = d[k] / dist;
                    else { c.n[0] = 0.0; c.n[1] = 1.0; c.n[2] = 0.0; }
                }
                if (depth <= 0.0) continue;
                maxPenetration = std::max(maxPenetration, depth);

                const double dv[3] = { B.v[0] - A.v[0], B.v[1] - A.v[1], B.v[2] - A.v[2] };
                const double vn = Dot(c.n, dv);
                const double e = std::max(A.restitution, B.restitution);   // b2MixRestitution
                c.friction = std::sqrt(A.friction * B.friction);            // b2MixFriction
                const double bounce = vn < -env.restitutionThreshold ? -e * vn : 0.0;
                const double baumgarte = env.baumgarte / h * std::max(depth - env.penetrationSlop, 0.0);
                c.target = std::max(bounce, baumgarte);
                if (vn < 0.0) ++m_diagnostics.collisions;
                if (vn < -ContactEventMinSpeed) m_contacts.push_back({ A.entity->id, B.entity->id, -vn });
                contacts.push_back(c);
            }
        }

        // Ardışık dürtüler: biriktirilmiş dürtü sınırlandırması (λ_n ≥ 0, |λ_t| ≤ μ λ_n).
        const int iterations = std::max(env.solverIterations, 1);
        for (int it = 0; it < iterations; ++it)
        {
            for (Contact& c : contacts)
            {
                Body& A = m_bodies[c.a];
                Body& B = m_bodies[c.b];
                auto apply = [&](const double P[3]) {
                    for (int k = 0; k < 3; ++k) { A.v[k] -= P[k] * A.w; B.v[k] += P[k] * B.w; }
                };

                double dv[3] = { B.v[0] - A.v[0], B.v[1] - A.v[1], B.v[2] - A.v[2] };
                const double vn = Dot(c.n, dv);
                const double newN = std::max(0.0, c.lambdaN + (c.target - vn) / c.k);
                const double dN = newN - c.lambdaN;
                c.lambdaN = newN;
                const double Pn[3] = { dN * c.n[0], dN * c.n[1], dN * c.n[2] };
                apply(Pn);

                for (int k = 0; k < 3; ++k) dv[k] = B.v[k] - A.v[k];
                const double vn2 = Dot(c.n, dv);
                double vt[3] = { dv[0] - vn2 * c.n[0], dv[1] - vn2 * c.n[1], dv[2] - vn2 * c.n[2] };
                double newT[3];
                for (int k = 0; k < 3; ++k) newT[k] = c.lambdaT[k] - vt[k] / c.k;
                const double lenT = std::sqrt(Dot(newT, newT));
                const double maxT = c.friction * c.lambdaN;
                if (lenT > maxT && lenT > 0.0)
                    for (int k = 0; k < 3; ++k) newT[k] *= maxT / lenT;
                const double Pt[3] = { newT[0] - c.lambdaT[0], newT[1] - c.lambdaT[1], newT[2] - c.lambdaT[2] };
                for (int k = 0; k < 3; ++k) c.lambdaT[k] = newT[k];
                apply(Pt);
            }
        }

        for (Body& b : m_bodies)
            if (b.moving)
                for (int k = 0; k < 3; ++k) b.x[k] += b.v[k] * h;

        m_diagnostics.time += h;
        m_diagnostics.gameContacts = static_cast<int>(contacts.size());
        m_diagnostics.maxPenetration = maxPenetration;
        m_diagnostics.restingContacts = 0;
        m_diagnostics.overlappingPairs = 0;
        m_diagnostics.eventLimitHit = false;
    }

    // ---------------------------------------------------------------------------------------------

    void PhysicsWorld::Step(Scene& scene)
    {
        const SceneEnvironment& env = scene.environment;
        const double h = env.fixedTimeStep > 1e-6 ? env.fixedTimeStep : 1e-6;
        if (preStep) preStep(scene, m_diagnostics.time, h);
        if (env.mode != m_lastMode)
        {
            m_resting.clear();
            m_baselineDirty = true;
            m_lastMode = env.mode;
        }
        Gather(scene);
        if (m_baselineDirty) Measure(env); // değişiklikten sonraki ilk durum yeni ölçüm başlangıcıdır

        if (env.mode == SimulationMode::Game) StepGame(env, h);
        else StepPrecise(env, h);

        WriteBack();
        ++m_diagnostics.steps;
        Measure(env);
        if (postStep) postStep(scene, m_diagnostics.time, h);
    }

    void PhysicsWorld::Measure(const SceneEnvironment& env)
    {
        double kinetic = 0.0, potential = 0.0;
        double momentum[3] = { 0, 0, 0 };
        bool conserved = m_diagnostics.energyConserved && !m_baselineDirty;
        int rigidCount = 0;
        const double G = Scene::GravitationalConstant;
        for (size_t i = 0; i < m_bodies.size(); ++i)
        {
            const Body& b = m_bodies[i];
            if (!b.rigid) continue;
            ++rigidCount;
            if (b.dynamic)
            {
                kinetic += 0.5 * b.m * Dot(b.v, b.v);
                for (int k = 0; k < 3; ++k) momentum[k] += b.m * b.v[k];
                if (b.uniform) potential -= b.m * Dot(env.gravity, b.x);
            }
            if (!env.mutualGravity || !b.mutual) continue;
            if (!b.dynamic) conserved = false;   // kinematik çekim kaynağı dış iş yapar
            for (size_t j = i + 1; j < m_bodies.size(); ++j)
            {
                const Body& c = m_bodies[j];
                if (!c.mutual) continue;
                const double d[3] = { c.x[0] - b.x[0], c.x[1] - b.x[1], c.x[2] - b.x[2] };
                const double r = std::sqrt(Dot(d, d));
                if (r > 0.0) potential -= G * b.m * c.m / r;
            }
        }
        // Sahne yerçekimi, mod veya çarpma katsayısı değişirse ölçüm yeniden başlar.
        if (env.gravity[0] != m_lastGravity[0] || env.gravity[1] != m_lastGravity[1] || env.gravity[2] != m_lastGravity[2] ||
            env.mutualGravity != m_lastMutual || env.restitution != m_lastRestitution)
        {
            m_baselineDirty = true;
            for (int k = 0; k < 3; ++k) m_lastGravity[k] = env.gravity[k];
            m_lastMutual = env.mutualGravity;
            m_lastRestitution = env.restitution;
        }

        m_diagnostics.mode = env.mode;
        m_diagnostics.kineticEnergy = kinetic;
        m_diagnostics.potentialEnergy = potential;
        for (int k = 0; k < 3; ++k) m_diagnostics.momentum[k] = momentum[k];
        m_diagnostics.bodyCount = rigidCount;
        m_diagnostics.energyValid = rigidCount > 0;
        if (m_baselineDirty)
        {
            m_diagnostics.baselineEnergy = kinetic + potential;
            m_diagnostics.baselineTime = m_diagnostics.time;
            m_diagnostics.dissipatedEnergy = 0.0;
            m_baselineDirty = false;
            // Yeni ölçüm: korunum yalnızca sahne yapısına bağlı (kinematik çekim kaynağı) olarak yeniden değerlendirilir.
            conserved = true;
            for (const Body& b : m_bodies)
                if (b.rigid && !b.dynamic && b.mutual && env.mutualGravity) conserved = false;
        }
        if (env.mode == SimulationMode::Game) conserved = false; // oyun modu enerji hesabı tutmaz
        for (const Body& b : m_bodies) // dış kuvvet iş yapar: mekanik enerji korunmaz
            if (b.dynamic && (b.f[0] != 0.0 || b.f[1] != 0.0 || b.f[2] != 0.0)) conserved = false;
        m_diagnostics.energyConserved = conserved;
    }

    bool RaycastColliders(const Scene& scene, const double origin[3], const double dir[3], double maxDistance, double& hitDistance,
        EntityId& hitEntity, EntityId ignore)
    {
        hitDistance = maxDistance;
        hitEntity = InvalidEntity;
        for (const Entity& e : scene.Entities())
        {
            if (!e.active || !e.collider || e.id == ignore) continue;
            const double c[3] = { e.transform.position.x, e.transform.position.y, e.transform.position.z };
            const double m[3] = { origin[0] - c[0], origin[1] - c[1], origin[2] - c[2] };
            double t = -1.0;
            CraterTerrain::Shape terrain;
            if (e.collider->IsTerrain())
            {
                terrain = CraterTerrain::MakeShape(*e.collider, ColliderWorldRadius(e));
                double rot[9];
                RotationMatrix(e.transform, rot);
                CraterTerrain::SetOrientation(terrain, rot);
            }
            if (e.collider->shape == ColliderShape::Plane)
            {
                // n·(o + t d - c) = 0  →  t = -n·m / n·d  (yalnız düzlemin ön yüzünden, n·d < 0)
                double n[3];
                ColliderPlaneNormal(e.transform, n);
                const double nd = n[0] * dir[0] + n[1] * dir[1] + n[2] * dir[2];
                const double nm = n[0] * m[0] + n[1] * m[1] + n[2] * m[2];
                if (nd < 0.0 && nm >= 0.0) t = -nm / nd;
            }
            else if (terrain.Valid())
            {
                // Kraterli/topoğrafyalı küre: küre izleme (CraterTerrain::Raycast).
                double hit = 0.0;
                if (CraterTerrain::Raycast(terrain, m, dir, hitDistance, hit)) t = hit;
            }
            else
            {
                // |m + t d|² = r²  →  t² + 2 b t + c = 0, b = m·d, c = m·m - r²  (Ericson §5.3.2)
                const double r = ColliderWorldRadius(e);
                const double b = m[0] * dir[0] + m[1] * dir[1] + m[2] * dir[2];
                const double cc = m[0] * m[0] + m[1] * m[1] + m[2] * m[2] - r * r;
                if (cc <= 0.0) continue;                    // başlangıç kürenin içinde
                if (b > 0.0) continue;                      // küre ışının arkasında
                const double disc = b * b - cc;
                if (disc < 0.0) continue;
                t = -b - std::sqrt(disc);
            }
            if (t >= 0.0 && t <= hitDistance)
            {
                hitDistance = t;
                hitEntity = e.id;
            }
        }
        return hitEntity != InvalidEntity;
    }
}
