#include "PhysicsWorld.h"

#include <algorithm>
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

    int PhysicsWorld::Update(Scene& scene, double frameSeconds)
    {
        const SceneEnvironment& env = scene.environment;
        const double h = env.fixedTimeStep > 1e-6 ? env.fixedTimeStep : 1e-6;
        m_accumulator += frameSeconds * (env.timeScale > 0.0 ? env.timeScale : 0.0);
        int steps = 0;
        const int maxSteps = env.maxSubSteps > 0 ? env.maxSubSteps : 1;
        while (m_accumulator >= h && steps < maxSteps)
        {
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
                const Geometry::Vec3& p = e.transform.position;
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
                const Geometry::Vec3& p = e.transform.position;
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
                Geometry::Vec3& p = b.entity->transform.position;
                p = { static_cast<float>(b.x[0]), static_cast<float>(b.x[1]), static_cast<float>(b.x[2]) };
                rb.writtenPosition = p;
            }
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
            const double G = Scene::GravitationalConstant;
            for (size_t i = 0; i < n; ++i)
            {
                Body& bi = m_bodies[i];
                if (!bi.mutual) continue;
                for (size_t j = i + 1; j < n; ++j)
                {
                    Body& bj = m_bodies[j];
                    if (!bj.mutual) continue;
                    const double d[3] = { bj.x[0] - bi.x[0], bj.x[1] - bi.x[1], bj.x[2] - bi.x[2] };
                    const double r2 = Dot(d, d);
                    if (r2 <= 0.0) continue; // çakışık nokta kütleler: kuvvet tanımsız
                    const double invR3 = 1.0 / (r2 * std::sqrt(r2));
                    double* ai = next ? bi.a1 : bi.a;
                    double* aj = next ? bj.a1 : bj.a;
                    for (int k = 0; k < 3; ++k)
                    {
                        // Newton'un 3. yasası: eşit ve zıt kuvvetler. Kinematik cisim çeker ama ivmelenmez.
                        if (bi.dynamic) ai[k] += G * bj.m * d[k] * invR3;
                        if (bj.dynamic) aj[k] -= G * bi.m * d[k] * invR3;
                    }
                }
            }
        }
        if (env.mode == SimulationMode::Physics && !m_resting.empty()) SolveRestingContacts(next);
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
                // a: düzlem veya ilk küre, b: küre.
                const int a = Bi.shape == ColliderShape::Plane ? i : (Bj.shape == ColliderShape::Plane ? j : i);
                const int b = a == i ? j : i;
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
        for (Body& b : m_bodies)
        {
            if (!b.dynamic) continue;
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
            // Newton çarpma yasası + momentum korunumu.
            applyImpulse(-(1.0 + e) * vn / k);
            m_diagnostics.dissipatedEnergy += 0.5 * (1.0 - e * e) * vn * vn / k;
            ++m_diagnostics.collisions;
        }

        // Kalıcı temasa geçiş: içe doğru ivme varken bağıl hız sıfırsa ya da bir sonraki uçuş Zeno süresinin altındaysa.
        double vn1 = relativeNormalVelocity();
        const double an = Dot(n, B.a) * (B.dynamic ? 1.0 : 0.0) - Dot(n, A.a) * (A.dynamic ? 1.0 : 0.0) + curvature;
        if (an < 0.0 && (vn1 <= 0.0 || 2.0 * vn1 / -an < ZenoTime))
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
                const int a = A.shape == ColliderShape::Plane ? static_cast<int>(i) : (B.shape == ColliderShape::Plane ? static_cast<int>(j) : static_cast<int>(i));
                const int b = a == static_cast<int>(i) ? static_cast<int>(j) : static_cast<int>(i);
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
                const int a = Bi.shape == ColliderShape::Plane ? i : (Bj.shape == ColliderShape::Plane ? j : i);
                const int b = a == i ? j : i;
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
}
