#include "CombatSystem.h"

#include "Ballistics.h"
#include "../Physics/PhysicsWorld.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        constexpr double StefanBoltzmann = 5.670374419e-8;   // W m⁻² K⁻⁴ (CODATA 2018)
        constexpr double SpeedOfLight = 299792458.0;
        // Alçak yörüngede radyatörün eşdeğer çevre (yutak) sıcaklığı: Dünya kızılötesi ve albedo yükünün yıllık ortalaması
        // (Gilmore, "Spacecraft Thermal Control Handbook", 2. bs., böl. 2: LEO radyatör yutak sıcaklığı ~ −40 °C).
        constexpr double SinkTemperature = 233.0;            // K
        constexpr double DebrisVisualMinLc = 0.4;            // m: bu boydan büyük enkaz parçası mesh ile çizilir
        constexpr size_t MaxDebrisVisuals = 48;
        constexpr size_t MaxDebrisDots = 800;
        constexpr double DebrisDotRange = 4000.0;            // m
        constexpr double DebrisBounceSpeed = 400.0;          // m/s: altında parça seker, üstünde gövdede dağılır (oyun kuralı)
        constexpr double ProximityFuze = 2.0;                // m: önleyicinin yakınlık tapası

        double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        double Length(const double a[3]) { return std::sqrt(Dot(a, a)); }

        void Pos(const Entity& e, double out[3]) { out[0] = e.transform.position.x; out[1] = e.transform.position.y; out[2] = e.transform.position.z; }
        void Vel(const Entity& e, double out[3])
        {
            for (int k = 0; k < 3; ++k) out[k] = e.rigidBody ? e.rigidBody->velocity[k] : 0.0;
        }
        double Mass(const Entity& e) { return e.rigidBody ? e.rigidBody->mass : 0.0; }
        bool Movable(const Entity& e) { return e.rigidBody && !e.rigidBody->kinematic && e.rigidBody->mass > 0.0; }

        // world = R · body (R satır düzeni, gövde → dünya)
        void ToWorld(const double R[9], const double b[3], double w[3])
        {
            for (int i = 0; i < 3; ++i) w[i] = R[i * 3] * b[0] + R[i * 3 + 1] * b[1] + R[i * 3 + 2] * b[2];
        }
        void ToBody(const double R[9], const double w[3], double b[3])
        {
            for (int j = 0; j < 3; ++j) b[j] = R[j] * w[0] + R[3 + j] * w[1] + R[6 + j] * w[2];
        }

        // Kara cisim ışıklılığı L_v = 683 lm/W ∫ B_λ(T) V(λ) dλ (Planck yasası; V(λ): CIE 1924 fotopik ışık verimi,
        // 380–780 nm, 10 nm çizelgesi). Renk: Planck eğrisinin 610 / 550 / 465 nm örnekleri, Rec. 709 ışıklılığına (Y = L)
        // ölçeklenir — YAKLAŞIK YÖNTEM (renk eşleme işlevleriyle tümlev yerine üç dalga boyu örneği).
        double Planck(double lambda, double T)
        {
            constexpr double h = 6.62607015e-34, kB = 1.380649e-23;
            const double x = h * SpeedOfLight / (lambda * kB * T);
            if (x > 700.0) return 0.0;
            return 2.0 * h * SpeedOfLight * SpeedOfLight / std::pow(lambda, 5.0) / std::expm1(x);
        }
        double BlackbodyLuminance(double T)
        {
            static const double V[41] = {
                0.000039, 0.00012, 0.000396, 0.00121, 0.004, 0.0116, 0.023, 0.038, 0.06, 0.09098, 0.13902, 0.20802, 0.323, 0.503,
                0.71, 0.862, 0.954, 0.99495, 0.995, 0.952, 0.87, 0.757, 0.631, 0.503, 0.381, 0.265, 0.175, 0.107, 0.061, 0.032,
                0.017, 0.00821, 0.004102, 0.002091, 0.001047, 0.00052, 0.000249, 0.00012, 0.00006, 0.00003, 0.000015 };
            if (!(T > 300.0)) return 0.0;
            double sum = 0.0;
            for (int i = 0; i < 41; ++i) sum += Planck((380.0 + 10.0 * i) * 1e-9, T) * V[i] * 10e-9;
            return 683.0 * sum;   // cd/m²
        }
        void BlackbodyColor(double T, double luminance, float out[3])
        {
            const double r = Planck(610e-9, T), g = Planck(550e-9, T), b = Planck(465e-9, T);
            const double y = 0.2126 * r + 0.7152 * g + 0.0722 * b;
            const double s = y > 0.0 ? luminance / y : 0.0;
            out[0] = float(r * s); out[1] = float(g * s); out[2] = float(b * s);
        }
    }

    namespace
    {
        // Torksuz katı cisim: I ω̇ = (I ω) × ω (Goldstein, "Classical Mechanics" 3. bs. §5.5), RK4; yönelim q ← q ⊗ exp(½ ω h).
        void SpinRate(const double I[3], const double w[3], double d[3])
        {
            d[0] = (I[1] - I[2]) * w[1] * w[2] / I[0];
            d[1] = (I[2] - I[0]) * w[2] * w[0] / I[1];
            d[2] = (I[0] - I[1]) * w[0] * w[1] / I[2];
        }
        void SpinStep(double q[4], double w[3], const double I[3], double h)
        {
            double k1[3], k2[3], k3[3], k4[3], y[3], mid[3];
            SpinRate(I, w, k1);
            for (int k = 0; k < 3; ++k) y[k] = w[k] + 0.5 * h * k1[k];
            SpinRate(I, y, k2);
            for (int k = 0; k < 3; ++k) y[k] = w[k] + 0.5 * h * k2[k];
            SpinRate(I, y, k3);
            for (int k = 0; k < 3; ++k) y[k] = w[k] + h * k3[k];
            SpinRate(I, y, k4);
            for (int k = 0; k < 3; ++k)
            {
                const double next = w[k] + h / 6.0 * (k1[k] + 2.0 * k2[k] + 2.0 * k3[k] + k4[k]);
                mid[k] = 0.5 * (w[k] + next);
                w[k] = next;
            }
            const double rate = Length(mid), half = 0.5 * rate * h, s = rate > 1e-9 ? std::sin(half) / rate : 0.5 * h, c = std::cos(half);
            const double r[3] = { mid[0] * s, mid[1] * s, mid[2] * s };
            const double x = q[3] * r[0] + q[0] * c + q[1] * r[2] - q[2] * r[1], yq = q[3] * r[1] + q[1] * c + q[2] * r[0] - q[0] * r[2],
                z = q[3] * r[2] + q[2] * c + q[0] * r[1] - q[1] * r[0], a = q[3] * c - q[0] * r[0] - q[1] * r[1] - q[2] * r[2];
            const double n = std::sqrt(x * x + yq * yq + z * z + a * a);
            if (!(n > 0.0)) return;
            q[0] = x / n; q[1] = yq / n; q[2] = z / n; q[3] = a / n;
        }
        // Dördey → Transform açıları (Rz Ry Rx, derece).
        Geometry::Vec3 EulerFrom(const double q[4])
        {
            const double x = q[0], y = q[1], z = q[2], w = q[3];
            constexpr double Deg = 180.0 / Pi;
            return { float(std::atan2(2.0 * (y * z + w * x), 1.0 - 2.0 * (x * x + y * y)) * Deg),
                float(std::asin(std::clamp(2.0 * (w * y - x * z), -1.0, 1.0)) * Deg), float(std::atan2(2.0 * (x * y + w * z), 1.0 - 2.0 * (y * y + z * z)) * Deg) };
        }
        constexpr double DebrisShape[3] = { 1.0, 0.35, 0.8 };   // boyların Lc'ye oranı: yassı levha (Johnson 2001)
    }

    void CombatSystem::Reset()
    {
        m_projectiles.clear(); m_spawned.clear(); m_events.clear(); m_beams.clear(); m_waves.clear(); m_abilities.clear();
        m_fire.clear(); m_targets.clear(); m_prev.clear(); m_lead.clear();
        m_rng.state = seed ? seed : 0x5EED5EED12345ull;
        m_visualCounter = 0;
        m_physics = nullptr;
        m_deadVisuals.clear();
    }

    void CombatSystem::Gravity(const Scene& scene, const double x[3], const double v[3], double a[3]) const
    {
        a[0] = a[1] = a[2] = 0.0;
        if (m_physics) m_physics->TestParticleAcceleration(scene.environment, x, v, a);
    }

    void CombatSystem::EmitEffect(Scene& scene, EnergyEffect fx) const
    {
        double a[3];
        Gravity(scene, fx.position, fx.velocity, a);
        for (int k = 0; k < 3; ++k) fx.acceleration[k] = float(a[k]);
        scene.energyEffects.Emit(fx);
    }

    void CombatSystem::Tumble(Projectile& p, const double impulse[3], const double arm[3]) const
    {
        // Merkez dışı darbe: ΔL = r × J, ω += I⁻¹ ΔL (gövde ekseni; J ve I kütleye bölünmüş, m/s ve m²). Sınır: 2 tur/s.
        const double L[3] = { arm[1] * impulse[2] - arm[2] * impulse[1], arm[2] * impulse[0] - arm[0] * impulse[2], arm[0] * impulse[1] - arm[1] * impulse[0] };
        for (int k = 0; k < 3; ++k) p.omega[k] += L[k] / std::max(p.inertia[k], 1e-6);
        constexpr double MaxSpin = 4.0 * Pi;
        const double w = Length(p.omega);
        if (w > MaxSpin) for (double& o : p.omega) o *= MaxSpin / w;
    }

    bool CombatSystem::HasCombat(const Scene& scene)
    {
        for (const Entity& e : scene.Entities()) if (e.combat) return true;
        return false;
    }

    void CombatSystem::Initialize(Entity& e)
    {
        CombatComponent& c = *e.combat;
        c.initialized = true;
        c.hull = c.hullMax;
        c.states.assign(c.weapons.size(), WeaponState{});
        for (size_t i = 0; i < c.weapons.size(); ++i)
        {
            c.states[i].ammo = c.weapons[i].ammo;
            c.states[i].temperature = SinkTemperature + 50.0;
        }
        c.selected = c.weapons.empty() ? 0 : std::clamp(c.selected, 0, int(c.weapons.size()) - 1);
        c.destroyed = c.disabled = c.captured = false;
        c.deorbitLeft = 0.0;
        c.shield = c.shieldMax;
        c.energy = c.energyMax;
        c.lastHitTime = -1e9;
        c.stunnedFor = c.jammedFor = c.jamError = c.shieldFlash = 0.0;
        for (AbilityState& a : c.abilityStates) a = AbilityState{};
    }

    EntityId CombatSystem::TargetOf(EntityId shooter) const
    {
        auto it = m_targets.find(shooter);
        return it == m_targets.end() ? InvalidEntity : it->second;
    }

    void CombatSystem::BeginFrame(Scene& scene, double)
    {
        m_events.clear();
        m_beams.clear();
        for (Entity& e : scene.Entities())
        {
            if (!e.combat) continue;
            if (!e.combat->initialized) Initialize(e);
            e.combat->laserHeating = 0.0;
        }
    }

    void CombatSystem::ApplyCommand(Scene&, Entity& e, const VehicleCommand& cmd)
    {
        if (!e.combat) return;
        CombatComponent& c = *e.combat;
        if (!c.initialized) Initialize(e);
        const int n = int(c.weapons.size());
        if (n > 0)
        {
            if (cmd.selectWeapon >= 0 && cmd.selectWeapon < n) c.selected = cmd.selectWeapon;
            if (cmd.cycleWeapon != 0) c.selected = ((c.selected + cmd.cycleWeapon) % n + n) % n;
        }
        if (cmd.aimAssist == 0) c.aimAssist = false;
        else if (cmd.aimAssist == 1) c.aimAssist = true;
        else if (cmd.aimAssist == 2) c.aimAssist = !c.aimAssist;
        m_fire[e.id] = cmd.fire && !c.destroyed && !c.disabled && c.stunnedFor <= 0.0;
        if (cmd.abilities != 0 && !c.destroyed && !c.disabled && c.stunnedFor <= 0.0) m_abilities[e.id] |= cmd.abilities;
    }

    bool CombatSystem::Muzzle(const Entity& e, const WeaponSpec& w, double pos[3], double axis[3])
    {
        double R[9];
        RotationMatrix(e.transform, R);
        const double m[3] = { w.mount[0] * e.transform.scale.x, w.mount[1] * e.transform.scale.y, w.mount[2] * e.transform.scale.z };
        double a[3] = { w.axis[0], w.axis[1], w.axis[2] };
        const double al = Length(a);
        if (al <= 0.0) { a[0] = 0; a[1] = 1; a[2] = 0; }
        else for (double& x : a) x /= al;
        double off[3];
        ToWorld(R, m, off);
        ToWorld(R, a, axis);
        double p[3];
        Pos(e, p);
        for (int k = 0; k < 3; ++k) pos[k] = p[k] + off[k];
        return true;
    }

    bool CombatSystem::Turret(const Scene& scene, const PhysicsWorld& physics, const Entity& e, const WeaponSpec& w, double axis[3]) const
    {
        // Taret: nişan yönü gövde ekseninin yalpa konisi içindeyse namlu o yöne döner (atış denetimi, hedef: TargetOf).
        if (w.gimbalDeg <= 0.0 || (e.combat && e.combat->jammedFor > 0.0)) return false;   // karıştırma taret çözümünü bozar
        const Entity* t = scene.Find(TargetOf(e.id));
        if (!t || !t->active || (e.combat && t->combat && t->combat->team != e.combat->team && Hidden(scene, *t))) return false;
        double d[3], tof = 0.0;
        if (!Lead(scene, physics, e, *t, d, tof)) return false;
        const double c = Dot(d, axis);
        if (c < std::cos(w.gimbalDeg * Pi / 180.0)) return false;
        for (int k = 0; k < 3; ++k) axis[k] = d[k];
        return true;
    }

    double CombatSystem::BoundingRadius(const Entity& e)
    {
        if (!e.combat) return 0.0;
        double r = 0.0;
        const double s[3] = { std::fabs(e.transform.scale.x), std::fabs(e.transform.scale.y), std::fabs(e.transform.scale.z) };
        for (const HitBox& b : e.combat->hitboxes)
        {
            double q = 0.0;
            for (int k = 0; k < 3; ++k) { const double x = (std::fabs(b.center[k]) + b.half[k]) * s[k]; q += x * x; }
            r = std::max(r, std::sqrt(q));
        }
        return r;
    }

    void CombatSystem::Spawn(const Projectile& p) { m_spawned.push_back(p); }

    void CombatSystem::Emit(Scene& scene, const double at[3], const double v[3], double radius, double luminance, const float color[3],
        double life, double t, int count, double spread)
    {
        const double scale = scene.environment.LuminanceScale();
        double g[3];
        Gravity(scene, at, v, g);
        for (int i = 0; i < count; ++i)
        {
            Particle p;
            const double u = 2.0 * m_rng.Uniform() - 1.0, th = 2.0 * Pi * m_rng.Uniform(), rr = std::sqrt(std::max(0.0, 1.0 - u * u));
            const double sp = spread * (count > 1 ? m_rng.Uniform() : 0.0);
            const double d[3] = { rr * std::cos(th), rr * std::sin(th), u };
            for (int k = 0; k < 3; ++k)
            {
                p.position[k] = at[k];
                // Kaynağın hızı taşıyıcı hızdır (kesin doğrusal); saçılma hızı ona eklenir. Çekim: ½ g t².
                p.velocity[k] = float(d[k] * sp);
                p.air[k] = float(v[k]);
                p.accel[k] = float(g[k]);
            }
            p.birth = t;
            p.life = float(life);
            p.decay = float(std::max(life * 0.35, 1e-3));
            // Boşlukta sürükleme yok: gevşeme süresi çok büyük (x ≈ x₀ + v₀ t).
            p.tau = 1.0e3f;
            p.radius = float(radius);
            p.diffusion = 0.0f;
            p.opticalDepth = 0.0f;
            for (int k = 0; k < 3; ++k) p.color[k] = float(color[k] * luminance / scale);
            p.kind = ParticleKind::Glow;
            p.solid = count > 1;
            scene.particles.Emit(p);
        }
    }

    // --- Fizik adımı kancaları -------------------------------------------------------------------------------------

    void CombatSystem::PreStep(Scene& scene, const PhysicsWorld&, double, double h)
    {
        // Ağ kitinin yörüngeden çıkarma itkisi: Dünya'ya göre hızın tersine sabit itki (RemoveDEBRIS sürükleme yelkeni/itki
        // kiti yerine itki: Δv bütçesi bitene dek). appliedForce: bu sistemin dış kuvvete kattığı pay (diğer sistemlerle toplanır).
        const Entity* frame = nullptr;
        for (const Entity& e : scene.Entities())
            if (e.name == scene.environment.gravityFrame) { frame = &e; break; }
        double vf[3] = { 0, 0, 0 };
        if (frame) Vel(*frame, vf);
        for (Entity& e : scene.Entities())
        {
            if (!e.combat || !e.rigidBody) continue;
            CombatComponent& c = *e.combat;
            double f[3] = { 0, 0, 0 };
            if (e.active && c.captured && c.deorbitLeft > 0.0 && Movable(e))
            {
                double v[3];
                Vel(e, v);
                for (int k = 0; k < 3; ++k) v[k] -= vf[k];
                const double vl = Length(v);
                if (vl > 1e-6)
                    for (int k = 0; k < 3; ++k) f[k] = -c.deorbitThrust * v[k] / vl;
                c.deorbitLeft -= c.deorbitThrust / Mass(e) * h;
                if (c.deorbitLeft <= 0.0)
                {
                    c.deorbitLeft = 0.0;
                    Event ev; ev.type = EventType::Deorbited; ev.target = e.id; ev.time = scene.particles.Now(); Pos(e, ev.position);
                    m_events.push_back(ev);
                }
            }
            for (int k = 0; k < 3; ++k)
            {
                e.rigidBody->externalForce[k] += f[k] - c.appliedForce[k];
                c.appliedForce[k] = f[k];
            }
        }
    }

    void CombatSystem::PostStep(Scene& scene, const PhysicsWorld& physics, double t, double h)
    {
        m_physics = &physics;
        // Adım başı pozları ilk kez görülen varlıklar için şimdiki poz (bu adımda hareketsiz sayılır).
        for (Entity& e : scene.Entities())
        {
            if (!e.combat || !e.active) continue;
            if (!e.combat->initialized) Initialize(e);
            Pose& p = m_prev[e.id];
            if (!p.valid) { Pos(e, p.x); RotationMatrix(e.transform, p.R); p.valid = true; }
        }
        for (Entity& e : scene.Entities())
            if (e.combat && e.active && !e.combat->destroyed) UpdateDefense(scene, e, t, h);
        m_abilities.clear();
        Propagate(scene, physics, t, h);
        Collide(scene, t);
        RamCheck(scene, t);
        HullContacts(scene, t);
        SparkContacts(scene, t, h);
        UpdateWaves(scene, t, h);
        for (Entity& e : scene.Entities())
            if (e.combat && e.active && !e.combat->destroyed) Fire(scene, physics, e, t, h);
        // Yeni atılanlar bir sonraki adımdan itibaren yayılır.
        for (Projectile& p : m_spawned) m_projectiles.push_back(p);
        m_spawned.clear();
        for (const Projectile& p : m_projectiles) if (!p.alive && p.visual != InvalidEntity) m_deadVisuals.push_back(p.visual);
        m_projectiles.erase(std::remove_if(m_projectiles.begin(), m_projectiles.end(), [](const Projectile& p) { return !p.alive; }), m_projectiles.end());
        for (Entity& e : scene.Entities())
        {
            if (!e.combat) continue;
            Pose& p = m_prev[e.id];
            Pos(e, p.x);
            RotationMatrix(e.transform, p.R);
            p.valid = true;
        }
    }

    void CombatSystem::Fire(Scene& scene, const PhysicsWorld& physics, Entity& e, double t, double h)
    {
        CombatComponent& c = *e.combat;
        const bool trigger = m_fire[e.id] && !c.disabled;
        for (size_t i = 0; i < c.weapons.size(); ++i)
        {
            const WeaponSpec& w = c.weapons[i];
            WeaponState& s = c.states[i];
            s.ready = std::max(0.0, s.ready - h);
            const bool selected = int(i) == c.selected;
            if (w.kind == WeaponKind::Laser)
            {
                // Isıl model: C dT/dt = P_atık − ε σ A (T⁴ − T_yutak⁴), P_atık = P (1/η − 1) (toplu kapasite; Gilmore böl. 2).
                const double need = c.energyMax > 0.0 ? w.energyCost * h : 0.0;
                const bool on = selected && trigger && !s.overheated && c.energy >= need;
                if (on) c.energy -= need;
                s.firing = on;
                const double waste = on ? w.laserPower * (1.0 / std::max(w.efficiency, 1e-3) - 1.0) : 0.0;
                const double T = s.temperature;
                const double rad = w.emissivity * StefanBoltzmann * w.radiatorArea * (T * T * T * T - std::pow(SinkTemperature, 4.0));
                s.temperature = T + (waste - rad) / std::max(w.heatCapacity, 1.0) * h;
                if (s.temperature >= w.temperatureLimit) s.overheated = true;
                else if (s.overheated && s.temperature < w.temperatureLimit - 20.0) s.overheated = false;
                if (on) FireLaser(scene, physics, e, w, t, h);
                continue;
            }
            // Salvonun kalan mermileri tetik bırakılsa da çıkar; her mermi menzildeki düşmanlara sırayla paylaştırılır.
            if (s.salvoLeft > 0 && !c.disabled)
            {
                s.salvoTimer -= h;
                if (s.salvoTimer <= 0.0)
                {
                    std::vector<std::pair<double, EntityId>> near;
                    double x0[3];
                    Pos(e, x0);
                    for (const Entity& q : scene.Entities())
                    {
                        if (!q.active || !q.combat || q.combat->destroyed || q.combat->disabled || q.combat->team == c.team || q.combat->team == 0) continue;
                        double xq[3];
                        Pos(q, xq);
                        const double d[3] = { xq[0] - x0[0], xq[1] - x0[1], xq[2] - x0[2] };
                        if (Length(d) < w.range) near.emplace_back(Length(d), q.id);
                    }
                    std::sort(near.begin(), near.end());
                    EntityId to = TargetOf(e.id);
                    if (!near.empty() && s.salvoIndex % 2 == 1) to = near[size_t(s.salvoIndex / 2) % near.size()].second;
                    ++s.salvoIndex;
                    --s.salvoLeft;
                    s.salvoTimer = w.salvoDelay;
                    Launch(scene, physics, e, i, to, t);
                }
            }
            if (!selected || !trigger) { s.latch = false; continue; }
            if (s.ready > 0.0 || s.ammo == 0) continue;
            const bool single = w.kind != WeaponKind::Kinetic && w.kind != WeaponKind::Plasma;
            if (c.energyMax > 0.0 && c.energy < w.energyCost) continue;
            if (single && s.latch) continue;
            EntityId target = TargetOf(e.id);
            const bool guided = w.kind == WeaponKind::Interceptor || w.kind == WeaponKind::Swarm;
            if (guided && (target == InvalidEntity || !scene.Find(target) || !scene.Find(target)->active)) continue;
            s.latch = true;
            s.ready = w.interval;
            if (s.ammo > 0) --s.ammo;
            if (c.energyMax > 0.0) c.energy -= w.energyCost;
            if (w.kind == WeaponKind::Swarm) { s.salvoLeft = std::max(0, w.salvo - 1); s.salvoTimer = w.salvoDelay; s.salvoIndex = 1; }
            Launch(scene, physics, e, i, target, t);
        }
    }

    void CombatSystem::Launch(Scene& scene, const PhysicsWorld& physics, Entity& e, size_t slot, EntityId target, double t)
    {
        CombatComponent& c = *e.combat;
        const WeaponSpec& w = c.weapons[slot];
        const bool guided = w.kind == WeaponKind::Interceptor || w.kind == WeaponKind::Swarm;
        {
            double pos[3], axis[3], vs[3];
            Muzzle(e, w, pos, axis);
            Vel(e, vs);
            if (w.kind == WeaponKind::Emp)
            {
                double x[3];
                Pos(e, x);
                Wave wave;
                wave.kind = w.kind; wave.owner = e.id; wave.team = c.team; wave.born = t;
                wave.maxRadius = w.blastRadius; wave.speed = std::max(w.muzzleSpeed, 1.0); wave.stun = w.stunTime; wave.energy = w.blastEnergy * c.damageScale;
                for (int k = 0; k < 3; ++k) { wave.x[k] = x[k]; wave.v[k] = vs[k]; }
                m_waves.push_back(wave);
                EnergyEffect fx;
                fx.kind = EnergyEffectKind::Shockwave;
                for (int k = 0; k < 3; ++k) { fx.position[k] = x[k]; fx.velocity[k] = vs[k]; }
                fx.birth = t; fx.life = float(w.blastRadius / wave.speed); fx.radius0 = 2.0f; fx.radius1 = float(w.blastRadius);
                WeaponColor(w.kind, fx.color); fx.luminance = 2.5e4f; fx.seed = float(m_rng.Uniform());
                EmitEffect(scene, fx);
                Event ev; ev.type = EventType::Fired; ev.source = e.id; ev.kind = w.kind; ev.time = t;
                for (int k = 0; k < 3; ++k) ev.position[k] = x[k];
                m_events.push_back(ev);
                return;
            }
            if (!guided) Turret(scene, physics, e, w, axis);
            if (c.jammedFor > 0.0 && c.jamError > 0.0)
            {
                // Karıştırma: atış yönüne tohumlu rastgele sapma (oyun kuralı).
                const double s = c.jamError * Pi / 180.0;
                for (double& a : axis) a += (m_rng.Uniform() - 0.5) * 2.0 * s;
                const double al = Length(axis);
                if (al > 0.0) for (double& a : axis) a /= al;
            }
            if (w.kind == WeaponKind::Swarm)
            {
                // Kovandan yelpaze çıkış: her roket biraz farklı yönde.
                for (double& a : axis) a += (m_rng.Uniform() - 0.5) * 0.7;
                const double al = Length(axis);
                if (al > 0.0) for (double& a : axis) a /= al;
            }
            Projectile p;
            p.kind = w.kind;
            p.owner = e.id;
            p.team = c.team;
            p.mass = w.projectileMass;
            p.born = t;
            p.life = w.projectileLife;
            for (int k = 0; k < 3; ++k) { p.x[k] = pos[k]; p.v[k] = vs[k] + axis[k] * w.muzzleSpeed; }
            physics.TestParticleAcceleration(scene.environment, p.x, p.v, p.a);
            p.blastRadius = w.blastRadius;
            p.blastEnergy = w.blastEnergy;
            p.stunTime = w.stunTime;
            p.damageScale = c.damageScale;
            if (guided)
            {
                p.target = target;
                p.deltaV = w.deltaV;
                p.accelMax = w.thrust / std::max(w.projectileMass, 1e-6);
                p.gain = w.navigationGain;
                p.closingSpeed = w.closingSpeed;
            }
            else if (w.kind == WeaponKind::Net)
            {
                p.netRadius = w.netRadius;
                p.deployTime = std::max(w.netDeployTime, 1e-3);
                p.netMaxSpeed = w.netMaxSpeed;
                p.kitThrust = w.deorbitThrust;
                p.kitDeltaV = w.deorbitDeltaV;
            }
            Spawn(p);
            // Geri tepme: momentumun korunumu, M Δv = −m u (u: namlu hızı, araca göre).
            if (Movable(e))
                for (int k = 0; k < 3; ++k) e.rigidBody->velocity[k] -= w.projectileMass * w.muzzleSpeed * axis[k] / Mass(e);
            Event ev; ev.type = EventType::Fired; ev.source = e.id; ev.kind = w.kind; ev.time = t;
            for (int k = 0; k < 3; ++k) ev.position[k] = pos[k];
            m_events.push_back(ev);
            // Namlu ağzı parlaması (barut gazı): kısa ömürlü sıcak gaz.
            if (w.kind == WeaponKind::Kinetic)
            {
                const float col[3] = { 1.0f, 0.75f, 0.45f };
                Emit(scene, pos, vs, 0.25, 2.0e5, col, 0.06, t, 1, 0.0);
            }
            else if (w.kind != WeaponKind::Interceptor && w.kind != WeaponKind::Net)
            {
                float col[3];
                WeaponColor(w.kind, col);
                Emit(scene, pos, vs, w.kind == WeaponKind::Railgun ? 1.2 : 0.6, 1.2e5, col, 0.14, t, 1, 0.0);
                if (w.kind == WeaponKind::Railgun)
                {
                    // Namlu ekseninde sönen iyonlaşma izi (kurgu; arayüz değil sahne efekti).
                    EnergyEffect fx;
                    fx.kind = EnergyEffectKind::Beam;
                    for (int k = 0; k < 3; ++k) { fx.position[k] = pos[k]; fx.end[k] = pos[k] + axis[k] * std::min(w.range, 6000.0); fx.velocity[k] = vs[k]; fx.color[k] = col[k]; }
                    fx.birth = t; fx.life = 0.55f; fx.radius0 = 0.35f; fx.radius1 = 0.9f; fx.luminance = 1.2e5f;
                    EmitEffect(scene, fx);
                }
            }
        }
    }

    void CombatSystem::FireLaser(Scene& scene, const PhysicsWorld& physics, Entity& shooter, const WeaponSpec& w, double t, double h)
    {
        double o[3], d[3];
        Muzzle(shooter, w, o, d);
        Turret(scene, physics, shooter, w, d);
        double best = w.range;
        Entity* hit = nullptr;
        int hitFace = 0;
        const HitBox* hitBox = nullptr;
        for (Entity& e : scene.Entities())
        {
            if (!e.combat || !e.active || e.id == shooter.id || e.combat->destroyed) continue;
            if (shooter.combat->energyMax > 0.0 && e.combat->team == shooter.combat->team) continue;   // dost gemi ışını engellemez (oyun kuralı)
            double x[3];
            Pos(e, x);
            const double rel[3] = { x[0] - o[0], x[1] - o[1], x[2] - o[2] };
            const double along = Dot(rel, d);
            const double br = BoundingRadius(e);
            if (along < -br || along > best + br) continue;
            const double perp2 = Dot(rel, rel) - along * along;
            if (perp2 > br * br) continue;
            double R[9];
            RotationMatrix(e.transform, R);
            double ob[3], db[3];
            ToBody(R, rel, ob);
            for (double& q : ob) q = -q;   // ışın başlangıcı, varlık merkezine göre
            ToBody(R, d, db);
            const double sc[3] = { e.transform.scale.x, e.transform.scale.y, e.transform.scale.z };
            for (const HitBox& b : e.combat->hitboxes)
            {
                const double c[3] = { b.center[0] * sc[0], b.center[1] * sc[1], b.center[2] * sc[2] };
                const double hb[3] = { b.half[0] * std::fabs(sc[0]), b.half[1] * std::fabs(sc[1]), b.half[2] * std::fabs(sc[2]) };
                double s = 0.0; int face = 0;
                if (Ballistics::RayBox(ob, db, best, c, hb, s, face) && s < best) { best = s; hit = &e; hitFace = face; hitBox = &b; }
            }
        }
        Beam beam;
        beam.owner = shooter.id;
        for (int k = 0; k < 3; ++k) { beam.from[k] = o[k]; beam.to[k] = o[k] + d[k] * best; }
        if (hit && hitBox)
        {
            // Vurulan yüzün eşdeğer daire yarıçapı a = √(A/π), A = yüzün iki yarı boyutunun çarpımı × 4.
            const int axis = std::abs(hitFace) - 1;
            const double sc[3] = { std::fabs(hit->transform.scale.x), std::fabs(hit->transform.scale.y), std::fabs(hit->transform.scale.z) };
            double area = 1.0;
            for (int k = 0; k < 3; ++k) if (k != axis) area *= 2.0 * hitBox->half[k] * sc[k];
            if (axis < 0) area = 4.0 * hitBox->half[0] * sc[0] * hitBox->half[1] * sc[1];
            const double a = std::sqrt(area / Pi);
            const double wz = Ballistics::BeamRadius(w.beamWaist, w.wavelength, w.beamQuality, best);
            const double absorbed = hit->combat->absorptivity * w.laserPower * shooter.combat->damageScale * Ballistics::ApertureFraction(a, wz);
            beam.hit = hit->id;
            beam.power = absorbed;
            CombatComponent& hc = *hit->combat;
            hc.laserHeating += absorbed;
            double hx[3];
            Pos(*hit, hx);
            for (int k = 0; k < 3; ++k) hc.laserSpot[k] = float(beam.to[k] - hx[k]);
            Damage(scene, *hit, absorbed * h, shooter.id, WeaponKind::Laser, false, beam.to, t);
        }
        m_beams.push_back(beam);
    }

    void CombatSystem::Propagate(Scene& scene, const PhysicsWorld& physics, double t, double h)
    {
        const SceneEnvironment& env = scene.environment;
        double center[3] = { 0, 0, 0 };
        bool hasCenter = false;
        if (const Entity* c = scene.Find(domainCenter)) { Pos(*c, center); hasCenter = true; }
        for (Projectile& p : m_projectiles)
        {
            if (!p.alive) continue;
            if (p.debris && t - p.born > p.life) { p.alive = false; continue; }
            if (p.visual != InvalidEntity) SpinStep(p.q, p.omega, p.inertia, h);
            if (!p.debris && t - p.born > p.life)
            {
                p.alive = false;
                Event ev; ev.type = EventType::Expired; ev.source = p.owner; ev.kind = p.kind; ev.time = t;
                for (int k = 0; k < 3; ++k) ev.position[k] = p.x[k];
                m_events.push_back(ev);
                continue;
            }
            // Güdüm ivmesi (önleyici): adım içinde sabit.
            double ac[3] = { 0, 0, 0 };
            if ((p.kind == WeaponKind::Interceptor || p.kind == WeaponKind::Swarm) && !p.debris && p.deltaV > 0.0)
            {
                const Entity* tg = scene.Find(p.target);
                const bool lost = !tg || !tg->active || (tg->combat && (tg->combat->destroyed || (tg->combat->disabled && p.kind == WeaponKind::Swarm)));
                if (lost && p.kind == WeaponKind::Swarm)
                {
                    // Hedefi yok olan roket en yakın düşmana yönelir.
                    double best = 3000.0;
                    p.target = InvalidEntity;
                    for (const Entity& q : scene.Entities())
                    {
                        if (!q.active || !q.combat || q.combat->destroyed || q.combat->disabled || q.combat->team == p.team || q.combat->team == 0) continue;
                        double xq[3];
                        Pos(q, xq);
                        const double d[3] = { xq[0] - p.x[0], xq[1] - p.x[1], xq[2] - p.x[2] };
                        if (Length(d) < best) { best = Length(d); p.target = q.id; }
                    }
                    tg = scene.Find(p.target);
                }
                if (p.enemyDecoyed || (tg && tg->active && !(tg->combat && tg->combat->destroyed)))
                {
                    double tx[3], tv[3];
                    if (p.enemyDecoyed)
                        for (int k = 0; k < 3; ++k) { tx[k] = p.decoy[k]; tv[k] = p.decoyV[k]; p.decoy[k] += p.decoyV[k] * h; }
                    else { Pos(*tg, tx); Vel(*tg, tv); }
                    // Bu kod fizik adımından sonra çalışır: hedef t+h anındadır, mermi t anında. Aynı ana getirilir; yoksa yörünge
                    // hızında (7,7 km/s) hedef bir adımlık yol (~128 m) kadar ileride görünür ve güdüm ıskalar.
                    for (int k = 0; k < 3; ++k) tx[k] -= tv[k] * h;
                    const double r[3] = { tx[0] - p.x[0], tx[1] - p.x[1], tx[2] - p.x[2] };
                    const double v[3] = { tv[0] - p.v[0], tv[1] - p.v[1], tv[2] - p.v[2] };
                    double closing = 0.0;
                    Ballistics::ProportionalNavigation(r, v, p.gain, ac, closing);
                    // Eksenel: yaklaşma hızını istenen değere çeker (zaman sabiti 1 s).
                    const double rl = Length(r);
                    if (rl > 0.0)
                        for (int k = 0; k < 3; ++k) ac[k] += (p.closingSpeed - closing) * 1.0 * r[k] / rl;
                    const double al = Length(ac);
                    if (al > p.accelMax) for (double& x : ac) x *= p.accelMax / al;
                    const double used = Length(ac) * h;
                    if (used > p.deltaV) for (double& x : ac) x *= p.deltaV / used;
                    p.deltaV = std::max(0.0, p.deltaV - Length(ac) * h);
                }
            }
            for (int k = 0; k < 3; ++k) p.guidance[k] = ac[k];
            // Hız-Verlet (Swope ve ark. 1982); çekim a(x) konumla, güdüm a_c adım içinde sabit.
            for (int k = 0; k < 3; ++k)
            {
                p.px[k] = p.x[k];
                p.x[k] += p.v[k] * h + 0.5 * (p.a[k] + ac[k]) * h * h;
            }
            double a1[3];
            physics.TestParticleAcceleration(env, p.x, p.v, a1);
            for (int k = 0; k < 3; ++k)
            {
                p.v[k] += 0.5 * (p.a[k] + a1[k]) * h + ac[k] * h;
                p.a[k] = a1[k];
            }
            if (hasCenter)
            {
                const double d[3] = { p.x[0] - center[0], p.x[1] - center[1], p.x[2] - center[2] };
                if (Dot(d, d) > domainRadius * domainRadius) p.alive = false;
            }
        }
    }

    void CombatSystem::Collide(Scene& scene, double t)
    {
        for (Projectile& p : m_projectiles)
        {
            if (!p.alive) continue;
            const double seg = std::sqrt((p.x[0] - p.px[0]) * (p.x[0] - p.px[0]) + (p.x[1] - p.px[1]) * (p.x[1] - p.px[1]) + (p.x[2] - p.px[2]) * (p.x[2] - p.px[2]));
            for (Entity& e : scene.Entities())
            {
                if (!e.combat || !e.active || e.combat->destroyed || e.combat->hitboxes.empty()) continue;
                // Atan araç kendi mermisinden korunur (namludan çıkış); enkaz ise herkese çarpar (kopan aracın kendisi hariç).
                if (e.id == p.owner) continue;
                if (!p.debris && p.blastEnergy > 0.0 && (e.combat->team == p.team || (p.team == 1 && e.combat->team == 0))) continue;   // kurgu mermi dosta çarpmaz (oyun kuralı)
                const Pose& pp = m_prev[e.id];
                double x1[3];
                Pos(e, x1);
                const double br = BoundingRadius(e);
                // Kaba eleme: kesitin hedefe en yakın noktası, sınır küresi + hedefin adımdaki yer değiştirmesi.
                const double move = std::sqrt((x1[0] - pp.x[0]) * (x1[0] - pp.x[0]) + (x1[1] - pp.x[1]) * (x1[1] - pp.x[1]) + (x1[2] - pp.x[2]) * (x1[2] - pp.x[2]));
                double tt = 0.0;
                const double dist = Ballistics::ClosestOnSegment(p.px, p.x, x1, tt);
                const double fuze = p.debris ? 0.0 : p.kind == WeaponKind::Interceptor || p.kind == WeaponKind::Swarm || p.kind == WeaponKind::Plasma ? ProximityFuze
                    : p.kind == WeaponKind::Nova ? 0.4 * p.blastRadius : 0.0;
                const double reach = p.kind == WeaponKind::Net && !p.debris ? p.netRadius : 0.0;
                if (dist > br + move + seg * 0.0 + fuze + reach + 1.0) continue;

                double R1[9];
                RotationMatrix(e.transform, R1);
                // Kesit hedefin kutu çerçevesinde: başlangıç adım başı pozla, bitiş adım sonu pozla.
                double q0[3], q1[3];
                {
                    const double w0[3] = { p.px[0] - pp.x[0], p.px[1] - pp.x[1], p.px[2] - pp.x[2] };
                    const double w1[3] = { p.x[0] - x1[0], p.x[1] - x1[1], p.x[2] - x1[2] };
                    ToBody(pp.R, w0, q0);
                    ToBody(R1, w1, q1);
                }
                double tv[3];
                Vel(e, tv);
                const double vrel[3] = { p.v[0] - tv[0], p.v[1] - tv[1], p.v[2] - tv[2] };

                if (p.kind == WeaponKind::Net && !p.debris)
                {
                    // Ağ: hedef merkezi ağ ağzı içinden geçer mi? Göreli kesit q0→q1 ile merkez (0) arası en yakın uzaklık.
                    const double zero[3] = { 0, 0, 0 };
                    double s = 0.0;
                    const double miss = Ballistics::ClosestOnSegment(q0, q1, zero, s);
                    const double age = t - p.born;
                    const double radius = p.netRadius * std::min(1.0, age / p.deployTime);
                    if (miss > radius) continue;
                    p.alive = false;
                    Event ev; ev.target = e.id; ev.source = p.owner; ev.kind = WeaponKind::Net; ev.time = t;
                    for (int k = 0; k < 3; ++k) ev.position[k] = p.px[k] + s * (p.x[k] - p.px[k]);
                    if (Length(vrel) > p.netMaxSpeed || e.combat->team == 0)
                    {
                        ev.type = EventType::NetTorn;
                        m_events.push_back(ev);
                        break;
                    }
                    CombatComponent& c = *e.combat;
                    c.captured = true;
                    c.disabled = true;
                    c.lastHitBy = p.owner;
                    c.deorbitLeft = p.kitDeltaV;
                    c.deorbitThrust = p.kitThrust;
                    // Tam esnek olmayan yakalama: momentum korunur, ağ kütlesi hedefe eklenir.
                    if (Movable(e))
                    {
                        const double M = Mass(e);
                        for (int k = 0; k < 3; ++k) e.rigidBody->velocity[k] += p.mass * vrel[k] / (M + p.mass);
                        e.rigidBody->mass = M + p.mass;
                    }
                    ev.type = EventType::Captured;
                    m_events.push_back(ev);
                    break;
                }

                double sc[3] = { e.transform.scale.x, e.transform.scale.y, e.transform.scale.z };
                bool hitAny = false;
                double hitT = 2.0;
                int hitFace = 0;
                const double margin = fuze + (p.debris ? 0.3 * p.lc : 0.0);   // enkazın kendi yarıçapı
                for (const HitBox& b : e.combat->hitboxes)
                {
                    const double c[3] = { b.center[0] * sc[0], b.center[1] * sc[1], b.center[2] * sc[2] };
                    double hb[3] = { b.half[0] * std::fabs(sc[0]) + margin, b.half[1] * std::fabs(sc[1]) + margin, b.half[2] * std::fabs(sc[2]) + margin };
                    double s = 0.0; int face = 0;
                    if (Ballistics::SegmentBox(q0, q1, c, hb, s, face) && s < hitT) { hitT = s; hitFace = face; hitAny = true; }
                }
                if (!hitAny) continue;
                double at[3];
                for (int k = 0; k < 3; ++k) at[k] = p.px[k] + hitT * (p.x[k] - p.px[k]);
                if (p.debris && Length(vrel) < DebrisBounceSpeed)
                {
                    double n[3] = { 0, 0, 0 }, nb[3] = { 0, 0, 0 };
                    const int axis = std::abs(hitFace) - 1;
                    if (axis >= 0 && axis < 3) nb[axis] = hitFace > 0 ? 1.0 : -1.0;
                    ToWorld(R1, nb, n);
                    // İçeride doğan ya da uzaklaşan parça çarpmaz.
                    if (axis >= 0 && axis < 3 && Dot(vrel, n) < 0.0) Bounce(scene, p, e, at, n, tv, t);
                    break;
                }
                p.alive = false;
                // Kinetik enerji (göreli): E = ½ m |v_göreli|².
                const double energy = 0.5 * p.mass * Dot(vrel, vrel);
                // Momentum aktarımı (tam esnek olmayan; mermi kütlesi araca eklenmez — kraterden ejekta olarak ayrıldığı
                // varsayılır ve ejektanın momentumu ihmal edilir: aktarılan momentum m v_göreli).
                if (Movable(e))
                    for (int k = 0; k < 3; ++k) e.rigidBody->velocity[k] += p.mass * vrel[k] / Mass(e);
                if (!p.debris && p.blastEnergy > 0.0)
                {
                    Detonate(scene, p, at, tv, e.id, t);
                    break;
                }
                const float col[3] = { 1.0f, 0.85f, 0.6f };
                // Çarpma parlaması (hiper hızlı çarpmanın ışık darbesi): ışıklılık enerjiyle ölçeklenir.
                Emit(scene, at, tv, 0.3 + 0.002 * std::sqrt(energy), 3.0e5, col, 0.12, t, 1, 0.0);
                Damage(scene, e, energy * (p.debris ? 1.0 : p.damageScale), p.owner, p.kind, p.debris, at, t);
                break;
            }
        }
    }

    void CombatSystem::RamCheck(Scene& scene, double t)
    {
        // Kamikaze dron ve çarpışan araçlar: iki savaş varlığının kutu kümeleri değdiğinde ikisine de
        // E = ½ μ |v_göreli|² (μ = m₁m₂/(m₁+m₂), indirgenmiş kütle; tam esnek olmayan çarpışmada ısıya giden enerji).
        // Değme sınaması: A'nın merkezinin göreli kesiti, B'nin kutularının A'nın sınır yarıçapının yarısı kadar şişirilmiş
        // hâliyle (Minkowski toplamının kaba üst sınırı değil iç sınırı: küçük aracın gövdesinin yarısı girince değme sayılır).
        std::vector<Entity*> list;
        for (Entity& e : scene.Entities())
            if (e.combat && e.active && !e.combat->destroyed && !e.combat->hitboxes.empty() && e.rigidBody) list.push_back(&e);
        for (size_t i = 0; i < list.size(); ++i)
        {
            Entity& a = *list[i];
            if (a.combat->autonomy != CombatAutonomy::Drone) continue;
            for (size_t j = 0; j < list.size(); ++j)
            {
                if (i == j) continue;
                Entity& b = *list[j];
                if (b.combat->team == a.combat->team || a.combat->destroyed || b.combat->destroyed) continue;
                double xa[3], xb[3];
                Pos(a, xa); Pos(b, xb);
                const double d[3] = { xa[0] - xb[0], xa[1] - xb[1], xa[2] - xb[2] };
                const double ra = BoundingRadius(a), rb = BoundingRadius(b);
                if (Dot(d, d) > (ra + rb + 50.0) * (ra + rb + 50.0)) continue;
                const Pose& pa = m_prev[a.id];
                const Pose& pb = m_prev[b.id];
                double R1[9];
                RotationMatrix(b.transform, R1);
                const double w0[3] = { pa.x[0] - pb.x[0], pa.x[1] - pb.x[1], pa.x[2] - pb.x[2] };
                double q0[3], q1[3];
                ToBody(pb.R, w0, q0);
                ToBody(R1, d, q1);
                const double grow = 0.5 * ra;
                const double sc[3] = { b.transform.scale.x, b.transform.scale.y, b.transform.scale.z };
                bool touch = false;
                for (const HitBox& hbx : b.combat->hitboxes)
                {
                    const double c[3] = { hbx.center[0] * sc[0], hbx.center[1] * sc[1], hbx.center[2] * sc[2] };
                    const double hb[3] = { hbx.half[0] * std::fabs(sc[0]) + grow, hbx.half[1] * std::fabs(sc[1]) + grow, hbx.half[2] * std::fabs(sc[2]) + grow };
                    double s = 0.0; int face = 0;
                    if (Ballistics::SegmentBox(q0, q1, c, hb, s, face)) { touch = true; break; }
                }
                if (!touch) continue;
                double va[3], vb[3];
                Vel(a, va); Vel(b, vb);
                const double vr[3] = { va[0] - vb[0], va[1] - vb[1], va[2] - vb[2] };
                const double ma = Mass(a), mb = Mass(b);
                const bool bKin = !Movable(b);
                const double mu = bKin ? ma : ma * mb / (ma + mb);
                const double energy = 0.5 * mu * Dot(vr, vr);
                // Tam esnek olmayan çarpışma: ortak kütle merkezi hızı (kinematik hedef: A, B'nin hızını alır).
                if (!bKin)
                {
                    double vc[3];
                    for (int k = 0; k < 3; ++k) vc[k] = (ma * va[k] + mb * vb[k]) / (ma + mb);
                    for (int k = 0; k < 3; ++k) { a.rigidBody->velocity[k] = vc[k]; b.rigidBody->velocity[k] = vc[k]; }
                }
                else for (int k = 0; k < 3; ++k) a.rigidBody->velocity[k] = vb[k];
                double at[3];
                for (int k = 0; k < 3; ++k) at[k] = 0.5 * (xa[k] + xb[k]);
                // Parçalanan kütle NASA modelinden: büyük cisme göre özgül enerji ≥ 40 J/g ise yıkıcı (iki cismin tamamı), değilse
                // krater: M = m_küçük v² (km/s). Kinematik büyük cisim (ISS) kütlesiyle sayılır.
                {
                    const double mBig = std::max(ma, mb), mSmall = std::min(ma, mb);
                    bool catastrophic = false;
                    const double fm = Fragmentation::CollisionMass(mBig, mSmall, Length(vr), &catastrophic);
                    m_fragmentMass = catastrophic ? -1.0 : std::min(fm, mSmall);
                }
                Damage(scene, b, energy, a.id, WeaponKind::Kinetic, false, at, t);
                Damage(scene, a, energy, b.id, WeaponKind::Kinetic, false, at, t);
                m_fragmentMass = -1.0;
            }
        }
    }

    void CombatSystem::Damage(Scene& scene, Entity& target, double energy, EntityId source, WeaponKind kind, bool debris,
        const double at[3], double time)
    {
        if (!target.combat || target.combat->destroyed) return;
        CombatComponent& c = *target.combat;
        // Emici alan (kurgu): kendi ya da yakındaki dostun etkin alanı zararın bir bölümünü alır.
        if (c.team == 1 || c.team == 0)
            for (const Entity& f : scene.Entities())
            {
                if (!f.active || !f.combat || f.combat->team != 1) continue;
                const AbilitySpec& a = f.combat->abilities[int(AbilityKind::Absorber)];
                if (!a.available || f.combat->abilityStates[int(AbilityKind::Absorber)].left <= 0.0) continue;
                double xf[3], xt[3];
                Pos(f, xf); Pos(target, xt);
                const double d[3] = { xf[0] - xt[0], xf[1] - xt[1], xf[2] - xt[2] };
                if (f.id != target.id && Length(d) > a.radius) continue;
                energy *= 1.0 - std::clamp(a.strength, 0.0, 1.0);
                break;
            }
        c.lastHitBy = source;
        c.lastHitTime = time;
        // Kalkan (kurgu): önce kalkan azalır; silaha göre çarpan ve delme oranı (CombatTypes: ShieldMultiplier, ShieldPierce).
        if (c.shield > 0.0 && energy > 0.0)
        {
            double xt[3];
            Pos(target, xt);
            double dir[3] = { at[0] - xt[0], at[1] - xt[1], at[2] - xt[2] };
            const double dl = Length(dir);
            if (dl > 1e-6) for (int k = 0; k < 3; ++k) c.shieldHit[k] = float(dir[k] / dl);
            const bool wasQuiet = c.shieldFlash < 0.6;
            c.shieldFlash = 1.0;
            const double through = energy * (debris ? 0.0 : ShieldPierce(kind)), load = (energy - through) * (debris ? 1.0 : ShieldMultiplier(kind));
            const double taken = std::min(c.shield, load);
            c.shield -= taken;
            const double rest = load > 0.0 ? (load - taken) / load * (energy - through) : 0.0;
            if (kind != WeaponKind::Laser || wasQuiet || c.shield <= 0.0)
            {
                Event sh; sh.type = c.shield <= 0.0 ? EventType::ShieldDown : EventType::ShieldHit; sh.target = target.id; sh.source = source;
                sh.kind = kind; sh.debris = debris; sh.energy = taken; sh.time = time;
                for (int k = 0; k < 3; ++k) sh.position[k] = at[k];
                m_events.push_back(sh);
            }
            energy = through + rest;
            if (energy <= 0.0) return;
        }
        c.hull -= energy;
        Event ev; ev.type = EventType::Hit; ev.target = target.id; ev.source = source; ev.kind = kind; ev.debris = debris;
        ev.energy = energy; ev.time = time;
        for (int k = 0; k < 3; ++k) ev.position[k] = at[k];
        // Lazer her adımda ısıtır: olay listesini şişirmemek için lazer isabeti karede bir kez (birikimli enerjiyle) yazılır.
        bool merged = false;
        if (kind == WeaponKind::Laser)
            for (Event& old : m_events)
                if (old.type == EventType::Hit && old.kind == WeaponKind::Laser && old.target == target.id && old.source == source)
                {
                    old.energy += energy;
                    for (int k = 0; k < 3; ++k) old.position[k] = at[k];
                    merged = true;
                    break;
                }
        if (!merged) m_events.push_back(ev);
        if (c.hull > 0.0) return;
        c.hull = 0.0;
        if (kind == WeaponKind::Laser && c.team != 0)
        {
            // Lazer: gövde delinmeden işlevini yitirir (algılayıcı/güç birimleri yanar), parçalanmaz.
            if (!c.disabled)
            {
                c.disabled = true;
                Event d = ev; d.type = EventType::Disabled;
                m_events.push_back(d);
            }
            return;
        }
        Destroy(scene, target, source, time, 0.0, kind);
    }

    void CombatSystem::Destroy(Scene& scene, Entity& target, EntityId source, double time, double extraMass, WeaponKind kind)
    {
        if (!target.combat || target.combat->destroyed) return;
        CombatComponent& c = *target.combat;
        c.destroyed = true;
        c.disabled = true;
        c.hull = 0.0;
        Event ev; ev.type = EventType::Destroyed; ev.target = target.id; ev.source = source; ev.time = time; ev.kind = kind;
        Pos(target, ev.position);
        m_events.push_back(ev);
        double x[3], v[3];
        Pos(target, x);
        Vel(target, v);
        // Korunan cisim (takım 0) oyun sonu olarak "yok edildi" olur; parçalanması benzetilmez.
        if (c.team == 0) return;

        // Parçalanma: yıkıcı çarpışma, kopan kütle = aracın kütlesi (+ çarpan). NASA standart parçalanma modeli.
        // Kopan kütle: çarpışmada NASA modelinin verdiği (RamCheck), yoksa aracın tamamı (dayanımı biten aracın yapısal kopması:
        // oyun kuralı) + çarpan.
        const double M = m_fragmentMass >= 0.0 ? m_fragmentMass : Mass(target) + extraMass;
        std::vector<Fragmentation::Fragment> frags = Fragmentation::Breakup(M, fragmentation, m_rng);
        const double spread = 0.25 * BoundingRadius(target);
        size_t visuals = 0;
        for (const Fragmentation::Fragment& f : frags)
        {
            if (m_projectiles.size() + m_spawned.size() >= maxDebris) break;
            Projectile p;
            p.debris = true;
            p.owner = target.id;
            p.team = -1;
            p.mass = f.mass;
            p.lc = f.lc;
            p.born = time;
            const bool large = f.lc >= DebrisVisualMinLc && visuals < MaxDebrisVisuals;
            const double* span = large ? largeDebrisLife : smallDebrisLife;
            p.life = span[1] > 0.0 ? span[0] + (span[1] - span[0]) * m_rng.Uniform() : 1e30;
            const double u = 2.0 * m_rng.Uniform() - 1.0, th = 2.0 * Pi * m_rng.Uniform(), rr = std::sqrt(std::max(0.0, 1.0 - u * u));
            const double off[3] = { rr * std::cos(th), rr * std::sin(th), u };
            const double rad = spread * std::cbrt(m_rng.Uniform());
            for (int k = 0; k < 3; ++k)
            {
                p.x[k] = x[k] + off[k] * rad;
                p.v[k] = v[k] + f.dv[k];
                p.px[k] = p.x[k];
            }
            if (m_physics) m_physics->TestParticleAcceleration(scene.environment, p.x, p.v, p.a);
            if (large)
            {
                // Kopma darbesi parçanın rastgele bir noktasına uygulanır: rastgele moment, rastgele takla.
                p.wantsVisual = true;
                ++visuals;
                double d[3], arm[3], qn = 0.0;
                for (int k = 0; k < 3; ++k) d[k] = f.lc * DebrisShape[k];
                for (int k = 0; k < 3; ++k) p.inertia[k] = (d[(k + 1) % 3] * d[(k + 1) % 3] + d[(k + 2) % 3] * d[(k + 2) % 3]) / 12.0;
                for (int k = 0; k < 3; ++k) arm[k] = 0.25 * (m_rng.Uniform() - 0.5) * d[k];
                for (double& c4 : p.q) { c4 = m_rng.Normal(); qn += c4 * c4; }   // eş dağılımlı yönelim (Marsaglia 1972)
                qn = std::sqrt(std::max(qn, 1e-12));
                for (double& c4 : p.q) c4 /= qn;
                Tumble(p, f.dv, arm);
            }
            Spawn(p);
        }
        // Patlama: sıcak parçacık bulutu ve ışık darbesi (görsel; kızgın metal kıvılcımları ~2000 K).
        const float flash[3] = { 1.0f, 0.82f, 0.55f };
        const double r = std::max(1.0, BoundingRadius(target));
        Emit(scene, x, v, 1.5 * r, 4.0e5, flash, 0.35, time, 1, 0.0);
        float spark[3];
        const double L = BlackbodyLuminance(2000.0);
        BlackbodyColor(2000.0, 1.0, spark);
        Emit(scene, x, v, 0.08, L, spark, 1.6, time, 140, 60.0);
        // Aşamalı patlama (görsel): çekirdek topu, gecikmeli ikincil patlamalar, genişleyen dalga ve uzun ömürlü korlar.
        const double big = c.rank >= 2 ? 3.0 : c.rank == 1 ? 1.5 : 1.0, R = big * std::max(6.0, 4.0 * r);
        const float fire[3] = { 1.0f, 0.42f, 0.12f }, hot[3] = { 1.0f, 0.8f, 0.55f };
        Fireball(scene, x, v, R, 1.5 + 0.7 * big, fire, 6.0e4, time);
        for (int i = 0, n = int(3 * big); i < n; ++i)
        {
            double at[3];
            for (int k = 0; k < 3; ++k) at[k] = x[k] + (m_rng.Uniform() - 0.5) * 1.6 * R;
            const double delay = 0.12 + 0.55 * big * m_rng.Uniform();
            for (int k = 0; k < 3; ++k) at[k] += v[k] * delay;   // doğduğu anda aracın kütle merkezinin yanında
            Fireball(scene, at, v, R * (0.3 + 0.3 * m_rng.Uniform()), 0.9, hot, 7.0e4, time + delay);
        }
        EnergyEffect ring;
        ring.kind = EnergyEffectKind::Shockwave;
        for (int k = 0; k < 3; ++k) { ring.position[k] = x[k]; ring.velocity[k] = v[k]; ring.color[k] = hot[k]; }
        ring.birth = time; ring.life = float(0.7 * big); ring.radius0 = float(0.3 * R); ring.radius1 = float(4.0 * R); ring.luminance = 6.0e3f;
        EmitEffect(scene, ring);
        Emit(scene, x, v, 0.12, 0.6 * L, spark, 3.5, time, int(110 * big), 25.0 * big);
        // Varlık devre dışı: fizik, araç denetimi ve çizim onu atlar.
        target.active = false;
    }

    void CombatSystem::EndFrame(Scene& scene, double time, float dt)
    {
        // Büyük enkaz parçalarının çizim varlıkları (fizik dışı: konumu deneme parçacığından gelir).
        for (Projectile& p : m_projectiles)
        {
            if (p.debris && p.wantsVisual && p.visual == InvalidEntity && p.alive)
            {
                MeshRendererComponent mr;
                double unit = 0.0;   // şablon ağı: eşit ölçek
                if (const std::vector<std::string>& names = scene.environment.debrisTemplates; !names.empty())
                {
                    const std::string& name = names[m_visualCounter % names.size()];
                    for (const Entity& t : scene.Entities())
                        if (t.name == name && t.meshRenderer) { mr = *t.meshRenderer; mr.visible = true; unit = p.lc; break; }
                }
                if (unit <= 0.0)
                {
                    mr.mesh = "Cube";
                    mr.material.baseColor[0] = 0.55f; mr.material.baseColor[1] = 0.55f; mr.material.baseColor[2] = 0.58f;
                    mr.material.metallic = 0.6f;
                    mr.material.roughness = 0.55f;
                }
                Entity& e = scene.CreateEntity("Enkaz " + std::to_string(++m_visualCounter));
                e.meshRenderer = std::move(mr);
                for (int k = 0; k < 3; ++k) p.size[k] = float(unit > 0.0 ? unit : p.lc * DebrisShape[k]);
                p.visual = e.id;
                p.wantsVisual = false;
            }
            if (p.visual != InvalidEntity)
            {
                if (Entity* e = scene.Find(p.visual))
                {
                    e->transform.position = { p.x[0], p.x[1], p.x[2] };
                    e->transform.rotationDeg = EulerFrom(p.q);
                    // Ömrünün son 2 saniyesinde küçülerek kaybolur.
                    const float fade = float(std::clamp((p.life - (time - p.born)) / 2.0, 0.0, 1.0));
                    e->transform.scale = { p.size[0] * fade, p.size[1] * fade, p.size[2] * fade };
                }
            }
        }
        for (EntityId id : m_deadVisuals) scene.Destroy(id);
        m_deadVisuals.clear();
        // Küçük enkaz: Güneş'in aydınlattığı, derinlik sınamalı noktalar (duman geçişi: Lambert, gezegen gölgesi dahil). Her kare
        // parçanın yayılmış konumunda yenilenir.
        if (const Entity* view = scene.Find(domainCenter))
        {
            double eye[3];
            Pos(*view, eye);
            size_t drawn = 0;
            for (const Projectile& p : m_projectiles)
            {
                if (!p.alive || !p.debris || p.visual != InvalidEntity || drawn >= MaxDebrisDots) continue;
                const double d[3] = { p.x[0] - eye[0], p.x[1] - eye[1], p.x[2] - eye[2] };
                if (Dot(d, d) > DebrisDotRange * DebrisDotRange) continue;
                ++drawn;
                Particle dot;
                for (int k = 0; k < 3; ++k) { dot.position[k] = p.x[k]; dot.air[k] = float(p.v[k]); dot.color[k] = 0.45f; }
                dot.birth = time;
                dot.life = std::max(0.9f * dt, 1e-3f);
                dot.radius = float(0.5 * p.lc * std::clamp((p.life - (time - p.born)) / 2.0, 0.0, 1.0));
                dot.diffusion = 0.0f;
                dot.opticalDepth = 6.0f;
                if (dot.radius > 0.0f) scene.particles.Emit(dot);
            }
        }
        // İzli mermi (tracer): kendi oksitleyicisiyle yanan piroteknik iz boşlukta da yanar; ışık şiddeti ~2·10⁴ cd
        // (yaklaşık 5 mm yarıçaplı akkor nokta). Her kare kısa ömürlü bir parlama, merminin yayılmış konumunda.
        const float tracer[3] = { 1.0f, 0.55f, 0.25f };
        const float netCol[3] = { 0.6f, 0.9f, 1.0f };
        for (const Projectile& p : m_projectiles)
        {
            if (!p.alive || p.debris) continue;
            if (p.kind == WeaponKind::Plasma || p.kind == WeaponKind::Nova)
            {
                float col[3];
                WeaponColor(p.kind, col);
                Emit(scene, p.x, p.v, p.kind == WeaponKind::Nova ? 1.4 : 0.26, 3.0e5, col, 0.05, time, 1, 0.0);
                // Geride kalan ince iz: parıltı mermiden %3 yavaştır.
                double tv[3];
                for (int k = 0; k < 3; ++k) tv[k] = 0.97 * p.v[k];
                Emit(scene, p.x, tv, p.kind == WeaponKind::Nova ? 0.5 : 0.10, 1.2e5, col, 0.35, time, 1, 1.0);
            }
            else if (p.kind == WeaponKind::Railgun) Emit(scene, p.x, p.v, 0.3, 3.0e5, tracer, 0.05, time, 1, 0.0);
            else if (p.kind == WeaponKind::Swarm)
            {
                float col[3];
                WeaponColor(p.kind, col);
                Emit(scene, p.x, p.v, 0.4, 1.2e5, col, 0.06, time, 1, 0.0);
                // Enerji izi: arkada bırakılan, yavaşça sönen korlar.
                double tv[3];
                for (int k = 0; k < 3; ++k) tv[k] = p.v[k] - 0.25 * p.guidance[k];
                Emit(scene, p.x, tv, 0.16, 5.0e4, col, 0.7, time, 1, 0.0);
            }
            else if (p.kind == WeaponKind::Kinetic) Emit(scene, p.x, p.v, 0.06, 2.0e4 / (Pi * 0.06 * 0.06), tracer, 0.05, time, 1, 0.0);
            else if (p.kind == WeaponKind::Interceptor && Length(p.guidance) > 0.0)
            {
                // Önleyicinin motor alevi (katı yakıtlı küçük motor): güdüm ivmesi varken.
                Emit(scene, p.x, p.v, 0.25, 1.5e5, tracer, 0.06, time, 1, 0.0);
            }
            else if (p.kind == WeaponKind::Net)
            {
                // Ağ kapsülünün yön ışığı (görsel işaret ışığı, LED: ~50 cd).
                Emit(scene, p.x, p.v, 0.1, 50.0 / (Pi * 0.01), netCol, 0.05, time, 1, 0.0);
            }
        }
        // Lazerle ısınan nokta: soğurulan şiddet ışınımla dengelenir, σT⁴ = I (yalnız ışınımlı soğuma, üst sınır kestirimi),
        // kara cisim ışıklılığıyla çizilir. Işın boşlukta görünmez (saçacak ortam yok).
        for (const Beam& b : m_beams)
        {
            const Entity* e = scene.Find(b.hit);
            if (!e || !e->combat || b.power <= 0.0) continue;
            const double spot = 0.1;   // m: noktanın yarıçapı ~ w₀ (yakın alanda ışın bel yarıçapı)
            const double I = b.power / (Pi * spot * spot);
            const double T = std::min(std::pow(I / StefanBoltzmann, 0.25), 3000.0);
            float col[3];
            BlackbodyColor(T, 1.0, col);
            double v[3];
            Vel(*e, v);
            Emit(scene, b.to, v, spot, BlackbodyLuminance(T), col, 0.05, time, 1, 0.0);
        }
        // Otonom araçların sürücü izi (KURGU görünüm): gazla orantılı kısa ışın, gövdenin arkasında. Oyuncunun motoru gerçek egzoz
        // jetiyle çizilir (ThrusterComponent, Effects/RocketPlume).
        for (const Entity& e : scene.Entities())
        {
            if (!e.active || !e.combat || !e.vehicle || e.combat->autonomy == CombatAutonomy::None || e.combat->destroyed) continue;
            const double throttle = e.vehicle->state.throttle;
            if (throttle < 0.03) continue;
            double R[9], x[3], v[3];
            RotationMatrix(e.transform, R);
            Pos(e, x);
            Vel(e, v);
            const double half = 0.5 * e.vehicle->spec.height, length = (1.0 + 3.0 * throttle) * e.vehicle->spec.radius * 2.0;
            EnergyEffect fx;
            fx.kind = EnergyEffectKind::Beam;
            for (int k = 0; k < 3; ++k)
            {
                fx.position[k] = x[k] - R[k * 3 + 1] * half;
                fx.end[k] = x[k] - R[k * 3 + 1] * (half + length);
                fx.velocity[k] = v[k];
            }
            fx.birth = time; fx.life = 0.08f;
            fx.radius0 = fx.radius1 = float(0.3 * e.vehicle->spec.radius);
            const float friendly[3] = { 0.35f, 0.7f, 1.0f }, enemy[3] = { 1.0f, 0.4f, 0.15f };
            for (int k = 0; k < 3; ++k) fx.color[k] = e.combat->team == 2 ? enemy[k] : friendly[k];
            fx.luminance = float(5.0e4 * throttle);
            fx.follow = e.id;
            EmitEffect(scene, fx);
        }
        // Işın görseli (KURGU: boşlukta gerçek ışın görünmez): enerji sistemi olan araçların lazeri sahnede çizilir.
        for (const Beam& b : m_beams)
        {
            const Entity* o = scene.Find(b.owner);
            if (!o || !o->combat || o->combat->energyMax <= 0.0) continue;
            EnergyEffect fx;
            fx.kind = EnergyEffectKind::Beam;
            for (int k = 0; k < 3; ++k) { fx.position[k] = b.from[k]; fx.end[k] = b.to[k]; }
            Vel(*o, fx.velocity);
            fx.birth = time; fx.life = 0.05f; fx.radius0 = 0.14f; fx.radius1 = 0.14f; fx.luminance = 7.0e4f;
            WeaponColor(WeaponKind::Laser, fx.color);
            fx.follow = b.owner;
            EmitEffect(scene, fx);
        }
        // Kalkan küresi: yalnız vurulunca (ve emici alan etkinken) görünür, sonra söner; efekt aracı izler.
        for (Entity& e : scene.Entities())
        {
            if (!e.active || !e.combat) continue;
            const CombatComponent& c = *e.combat;
            const bool absorb = c.abilities[0].available && c.abilityStates[0].left > 0.0;
            if (c.shieldFlash <= 0.02 && !absorb) continue;
            EnergyEffect fx;
            fx.kind = EnergyEffectKind::Shield;
            Pos(e, fx.position); Vel(e, fx.velocity);
            fx.birth = time; fx.life = 0.06f;
            fx.radius0 = fx.radius1 = float(absorb ? std::min(c.abilities[0].radius, 2.2 * BoundingRadius(e)) : 1.25 * BoundingRadius(e));
            const double strength = std::max(c.shieldFlash, absorb ? 0.55 : 0.0);
            const float friendly[3] = { 0.25f, 0.65f, 1.0f }, hostile[3] = { 1.0f, 0.35f, 0.2f }, gold[3] = { 1.0f, 0.75f, 0.25f };
            const float* col = absorb ? gold : c.team == 2 ? hostile : friendly;
            for (int k = 0; k < 3; ++k) { fx.color[k] = col[k]; fx.direction[k] = c.shieldHit[k]; }
            fx.luminance = float(1.6e4 * strength);
            fx.seed = float(std::clamp(1.0 - c.shieldFlash, 0.0, 1.0));   // vuruş halkasının ilerlemesi
            fx.follow = e.id;
            EmitEffect(scene, fx);
        }
        scene.energyEffects.Update(time);
    }

    // --- Kurgu savunma ve alan etkileri (oyun kuralları) --------------------------------------------------------------

    void CombatSystem::Fireball(Scene& scene, const double at[3], const double v[3], double radius, double life, const float color[3], double luminance, double t)
    {
        EnergyEffect fx;
        fx.kind = EnergyEffectKind::Fireball;
        for (int k = 0; k < 3; ++k) { fx.position[k] = at[k]; fx.velocity[k] = v[k]; fx.color[k] = color[k]; }
        fx.birth = t; fx.life = float(life); fx.radius0 = float(0.25 * radius); fx.radius1 = float(radius);
        fx.luminance = float(luminance);
        fx.seed = float(m_rng.Uniform() * 100.0);
        EmitEffect(scene, fx);
    }

    bool CombatSystem::Hidden(const Scene& scene, const Entity& e)
    {
        if (!e.combat) return false;
        double x[3];
        Pos(e, x);
        constexpr int S = int(AbilityKind::Smoke);
        for (const Entity& f : scene.Entities())
        {
            if (!f.active || !f.combat || f.combat->team != e.combat->team) continue;
            const AbilityState& s = f.combat->abilityStates[S];
            if (!f.combat->abilities[S].available || s.left <= 0.0) continue;
            const double d[3] = { x[0] - s.position[0], x[1] - s.position[1], x[2] - s.position[2] };
            if (Length(d) < f.combat->abilities[S].radius) return true;
        }
        return false;
    }

    bool CombatSystem::Repair(Entity& e, double joules)
    {
        if (!e.combat || e.combat->destroyed || e.combat->hull >= e.combat->hullMax) return false;
        e.combat->hull = std::min(e.combat->hullMax, e.combat->hull + joules);
        return true;
    }

    bool CombatSystem::Rearm(Entity& e, double fraction)
    {
        if (!e.combat || e.combat->destroyed) return false;
        bool any = false;
        CombatComponent& c = *e.combat;
        for (size_t i = 0; i < c.weapons.size() && i < c.states.size(); ++i)
        {
            const int full = c.weapons[i].ammo;
            if (full <= 0 || c.states[i].ammo >= full) continue;
            c.states[i].ammo = std::min(full, c.states[i].ammo + std::max(1, int(std::lround(full * fraction))));
            any = true;
        }
        return any;
    }

    void CombatSystem::Stun(Entity& e, double seconds, EntityId source, double t)
    {
        if (!e.combat || seconds <= 0.0) return;
        CombatComponent& c = *e.combat;
        c.stunnedFor = std::max(c.stunnedFor, seconds * (c.rank >= 2 ? 0.4 : 1.0));   // komuta gemisi daha dirençli
        Event ev; ev.type = EventType::Stunned; ev.target = e.id; ev.source = source; ev.kind = WeaponKind::Emp; ev.time = t;
        Pos(e, ev.position);
        m_events.push_back(ev);
    }

    void CombatSystem::UpdateDefense(Scene& scene, Entity& e, double t, double h)
    {
        CombatComponent& c = *e.combat;
        c.stunnedFor = std::max(0.0, c.stunnedFor - h);
        c.jammedFor = std::max(0.0, c.jammedFor - h);
        c.shieldFlash = std::max(0.0, c.shieldFlash - h / 0.7);
        if (c.stunnedFor > 0.0) m_fire[e.id] = false;
        if (c.energyMax > 0.0) c.energy = std::min(c.energyMax, c.energy + c.energyRegen * h);
        if (c.shieldMax > 0.0 && !c.disabled && c.stunnedFor <= 0.0 && t - c.lastHitTime > c.shieldDelay)
            c.shield = std::min(c.shieldMax, c.shield + c.shieldRegen * h);
        if (auto it = m_abilities.find(e.id); it != m_abilities.end())
            for (int i = 0; i < AbilityCount; ++i)
                if (it->second & (1u << i)) UseAbility(scene, e, static_cast<AbilityKind>(i), t);
        double x[3], v[3];
        Pos(e, x); Vel(e, v);
        for (int i = 0; i < AbilityCount; ++i)
        {
            if (!c.abilities[i].available) continue;
            AbilityState& s = c.abilityStates[i];
            s.ready = std::max(0.0, s.ready - h);
            s.left = std::max(0.0, s.left - h);
            if (s.left <= 0.0) continue;
            // Bırakılan bulut / flare araçlarla aynı çekimde düşer (yarı örtük Euler).
            double g[3];
            Gravity(scene, s.position, s.velocity, g);
            for (int k = 0; k < 3; ++k) { s.velocity[k] += g[k] * h; s.position[k] += s.velocity[k] * h; }
        }
        // Karıştırma: etkin yetenek ya da sürekli yayan araç; yarıçaptaki düşman takımın nişanı bozulur.
        const AbilitySpec& js = c.abilities[int(AbilityKind::Jammer)];
        const bool active = js.available && c.abilityStates[int(AbilityKind::Jammer)].left > 0.0;
        const double radius = active ? js.radius : c.jamRadius > 0.0 && !c.disabled && c.stunnedFor <= 0.0 ? c.jamRadius : 0.0;
        if (radius > 0.0)
            for (Entity& q : scene.Entities())
            {
                if (!q.active || !q.combat || q.combat->team == c.team || q.combat->team == 0 || q.combat->destroyed) continue;
                double xq[3];
                Pos(q, xq);
                const double d[3] = { xq[0] - x[0], xq[1] - x[1], xq[2] - x[2] };
                if (Length(d) > radius) continue;
                q.combat->jammedFor = std::max(q.combat->jammedFor, 0.4);
                q.combat->jamError = active ? js.strength : 2.0;
            }
    }

    void CombatSystem::UseAbility(Scene& scene, Entity& e, AbilityKind kind, double t)
    {
        CombatComponent& c = *e.combat;
        const int i = int(kind);
        const AbilitySpec& a = c.abilities[i];
        AbilityState& s = c.abilityStates[i];
        if (!a.available || s.ready > 0.0 || (c.energyMax > 0.0 && c.energy < a.energyCost)) return;
        if (c.energyMax > 0.0) c.energy -= a.energyCost;
        s.ready = a.cooldown;
        s.left = a.duration;
        Pos(e, s.position); Vel(e, s.velocity);
        Event ev; ev.type = EventType::Ability; ev.source = e.id; ev.ability = i; ev.time = t;
        Pos(e, ev.position);
        m_events.push_back(ev);
        if (kind == AbilityKind::Flare)
        {
            double R[9];
            RotationMatrix(e.transform, R);
            const float hot[3] = { 1.0f, 0.62f, 0.25f };
            for (int n = 0; n < 10; ++n)
            {
                double fv[3];
                for (int k = 0; k < 3; ++k) fv[k] = s.velocity[k] - R[k * 3 + 1] * 25.0 + (m_rng.Uniform() - 0.5) * 60.0;
                Emit(scene, s.position, fv, 0.16, 1.6e6, hot, float(a.duration), t, 1, 0.0);
                Emit(scene, s.position, fv, 0.05, 6.0e5, hot, float(0.5 * a.duration), t, 6, 5.0);   // çevresine saçılan kıvılcımlar
            }
            for (Projectile& p : m_projectiles)
            {
                if (!p.alive || p.debris || p.team == c.team || (p.kind != WeaponKind::Interceptor && p.kind != WeaponKind::Swarm)) continue;
                const double d[3] = { p.x[0] - s.position[0], p.x[1] - s.position[1], p.x[2] - s.position[2] };
                if (Length(d) > a.radius) continue;
                p.enemyDecoyed = true;
                for (int k = 0; k < 3; ++k) { p.decoy[k] = s.position[k]; p.decoyV[k] = s.velocity[k] - R[k * 3 + 1] * 25.0; }
                p.life = std::min(p.life, t - p.born + a.duration);
            }
        }
        else if (kind == AbilityKind::Smoke)
        {
            double g[3];
            Gravity(scene, s.position, s.velocity, g);
            // Yanıltma bulutu: soğuran duman parçacıkları (ParticleKind::Smoke) bırakıldığı yerde araçla aynı yörüngede kalır.
            for (int n = 0; n < 90; ++n)
            {
                Particle p;
                const double u = 2.0 * m_rng.Uniform() - 1.0, th = 2.0 * Pi * m_rng.Uniform(), q = std::sqrt(std::max(0.0, 1.0 - u * u));
                const double dir[3] = { q * std::cos(th), q * std::sin(th), u }, reach = 0.55 * a.radius * std::cbrt(m_rng.Uniform());
                for (int k = 0; k < 3; ++k)
                {
                    p.position[k] = s.position[k];
                    p.velocity[k] = float(dir[k] * reach / 0.8);   // τ ile durur: yer değiştirme = v τ
                    p.air[k] = float(s.velocity[k]);
                    p.accel[k] = float(g[k]);
                    p.color[k] = 0.55f + 0.08f * k;
                }
                p.birth = t; p.life = float(a.duration + 1.5); p.tau = 0.8f; p.decay = p.life;
                p.radius = float(0.05 * a.radius); p.diffusion = float(0.0009 * a.radius * a.radius); p.opticalDepth = 1.6f;
                p.kind = ParticleKind::Smoke;
                scene.particles.Emit(p);
            }
        }
        else if (kind == AbilityKind::Jammer)
        {
            EnergyEffect fx;
            fx.kind = EnergyEffectKind::Shockwave;
            for (int k = 0; k < 3; ++k) { fx.position[k] = s.position[k]; fx.velocity[k] = s.velocity[k]; }
            fx.birth = t; fx.life = 1.2f; fx.radius0 = 3.0f; fx.radius1 = float(a.radius);
            fx.color[0] = 0.7f; fx.color[1] = 0.4f; fx.color[2] = 1.0f; fx.luminance = 7.0e3f;
            EmitEffect(scene, fx);
        }
    }

    void CombatSystem::Detonate(Scene& scene, const Projectile& p, const double at[3], const double v[3], EntityId direct, double t)
    {
        float col[3];
        WeaponColor(p.kind, col);
        Event ev; ev.type = EventType::Blast; ev.source = p.owner; ev.target = direct; ev.kind = p.kind; ev.time = t; ev.energy = p.blastEnergy;
        for (int k = 0; k < 3; ++k) ev.position[k] = at[k];
        m_events.push_back(ev);
        if (p.kind == WeaponKind::Nova)
        {
            Wave w;
            w.kind = p.kind; w.owner = p.owner; w.team = p.team; w.born = t; w.maxRadius = p.blastRadius; w.speed = 260.0;
            w.energy = p.blastEnergy * p.damageScale; w.stun = p.stunTime;
            for (int k = 0; k < 3; ++k) { w.x[k] = at[k]; w.v[k] = v[k]; }
            m_waves.push_back(w);
            Fireball(scene, at, v, 0.35 * p.blastRadius, 1.6, col, 1.2e5, t);
            EnergyEffect fx;
            fx.kind = EnergyEffectKind::Shockwave;
            for (int k = 0; k < 3; ++k) { fx.position[k] = at[k]; fx.velocity[k] = v[k]; fx.color[k] = col[k]; }
            fx.birth = t; fx.life = float(p.blastRadius / w.speed); fx.radius0 = 2.0f; fx.radius1 = float(p.blastRadius); fx.luminance = 3.0e4f;
            EmitEffect(scene, fx);
            return;
        }
        Fireball(scene, at, v, std::max(3.0, 0.6 * p.blastRadius), 0.55, col, 9.0e4, t);
        Emit(scene, at, v, 0.12, 9.0e4, col, 0.8, t, 14, 40.0);
        if (Entity* e = scene.Find(direct)) Damage(scene, *e, p.blastEnergy * p.damageScale, p.owner, p.kind, false, at, t);
        if (p.blastRadius <= 0.0) return;
        for (Entity& e : scene.Entities())
        {
            if (!e.active || !e.combat || e.id == direct || e.combat->destroyed || e.combat->team == p.team || e.combat->team == 0) continue;
            double x[3];
            Pos(e, x);
            const double d[3] = { x[0] - at[0], x[1] - at[1], x[2] - at[2] };
            const double gap = std::max(0.0, Length(d) - BoundingRadius(e));
            if (gap >= p.blastRadius) continue;
            const double f = 1.0 - gap / p.blastRadius;
            Damage(scene, e, 0.6 * p.blastEnergy * p.damageScale * f * f, p.owner, p.kind, false, at, t);
        }
    }

    void CombatSystem::HullContacts(Scene& scene, double t)
    {
        // Enerji sistemi olan araçların (oyuncu) gövde teması: küre – yönlü kutu, darbe j = −(1 + e) v_n μ (Ericson, "Real-Time
        // Collision Detection" §5.1.4 en yakın nokta; e = 0,35). Zarar: normal çarpışma enerjisinin %15'i (oyun kuralı).
        for (Entity& a : scene.Entities())
        {
            if (!a.active || !a.combat || a.combat->destroyed || a.combat->energyMax <= 0.0 || a.combat->autonomy != CombatAutonomy::None || !Movable(a)) continue;
            const double ra = 0.45 * BoundingRadius(a);
            double xa[3];
            Pos(a, xa);
            for (Entity& b : scene.Entities())
            {
                if (b.id == a.id || !b.active || !b.combat || b.combat->destroyed || !b.rigidBody || b.combat->autonomy == CombatAutonomy::Escort) continue;
                double xb[3];
                Pos(b, xb);
                const double w[3] = { xa[0] - xb[0], xa[1] - xb[1], xa[2] - xb[2] };
                const double reach = ra + BoundingRadius(b);
                if (Dot(w, w) > reach * reach) continue;
                double R[9], q[3];
                RotationMatrix(b.transform, R);
                ToBody(R, w, q);
                double best = ra, n[3] = { 0, 0, 0 };
                const double sc[3] = { std::fabs(b.transform.scale.x), std::fabs(b.transform.scale.y), std::fabs(b.transform.scale.z) };
                for (const HitBox& h : b.combat->hitboxes)
                {
                    double d[3], inside = 1e30;
                    int axis = 0;
                    for (int k = 0; k < 3; ++k)
                    {
                        const double c = h.center[k] * sc[k], e = h.half[k] * sc[k], rel = q[k] - c;
                        d[k] = rel - std::clamp(rel, -e, e);
                        if (e - std::fabs(rel) < inside) { inside = e - std::fabs(rel); axis = k; }
                    }
                    const double l = Length(d);
                    if (l >= best) continue;
                    if (l > 1e-9) { best = l; for (int k = 0; k < 3; ++k) n[k] = d[k] / l; }
                    else { best = 0.0; for (int k = 0; k < 3; ++k) n[k] = k == axis ? (q[k] >= h.center[k] * sc[k] ? 1.0 : -1.0) : 0.0; }
                }
                if (best >= ra) continue;
                double nw[3], va[3], vb[3];
                ToWorld(R, n, nw);
                Vel(a, va); Vel(b, vb);
                const double vr[3] = { va[0] - vb[0], va[1] - vb[1], va[2] - vb[2] }, vn = Dot(vr, nw);
                if (vn >= 0.0) continue;   // uzaklaşıyor
                const double ma = Mass(a), mb = Mass(b), mu = Movable(b) ? ma * mb / (ma + mb) : ma, j = -(1.0 + 0.35) * vn * mu;
                for (int k = 0; k < 3; ++k)
                {
                    a.rigidBody->velocity[k] += j / ma * nw[k];
                    if (Movable(b)) b.rigidBody->velocity[k] -= j / mb * nw[k];
                }
                if (vn > -3.0) continue;   // yumuşak temas zarar vermez
                double at[3];
                for (int k = 0; k < 3; ++k) at[k] = xa[k] - nw[k] * best;
                const double energy = 0.15 * 0.5 * mu * vn * vn;
                const float spark[3] = { 1.0f, 0.7f, 0.35f };
                Emit(scene, at, vb, 0.1, 1.5e5, spark, 0.7, t, 20, 18.0);
                Damage(scene, b, energy, a.id, WeaponKind::Kinetic, false, at, t);
                Damage(scene, a, energy, b.id, WeaponKind::Kinetic, false, at, t);
            }
        }
    }

    void CombatSystem::Bounce(Scene& scene, Projectile& p, Entity& e, const double at[3], const double n[3], const double hull[3], double t)
    {
        // Sekme: normal darbe j = −(1 + ε) v_n μ, teğet hız Coulomb sürtünmesiyle azalır (|Δv_t| ≤ μ_s (1 + ε)|v_n|; Baraff, SIGGRAPH
        // 1997 ders notları). ε = 0,4, μ_s = 0,3: metal–metal yaklaşık değerler. Zarar: yitirilen hareket enerjisi.
        constexpr double Restitution = 0.4, Friction = 0.3;
        const double m = std::max(p.mass, 1e-6), M = Movable(e) ? Mass(e) : 0.0, mu = M > 0.0 ? m * M / (m + M) : m;
        double v[3], vt[3], dv[3];
        for (int k = 0; k < 3; ++k) v[k] = p.v[k] - hull[k];
        const double vn = Dot(v, n), before = 0.5 * mu * Dot(v, v);
        for (int k = 0; k < 3; ++k) vt[k] = v[k] - vn * n[k];
        const double slide = Length(vt), cut = slide > 1e-9 ? std::min(1.0, Friction * (1.0 + Restitution) * std::fabs(vn) / slide) : 0.0;
        for (int k = 0; k < 3; ++k) dv[k] = (-(1.0 + Restitution) * vn * n[k] - cut * vt[k]) * mu / m;
        for (int k = 0; k < 3; ++k)
        {
            p.v[k] += dv[k];
            p.x[k] = at[k] + n[k] * 0.02;
            if (M > 0.0) e.rigidBody->velocity[k] -= m / M * dv[k];
        }
        double after[3];
        for (int k = 0; k < 3; ++k) after[k] = v[k] + dv[k] * m / mu;
        // Oyun kuralı: seken tek parça oyuncunun dayanımının (gövde + kalkan) en çok %12'sini alır; yakın patlama tek vuruşta öldürmez.
        const double lost = std::max(0.0, before - 0.5 * mu * Dot(after, after));
        const CombatComponent& hit = *e.combat;
        const double energy = hit.energyMax > 0.0 ? std::min(lost, 0.12 * (hit.hullMax + hit.shieldMax)) : lost;
        if (p.visual != InvalidEntity)
        {
            double arm[3];
            for (int k = 0; k < 3; ++k) arm[k] = 0.4 * (m_rng.Uniform() - 0.5) * p.lc * DebrisShape[k];
            Tumble(p, dv, arm);
        }
        else p.life = std::min(p.life, t - p.born + 0.8);   // küçük parça seker ve kaybolur (oyun kuralı)
        const float col[3] = { 1.0f, 0.75f, 0.45f };
        Emit(scene, at, hull, 0.05, 1.2e5, col, 0.45, t, p.visual != InvalidEntity ? 18 : 7, 9.0);
        Damage(scene, e, energy, p.owner, p.kind, true, at, t);
    }

    void CombatSystem::SparkContacts(Scene& scene, double t, double h)
    {
        for (Entity& e : scene.Entities())
        {
            if (!e.active || !e.combat || e.combat->destroyed || e.combat->energyMax <= 0.0 || e.combat->autonomy != CombatAutonomy::None) continue;
            const Pose& pose = m_prev[e.id];
            double x1[3], v1[3], R1[9];
            Pos(e, x1); Vel(e, v1);
            RotationMatrix(e.transform, R1);
            const double reach = BoundingRadius(e) + 1.0;
            const double sc[3] = { std::fabs(e.transform.scale.x), std::fabs(e.transform.scale.y), std::fabs(e.transform.scale.z) };
            for (Particle& p : scene.particles.Items())
            {
                if (!p.solid || t - h < p.birth || t - p.birth > p.life) continue;   // adım: [t − h, t]
                double a[3], b[3];
                ParticleSystem::PositionAt(p, t, b);
                const double w1[3] = { b[0] - x1[0], b[1] - x1[1], b[2] - x1[2] };
                if (Dot(w1, w1) > reach * reach) continue;
                ParticleSystem::PositionAt(p, t - h, a);
                const double w0[3] = { a[0] - pose.x[0], a[1] - pose.x[1], a[2] - pose.x[2] };
                double q0[3], q1[3];
                ToBody(pose.R, w0, q0);
                ToBody(R1, w1, q1);
                double first = 2.0;
                int face = 0;
                for (const HitBox& box : e.combat->hitboxes)
                {
                    const double c[3] = { box.center[0] * e.transform.scale.x, box.center[1] * e.transform.scale.y, box.center[2] * e.transform.scale.z };
                    const double half[3] = { box.half[0] * sc[0], box.half[1] * sc[1], box.half[2] * sc[2] };
                    double s = 0.0;
                    int f = 0;
                    if (Ballistics::SegmentBox(q0, q1, c, half, s, f) && s < first) { first = s; face = f; }
                }
                const int axis = std::abs(face) - 1;
                if (first > 1.0 || axis < 0 || axis > 2) continue;
                double nb[3] = { 0, 0, 0 }, n[3], rel[3];
                nb[axis] = face > 0 ? 1.0 : -1.0;
                ToWorld(R1, nb, n);
                for (int k = 0; k < 3; ++k) rel[k] = p.air[k] + p.velocity[k] + p.accel[k] * (t - p.birth) - v1[k];
                const double vn = Dot(rel, n);
                if (vn >= 0.0) continue;
                // Kıvılcım 0,35 geri tepmeyle seker, yarım saniyede söner.
                const double bodyAt[3] = { q0[0] + first * (q1[0] - q0[0]), q0[1] + first * (q1[1] - q0[1]), q0[2] + first * (q1[2] - q0[2]) };
                double at[3];
                ToWorld(R1, bodyAt, at);
                for (int k = 0; k < 3; ++k)
                {
                    p.position[k] = x1[k] + at[k] + 0.02 * n[k];
                    p.velocity[k] = float(0.6 * (rel[k] - 1.35 * vn * n[k]));
                    p.air[k] = float(v1[k]);
                }
                p.birth = t;
                p.life = std::min(p.life, 0.5f);
                p.decay = 0.2f;
                p.solid = false;
                Event ev; ev.type = EventType::SparkHit; ev.target = e.id; ev.time = t; ev.debris = true;
                for (int k = 0; k < 3; ++k) ev.position[k] = p.position[k];
                m_events.push_back(ev);
            }
        }
    }

    void CombatSystem::UpdateWaves(Scene& scene, double t, double h)
    {
        for (Wave& w : m_waves)
        {
            w.radius = std::min(w.maxRadius, (t - w.born + h) * w.speed);
            for (int k = 0; k < 3; ++k) w.x[k] += w.v[k] * h;
            for (Entity& e : scene.Entities())
            {
                if (!e.active || !e.combat || e.combat->destroyed || e.combat->team == w.team || e.combat->team == 0) continue;
                if (std::find(w.hit.begin(), w.hit.end(), e.id) != w.hit.end()) continue;
                double x[3];
                Pos(e, x);
                const double d[3] = { x[0] - w.x[0], x[1] - w.x[1], x[2] - w.x[2] };
                const double gap = std::max(0.0, Length(d) - BoundingRadius(e));
                if (gap > w.radius) continue;
                w.hit.push_back(e.id);
                if (w.kind == WeaponKind::Emp)
                {
                    if (e.combat->shield > 0.0)
                    {
                        e.combat->shield = e.combat->rank >= 2 ? 0.5 * e.combat->shield : 0.0;
                        e.combat->shieldFlash = 1.0;
                        e.combat->lastHitTime = t;
                        Event ev; ev.type = e.combat->shield > 0.0 ? EventType::ShieldHit : EventType::ShieldDown; ev.target = e.id; ev.source = w.owner; ev.kind = w.kind; ev.time = t;
                        for (int k = 0; k < 3; ++k) ev.position[k] = x[k];
                        m_events.push_back(ev);
                    }
                    Stun(e, w.stun, w.owner, t);
                }
                if (w.energy > 0.0)
                {
                    const double f = 1.0 - 0.6 * gap / std::max(w.maxRadius, 1.0);
                    Damage(scene, e, w.energy * f, w.owner, w.kind, false, x, t);
                }
            }
        }
        m_waves.erase(std::remove_if(m_waves.begin(), m_waves.end(), [](const Wave& w) { return w.radius >= w.maxRadius; }), m_waves.end());
    }

    // --- Nişan çözümü ----------------------------------------------------------------------------------------------

    bool CombatSystem::Lead(const Scene& scene, const PhysicsWorld& physics, const Entity& shooter, const Entity& target, double dir[3], double& tof) const
    {
        if (!shooter.combat || shooter.combat->weapons.empty()) return false;
        const WeaponSpec& w = shooter.combat->weapons[std::clamp(shooter.combat->selected, 0, int(shooter.combat->weapons.size()) - 1)];
        double m[3], axis[3], vs[3], xt[3], vt[3];
        Muzzle(shooter, w, m, axis);
        Vel(shooter, vs);
        Pos(target, xt);
        Vel(target, vt);
        const double rel[3] = { xt[0] - m[0], xt[1] - m[1], xt[2] - m[2] };
        const double dist = Length(rel);
        if (dist <= 0.0) return false;
        if (w.kind == WeaponKind::Laser || w.kind == WeaponKind::Interceptor || w.kind == WeaponKind::Swarm || w.kind == WeaponKind::Emp || w.muzzleSpeed <= 0.0)
        {
            for (int k = 0; k < 3; ++k) dir[k] = rel[k] / dist;
            tof = w.kind == WeaponKind::Laser ? dist / SpeedOfLight : 0.0;
            return true;
        }
        const SceneEnvironment& env = scene.environment;
        // Çekim alanında yayılım (hız-Verlet, N alt adım).
        auto propagate = [&](const double x0[3], const double v0[3], double T, double out[3]) {
            constexpr int N = 24;
            const double hh = T / N;
            double x[3] = { x0[0], x0[1], x0[2] }, v[3] = { v0[0], v0[1], v0[2] }, a[3], a1[3];
            physics.TestParticleAcceleration(env, x, v, a);
            for (int i = 0; i < N; ++i)
            {
                for (int k = 0; k < 3; ++k) x[k] += v[k] * hh + 0.5 * a[k] * hh * hh;
                physics.TestParticleAcceleration(env, x, v, a1);
                for (int k = 0; k < 3; ++k) { v[k] += 0.5 * (a[k] + a1[k]) * hh; a[k] = a1[k]; }
            }
            for (int k = 0; k < 3; ++k) out[k] = x[k];
        };
        // Sabit nokta yinelemesi: hedefin T anındaki yeri P_t(T); merminin sapması G = P_m(T) − ağız − V₀ T;
        // istenen göreli yön u = (P_t − ağız − G − v_atıcı T) / |…|, T = |P_t − ağız − G − v_atıcı T| / u_namlu.
        tof = dist / w.muzzleSpeed;
        double u[3] = { rel[0] / dist, rel[1] / dist, rel[2] / dist };
        double G[3] = { 0, 0, 0 };
        for (int it = 0; it < 8; ++it)
        {
            if (tof > w.projectileLife * 1.5) return false;
            double pt[3];
            propagate(xt, vt, tof, pt);
            double v0[3];
            for (int k = 0; k < 3; ++k) v0[k] = vs[k] + u[k] * w.muzzleSpeed;
            double pm[3];
            propagate(m, v0, tof, pm);
            for (int k = 0; k < 3; ++k) G[k] = pm[k] - m[k] - v0[k] * tof;
            double need[3];
            for (int k = 0; k < 3; ++k) need[k] = pt[k] - m[k] - G[k] - vs[k] * tof;
            const double nl = Length(need);
            if (nl <= 0.0) break;
            for (int k = 0; k < 3; ++k) u[k] = need[k] / nl;
            const double next = nl / w.muzzleSpeed;
            const bool done = std::fabs(next - tof) < 1e-5;
            tof = next;
            if (done) break;
        }
        for (int k = 0; k < 3; ++k) dir[k] = u[k];
        return true;
    }

    void CombatSystem::Observe(const Scene& scene, const Entity& e, VehicleObservation& out) const
    {
        if (!e.combat) return;
        const CombatComponent& c = *e.combat;
        out.hasCombat = true;
        out.team = c.team;
        out.hull = c.hull;
        out.hullMax = c.hullMax;
        out.weaponCount = int(c.weapons.size());
        out.aimAssist = c.aimAssist;
        out.shield = c.shield; out.shieldMax = c.shieldMax;
        out.energy = c.energy; out.energyMax = c.energyMax;
        out.stunned = c.stunnedFor; out.jammed = c.jammedFor;
        for (int i = 0; i < AbilityCount; ++i)
        {
            out.abilityReady[i] = c.abilities[i].available ? c.abilityStates[i].ready : -1.0;
            out.abilityActive[i] = c.abilityStates[i].left;
        }
        out.incomingGuided = 0;
        for (const Projectile& p : m_projectiles)
            if (p.alive && !p.debris && p.team != c.team && p.target == e.id && !p.enemyDecoyed) ++out.incomingGuided;
        if (c.weapons.empty()) { out.weapon = -1; return; }
        const int i = std::clamp(c.selected, 0, int(c.weapons.size()) - 1);
        out.weapon = i;
        out.weaponKind = int(c.weapons[i].kind);
        const WeaponState* s = i < int(c.states.size()) ? &c.states[i] : nullptr;
        out.ammo = s ? s->ammo : c.weapons[i].ammo;
        out.weaponReady = s ? s->ready : 0.0;
        out.weaponEnergy = c.weapons[i].energyCost;
        if (c.weapons[i].kind == WeaponKind::Laser && s)
        {
            out.laserTemperature = s->temperature;
            out.laserTemperatureLimit = c.weapons[i].temperatureLimit;
        }
        out.hasLead = false;
        const Entity* t = scene.Find(TargetOf(e.id));
        const bool hidden = t && t->combat && t->combat->team != c.team && (Hidden(scene, *t) || c.jammedFor > 0.0);
        if (t && t->active && m_physics && !hidden)
        {
            double d[3], tof = 0.0;
            if (Lead(scene, *m_physics, e, *t, d, tof))
            {
                out.hasLead = true;
                for (int k = 0; k < 3; ++k) out.leadDirection[k] = d[k];
                out.leadTime = tof;
            }
        }
    }
}
