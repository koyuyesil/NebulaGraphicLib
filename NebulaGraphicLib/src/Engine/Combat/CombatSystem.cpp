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

    void CombatSystem::Reset()
    {
        m_projectiles.clear(); m_spawned.clear(); m_events.clear(); m_beams.clear();
        m_fire.clear(); m_targets.clear(); m_prev.clear(); m_lead.clear();
        m_rng.state = seed ? seed : 0x5EED5EED12345ull;
        m_visualCounter = 0;
        m_physics = nullptr;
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
        m_fire[e.id] = cmd.fire && !c.destroyed && !c.disabled;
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
        if (w.gimbalDeg <= 0.0) return false;
        const Entity* t = scene.Find(TargetOf(e.id));
        if (!t || !t->active) return false;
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
        for (int i = 0; i < count; ++i)
        {
            Particle p;
            const double u = 2.0 * m_rng.Uniform() - 1.0, th = 2.0 * Pi * m_rng.Uniform(), rr = std::sqrt(std::max(0.0, 1.0 - u * u));
            const double sp = spread * (count > 1 ? m_rng.Uniform() : 0.0);
            const double d[3] = { rr * std::cos(th), rr * std::sin(th), u };
            for (int k = 0; k < 3; ++k)
            {
                p.position[k] = at[k];
                p.velocity[k] = float(v[k] + d[k] * sp);
                p.air[k] = 0.0f;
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
        Propagate(scene, physics, t, h);
        Collide(scene, t);
        RamCheck(scene, t);
        for (Entity& e : scene.Entities())
            if (e.combat && e.active && !e.combat->destroyed) Fire(scene, physics, e, t, h);
        // Yeni atılanlar bir sonraki adımdan itibaren yayılır.
        for (Projectile& p : m_spawned) m_projectiles.push_back(p);
        m_spawned.clear();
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
                const bool on = selected && trigger && !s.overheated;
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
            if (!selected || !trigger) { s.latch = false; continue; }
            if (s.ready > 0.0 || s.ammo == 0) continue;
            const bool single = w.kind == WeaponKind::Interceptor || w.kind == WeaponKind::Net;
            if (single && s.latch) continue;
            EntityId target = TargetOf(e.id);
            if (w.kind == WeaponKind::Interceptor && (target == InvalidEntity || !scene.Find(target) || !scene.Find(target)->active)) continue;
            s.latch = true;
            s.ready = w.interval;
            if (s.ammo > 0) --s.ammo;

            double pos[3], axis[3], vs[3];
            Muzzle(e, w, pos, axis);
            if (w.kind != WeaponKind::Interceptor) Turret(scene, physics, e, w, axis);
            Vel(e, vs);
            Projectile p;
            p.kind = w.kind;
            p.owner = e.id;
            p.team = c.team;
            p.mass = w.projectileMass;
            p.born = t;
            p.life = w.projectileLife;
            for (int k = 0; k < 3; ++k) { p.x[k] = pos[k]; p.v[k] = vs[k] + axis[k] * w.muzzleSpeed; }
            physics.TestParticleAcceleration(scene.environment, p.x, p.v, p.a);
            if (w.kind == WeaponKind::Interceptor)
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
            const double absorbed = hit->combat->absorptivity * w.laserPower * Ballistics::ApertureFraction(a, wz);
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
            if (p.kind == WeaponKind::Interceptor && p.deltaV > 0.0)
            {
                const Entity* tg = scene.Find(p.target);
                if (tg && tg->active && !(tg->combat && tg->combat->destroyed))
                {
                    double tx[3], tv[3];
                    Pos(*tg, tx);
                    Vel(*tg, tv);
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
                const Pose& pp = m_prev[e.id];
                double x1[3];
                Pos(e, x1);
                const double br = BoundingRadius(e);
                // Kaba eleme: kesitin hedefe en yakın noktası, sınır küresi + hedefin adımdaki yer değiştirmesi.
                const double move = std::sqrt((x1[0] - pp.x[0]) * (x1[0] - pp.x[0]) + (x1[1] - pp.x[1]) * (x1[1] - pp.x[1]) + (x1[2] - pp.x[2]) * (x1[2] - pp.x[2]));
                double tt = 0.0;
                const double dist = Ballistics::ClosestOnSegment(p.px, p.x, x1, tt);
                const double fuze = p.kind == WeaponKind::Interceptor && !p.debris ? ProximityFuze : 0.0;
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
                for (const HitBox& b : e.combat->hitboxes)
                {
                    const double c[3] = { b.center[0] * sc[0], b.center[1] * sc[1], b.center[2] * sc[2] };
                    double hb[3] = { b.half[0] * std::fabs(sc[0]) + fuze, b.half[1] * std::fabs(sc[1]) + fuze, b.half[2] * std::fabs(sc[2]) + fuze };
                    double s = 0.0; int face = 0;
                    if (Ballistics::SegmentBox(q0, q1, c, hb, s, face) && s < hitT) { hitT = s; hitAny = true; }
                }
                if (!hitAny) continue;
                p.alive = false;
                double at[3];
                for (int k = 0; k < 3; ++k) at[k] = p.px[k] + hitT * (p.x[k] - p.px[k]);
                // Kinetik enerji (göreli): E = ½ m |v_göreli|².
                const double energy = 0.5 * p.mass * Dot(vrel, vrel);
                // Momentum aktarımı (tam esnek olmayan; mermi kütlesi araca eklenmez — kraterden ejekta olarak ayrıldığı
                // varsayılır ve ejektanın momentumu ihmal edilir: aktarılan momentum m v_göreli).
                if (Movable(e))
                    for (int k = 0; k < 3; ++k) e.rigidBody->velocity[k] += p.mass * vrel[k] / Mass(e);
                const float col[3] = { 1.0f, 0.85f, 0.6f };
                // Çarpma parlaması (hiper hızlı çarpmanın ışık darbesi): ışıklılık enerjiyle ölçeklenir.
                Emit(scene, at, tv, 0.3 + 0.002 * std::sqrt(energy), 3.0e5, col, 0.12, t, 1, 0.0);
                Damage(scene, e, energy, p.owner, p.kind, p.debris, at, t);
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
        c.hull -= energy;
        c.lastHitBy = source;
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
        Destroy(scene, target, source, time);
    }

    void CombatSystem::Destroy(Scene& scene, Entity& target, EntityId source, double time, double extraMass)
    {
        if (!target.combat || target.combat->destroyed) return;
        CombatComponent& c = *target.combat;
        c.destroyed = true;
        c.disabled = true;
        c.hull = 0.0;
        Event ev; ev.type = EventType::Destroyed; ev.target = target.id; ev.source = source; ev.time = time;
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
            p.life = 1e30;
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
            for (int k = 0; k < 3; ++k) p.spin[k] = float((m_rng.Uniform() - 0.5) * 360.0);
            if (f.lc >= DebrisVisualMinLc && visuals < MaxDebrisVisuals) { p.wantsVisual = true; ++visuals; }
            Spawn(p);
        }
        // Patlama: sıcak parçacık bulutu ve ışık darbesi (görsel; kızgın metal kıvılcımları ~2000 K).
        const float flash[3] = { 1.0f, 0.82f, 0.55f };
        const double r = std::max(1.0, BoundingRadius(target));
        Emit(scene, x, v, 1.5 * r, 4.0e5, flash, 0.35, time, 1, 0.0);
        float spark[3];
        const double L = BlackbodyLuminance(2000.0);
        BlackbodyColor(2000.0, 1.0, spark);
        Emit(scene, x, v, 0.08, L, spark, 1.6, time, 60, 60.0);
        // Varlık devre dışı: fizik, araç denetimi ve çizim onu atlar.
        target.active = false;
    }

    void CombatSystem::EndFrame(Scene& scene, double time, float)
    {
        // Büyük enkaz parçalarının çizim varlıkları (fizik dışı: konumu deneme parçacığından gelir).
        for (Projectile& p : m_projectiles)
        {
            if (p.debris && p.wantsVisual && p.visual == InvalidEntity && p.alive)
            {
                Entity& e = scene.CreateEntity("Enkaz " + std::to_string(++m_visualCounter));
                MeshRendererComponent mr;
                mr.mesh = "Cube";
                mr.material.baseColor[0] = 0.55f; mr.material.baseColor[1] = 0.55f; mr.material.baseColor[2] = 0.58f;
                mr.material.metallic = 0.6f;
                mr.material.roughness = 0.55f;
                e.meshRenderer = mr;
                // Ortalama kesit alanı A = 0,556945 Lc^2,0047 olan kutu: boyutlar Lc × Lc × (A/Lc)·… ; görsel için Lc kenarlı
                // yassı levha (parçaların çoğu levha biçimlidir, Johnson 2001).
                const float s = float(p.lc);
                e.transform.scale = { s, s * 0.35f, s * 0.8f };
                p.visual = e.id;
                p.wantsVisual = false;
            }
            if (p.visual != InvalidEntity)
            {
                if (Entity* e = scene.Find(p.visual))
                {
                    if (!p.alive) { e->active = false; continue; }
                    e->transform.position = { p.x[0], p.x[1], p.x[2] };
                    const double age = time - p.born;
                    e->transform.rotationDeg = { float(std::fmod(p.spin[0] * age, 360.0)), float(std::fmod(p.spin[1] * age, 360.0)), float(std::fmod(p.spin[2] * age, 360.0)) };
                }
            }
        }
        // İzli mermi (tracer): kendi oksitleyicisiyle yanan piroteknik iz boşlukta da yanar; ışık şiddeti ~2·10⁴ cd
        // (yaklaşık 5 mm yarıçaplı akkor nokta). Her kare kısa ömürlü bir parlama, merminin yayılmış konumunda.
        const float tracer[3] = { 1.0f, 0.55f, 0.25f };
        const float netCol[3] = { 0.6f, 0.9f, 1.0f };
        for (const Projectile& p : m_projectiles)
        {
            if (!p.alive || p.debris) continue;
            if (p.kind == WeaponKind::Kinetic) Emit(scene, p.x, p.v, 0.06, 2.0e4 / (Pi * 0.06 * 0.06), tracer, 0.05, time, 1, 0.0);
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
        if (w.kind == WeaponKind::Laser || w.kind == WeaponKind::Interceptor || w.muzzleSpeed <= 0.0)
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
        if (c.weapons.empty()) { out.weapon = -1; return; }
        const int i = std::clamp(c.selected, 0, int(c.weapons.size()) - 1);
        out.weapon = i;
        out.weaponKind = int(c.weapons[i].kind);
        const WeaponState* s = i < int(c.states.size()) ? &c.states[i] : nullptr;
        out.ammo = s ? s->ammo : c.weapons[i].ammo;
        out.weaponReady = s ? s->ready : 0.0;
        if (c.weapons[i].kind == WeaponKind::Laser && s)
        {
            out.laserTemperature = s->temperature;
            out.laserTemperatureLimit = c.weapons[i].temperatureLimit;
        }
        out.hasLead = false;
        const Entity* t = scene.Find(TargetOf(e.id));
        if (t && t->active && m_physics)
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
