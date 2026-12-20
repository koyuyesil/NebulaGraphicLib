#include "ExhaustEffects.h"

#include "../Physics/CelestialFrame.h"
#include "../Physics/StandardAtmosphere.h"
#include "../Scene/Scene.h"

#include <algorithm>
#include <cmath>

namespace Nebula::ExhaustEffects
{
    namespace
    {
        constexpr double SeaDensity = 1.225;          // kg/m³ (ABD standart atmosferi, deniz seviyesi)
        constexpr double ExitPressure = 60000.0;      // Pa: katı yakıtlı motor ağız basıncı (varsayım, RSRM ~0,6 atm)
        constexpr double ExhaustSpeed = 2600.0;       // m/s: egzoz hızı (Isp 269 s × g₀ ≈ 2640)

        Entity* FindNamed(Scene& scene, const std::string& name)
        {
            for (Entity& e : scene.Entities()) if (e.name == name) return &e;
            return nullptr;
        }
        void Mul(const double M[9], const float v[3], double out[3])
        {
            for (int r = 0; r < 3; ++r) out[r] = M[r * 3] * v[0] + M[r * 3 + 1] * v[1] + M[r * 3 + 2] * v[2];
        }
        void Mul(const double M[9], const double v[3], double out[3])
        {
            for (int r = 0; r < 3; ++r) out[r] = M[r * 3] * v[0] + M[r * 3 + 1] * v[1] + M[r * 3 + 2] * v[2];
        }
        double Norm(const double v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
        uint64_t KeyOf(EntityId id, int sub) { return (uint64_t(id) << 8) ^ uint64_t(sub); }

        // Birim vektöre dik iki birim vektör.
        void Basis(const double n[3], double a[3], double b[3])
        {
            const double t[3] = { std::fabs(n[0]) < 0.9 ? 1.0 : 0.0, std::fabs(n[0]) < 0.9 ? 0.0 : 1.0, 0.0 };
            a[0] = n[1] * t[2] - n[2] * t[1]; a[1] = n[2] * t[0] - n[0] * t[2]; a[2] = n[0] * t[1] - n[1] * t[0];
            const double l = Norm(a);
            for (int k = 0; k < 3; ++k) a[k] /= l;
            b[0] = n[1] * a[2] - n[2] * a[1]; b[1] = n[2] * a[0] - n[0] * a[2]; b[2] = n[0] * a[1] - n[1] * a[0];
        }

        // Hava (yoğunluk, basınç, havanın sahne hızı) ve yerden yukarı yönü.
        struct Air { bool valid = false; double density = 0, pressure = 0, altitude = 0, wind[3] = { 0, 0, 0 }, up[3] = { 0, 1, 0 }; };
        Air AirAt(const Scene& scene, const Entity& e, double time)
        {
            Air out;
            const AirData a = Aerodynamics::Air(scene, e, time);
            if (!a.valid || a.density <= 0.0) return out;
            out.valid = true;
            out.density = a.density;
            out.pressure = a.pressure;
            out.altitude = a.altitude;
            const double* v = e.rigidBody ? e.rigidBody->velocity : nullptr;
            for (int k = 0; k < 3; ++k) out.wind[k] = (v ? v[k] : 0.0) - a.airVelocity[k];
            if (const Entity* c = CelestialFrame::FindCenter(scene))
            {
                const double r[3] = { e.transform.position.x - c->transform.position.x, e.transform.position.y - c->transform.position.y,
                    e.transform.position.z - c->transform.position.z };
                const double n = Norm(r);
                if (n > 0.0) for (int k = 0; k < 3; ++k) out.up[k] = r[k] / n;
            }
            return out;
        }

        // Motorun kütle debisi (kg/s, tam gaz): itici varlığın adı bir katınsa katın, aracın kendisiyse aracın motoru.
        double MassFlow(Scene& scene, const std::string& name)
        {
            constexpr double G0 = 9.80665;
            for (const Entity& e : scene.Entities())
            {
                if (!e.vehicle) continue;
                const VehicleSpec& spec = e.vehicle->spec;
                if (e.name == name && spec.isp > 0.0) return spec.thrust / (spec.isp * G0);
                for (const StageSpec& st : spec.stages)
                    if (st.entity == name && st.isp > 0.0) return st.thrust / (st.isp * G0);
            }
            return 0.0;
        }

        // İtki kesilince jet sütunundaki gaz havada kalır: her nokta (ağız + C s) havaya göre C (1 − s)/τ_p hızıyla (çıkış
        // hızından durmaya doğrusal) τ_p içinde izin ucuna (ağız + C) akar ve orada incelir; sütun bir anda kaybolmaz.
        void JetRelease(ParticleSystem& ps, ParticleSystem::Emitter& em, double time)
        {
            ParticleSystem::Emitter::Jet& jet = em.jet;
            if (!jet.valid) return;
            jet.valid = false;
            const double len = Norm(jet.axis);
            const int n = std::clamp(int(len / std::max(0.4 * (jet.r0 + 0.5 * jet.spread), 1.0)), 4, 200);
            for (int i = 0; i < n; ++i)
            {
                const double s = (i + 0.5) / n;
                const double r = jet.r0 + jet.spread * s;
                const double u = ExhaustSpeed * (1.0 - 0.5 * s);
                Particle p;
                for (int k = 0; k < 3; ++k)
                {
                    p.position[k] = jet.nozzle[k] + jet.axis[k] * s;
                    p.velocity[k] = float(jet.axis[k] * (1.0 - s) / jet.tau);
                    p.air[k] = float(jet.wind[k]);
                }
                p.birth = time;
                p.tau = float(jet.tau);
                p.radius = float(r);
                p.diffusion = 0.0f;
                p.opticalDepth = float(std::min(2.0 * 760.0 * (jet.flow / u) / (3.14159265358979323846 * r), 400.0));
                p.color[0] = 0.95f; p.color[1] = 0.94f; p.color[2] = 0.92f;
                p.life = float(4.0 * jet.tau + 0.5);   // durup ize karışana dek; son çeyrekte solar
                ps.Emit(p);
            }
        }

        void Smoke(Scene& scene, Entity& flame, double time, double h)
        {
            ThrusterComponent& t = *flame.thruster;
            ParticleSystem& ps = scene.particles;
            Entity* owner = FindNamed(scene, t.vehicle);
            ParticleSystem::Emitter& em = ps.EmitterFor(KeyOf(flame.id, 0));
            if (!owner || t.level < 0.05f) { JetRelease(ps, em, time); em.started = false; return; }
            const Air air = AirAt(scene, *owner, time);
            if (!air.valid || air.density < 1e-6) { JetRelease(ps, em, time); em.started = false; return; }
            double M[9];
            RotationMatrix(owner->transform, M);
            double mount[3], dir[3];
            Mul(M, t.mount, mount);
            Mul(M, t.direction, dir);
            const double dn = Norm(dir);
            for (double& c : dir) c /= dn;
            const double nozzle[3] = { owner->transform.position.x + mount[0], owner->transform.position.y + mount[1], owner->transform.position.z + mount[2] };

            const double expansion = std::clamp(std::sqrt(ExitPressure / std::max(air.pressure, 1.0)), 1.0, 40.0);
            const double r0 = t.radius * 3.0 * expansion;   // Gauss bulutunun 3σ yarıçapı: jet çapı ≈ 2σ
            // Duman yoğunluğu: katı parçacık (Al₂O₃) debisi ṁ_s = smoke × ṁ; izin birim boyundaki kütle λ = ṁ_s / |v_hava|.
            // Kütle sönüm katsayısı κ = 3 Q / (2 ρ_p d) (Mie, büyük parçacık sınırı Q ≈ 2; Bohren & Huffman 1983 §4.4),
            // d ≈ 2 µm, ρ_p = 3950 kg/m³ → κ ≈ 760 m²/kg. Silindir izin ekseninden geçen optik kalınlık τ = 2 κ λ / (π r).
            const double solidFlow = t.smoke * MassFlow(scene, t.vehicle) * t.level;
            double vrel[3];
            {
                const double* vo = owner->rigidBody ? owner->rigidBody->velocity : nullptr;
                for (int k = 0; k < 3; ++k) vrel[k] = (vo ? vo[k] : 0.0) - air.wind[k];
            }
            const double lambda = solidFlow / std::max(Norm(vrel), 20.0);
            const double thin = std::sqrt(SeaDensity / air.density);
            const double tau = std::min(0.05 * thin, 1.0);
            // Yayınım: troposferde türbülanslı karışım; stratosfer kararlı tabakalıdır, iz dağılmadan uzun süre kalır
            // (yüksekteki genişleme yayınımdan değil jetin basınç genişlemesinden: r₀).
            const double K = 6.0;
            // Jet: egzoz havaya göre ~u_e ile çıkar, τ gevşeme süresinde durur; durma uzaklığı L = u_e τ. Türbülanslı
            // yuvarlak jet yarı genişliği eksen boyunca doğrusal büyür, dr/dx ≈ 0,094 (Pope, "Turbulent Flows" §5.1).
            constexpr double Spread = 0.094;
            if (!em.hasGround) { for (int k = 0; k < 3; ++k) em.ground[k] = nozzle[k]; em.hasGround = true; }
            double rise = 0.0;
            for (int k = 0; k < 3; ++k) rise += (nozzle[k] - em.ground[k]) * air.up[k];
            double L = ExhaustSpeed * tau;
            double downward = 0.0;   // jetin yere doğru bileşeni (dikey kalkışta ~1)
            for (int k = 0; k < 3; ++k) downward -= dir[k] * air.up[k];
            if (downward > 0.2) L = std::min(L, std::max(rise, 0.0) / downward);   // jet yere çarpar: yer bulutu
            const double rTrail = r0 + Spread * L;
            const double spacing = std::max(0.4 * rTrail, 1.0);
            double a[3], b[3];
            Basis(dir, a, b);
            // İz: gaz ağızdan havaya göre v₀ = v_araç + u_e d̂ hızıyla çıkar, τ_p gevşeme süresinde durur; durma noktası ağızdan
            // C = v₀ τ_p uzakta (yüksek hızda araç hızı gazı öne taşır: 50 km'de C ≈ 0,9 km, u_e τ ≈ 2,6 km değil). Kalıcı iz
            // parçacıkları doğrudan C'ye bırakılır (havaya göre hızsız); ağızdan C'ye uzanan jet sütunu kısa ömürlü parçacıklarla
            // çizilir. İtki kesilince sütun silinmez: gazı τ_p içinde izin ucuna akar (JetRelease). Yere çarpan jette τ_p kısalır.
            const double tauP = std::max(L / ExhaustSpeed, 1e-3);
            double C[3];
            for (int k = 0; k < 3; ++k) C[k] = (vrel[k] + ExhaustSpeed * dir[k]) * tauP;
            const double lenC = Norm(C);
            if (!em.started) { for (int k = 0; k < 3; ++k) em.last[k] = nozzle[k]; em.started = true; em.carry = 0.0; }
            double path[3] = { nozzle[0] - em.last[0], nozzle[1] - em.last[1], nozzle[2] - em.last[2] };
            for (int k = 0; k < 3; ++k) path[k] -= air.wind[k] * h;   // duman havayla gider: ağzın havaya göre yer değiştirmesi
            const double len = Norm(path);
            int count = int((len + em.carry) / spacing);
            em.carry = std::fmod(len + em.carry, spacing);
            count = std::min(count, 400);
            const double tauTrail = std::min(2.0 * 760.0 * lambda / (3.14159265358979323846 * rTrail), 400.0);
            for (int i = 0; i < count; ++i)
            {
                const double f = count > 1 ? double(i + 1) / count : 1.0;
                Particle p;
                for (int k = 0; k < 3; ++k)
                {
                    p.position[k] = nozzle[k] - path[k] * (1.0 - f) + C[k] + (ps.Random() - 0.5) * 0.3 * rTrail * (a[k] + b[k]);
                    p.velocity[k] = 0.0f;
                    p.air[k] = float(air.wind[k]);
                }
                p.birth = time - h * (1.0 - f);
                p.tau = 1.0f;
                p.radius = float(rTrail * (0.85 + 0.3 * ps.Random()));
                p.diffusion = float(K * (0.7 + 0.6 * ps.Random()));
                p.opticalDepth = float(tauTrail);
                const float g = float(0.92 + 0.06 * ps.Random());   // Al₂O₃ dumanı: yüksek yansıtma
                p.color[0] = g; p.color[1] = g; p.color[2] = g * 0.98f;
                // Ömür: optik kalınlık 0,02'ye inene dek (r² = r₀² τ₀ / 0,02). Rüzgâr yokken iz yalnız yayınımla incelir; katı
                // yakıt izleri onlarca dakika görünür kalır: üst sınır 1 saat (parçacık bütçesi için).
                p.life = float(std::min((double(p.radius) * p.radius * (p.opticalDepth / 0.02 - 1.0)) / (4.0 * std::max(p.diffusion, 1e-3f)), 3600.0));
                ps.Emit(p);
            }
            for (int k = 0; k < 3; ++k) em.last[k] = nozzle[k];
            // Jet sütunu (ağızdan C'ye): kararlı akış, eksen boyunca rastgele yerlerde kısa ömürlü parçacıklarla (Monte Carlo
            // örneklemesi). Kesitteki kütle λ = ṁ_s / u, jet hızı sütun sonuna doğru yarıya iner; yarıçap r₀ + 0,094 L s.
            // Jet görünümü (PlumeRenderer) açıksa lüleye yakın ışıyan bölge (Al₂O₃ bulutu ışıyan/soğuran ortam olarak) orada
            // çizilir; duman sütunu ışıma sönümünün 1,5 katı ötesinden başlar (aynı ortam iki kez çizilmesin).
            const double sMin = t.plume.enabled ? std::min(1.5 * double(t.length) * t.level / std::max(lenC, 1.0), 0.9) : 0.0;
            const int jets = int(std::ceil(h * 240.0 * (1.0 - sMin)));
            for (int i = 0; i < jets && lenC > 1.0; ++i)
            {
                const double s = sMin + (1.0 - sMin) * ps.Random();
                const double r = r0 + Spread * L * s;
                const double u = ExhaustSpeed * (1.0 - 0.5 * s);
                Particle p;
                for (int k = 0; k < 3; ++k)
                {
                    p.position[k] = nozzle[k] + C[k] * s;
                    p.velocity[k] = 0.0f;
                    p.air[k] = float(air.wind[k]);
                }
                p.birth = time - h * ps.Random();
                p.tau = 1.0f;
                p.radius = float(r);
                p.diffusion = 0.0f;
                p.opticalDepth = float(std::min(2.0 * 760.0 * (solidFlow / u) / (3.14159265358979323846 * r), 400.0));
                p.color[0] = 0.95f; p.color[1] = 0.94f; p.color[2] = 0.92f;
                p.life = float(std::max(4.0 * h, 0.1));
                ps.Emit(p);
            }
            // Kesilme anında kullanılmak üzere sütunun son durumu.
            ParticleSystem::Emitter::Jet& jet = em.jet;
            jet.valid = lenC > 1.0;
            for (int k = 0; k < 3; ++k) { jet.nozzle[k] = nozzle[k]; jet.axis[k] = C[k]; jet.wind[k] = air.wind[k]; }
            jet.r0 = r0; jet.spread = Spread * L; jet.flow = solidFlow; jet.tau = tauP;
            // Yer bulutu: ilk ağız konumu yer referansıdır; ağız ondan 150 m yükselene dek çukurdan yanal buhar/duman.
            if (rise < 150.0 && rise > -5.0)
            {
                double ua[3], ub[3];
                Basis(air.up, ua, ub);
                const double strength = 1.0 - rise / 150.0;
                const int n = int(std::ceil(h * 90.0 * strength));
                for (int i = 0; i < n; ++i)
                {
                    Particle p;
                    const double ang = ps.Random() * 6.283185307179586;
                    const double sp = 40.0 + 60.0 * ps.Random();
                    for (int k = 0; k < 3; ++k)
                    {
                        p.position[k] = em.ground[k] + (ps.Random() - 0.5) * 10.0 * (ua[k] + ub[k]);
                        p.velocity[k] = float((std::cos(ang) * ua[k] + std::sin(ang) * ub[k]) * sp + air.up[k] * 15.0 * ps.Random());
                        p.air[k] = float(air.wind[k] - 0.0);
                    }
                    p.birth = time - h * ps.Random();
                    p.tau = 3.0f;
                    p.radius = float(12.0 + 10.0 * ps.Random());
                    p.diffusion = float(25.0 + 25.0 * ps.Random());
                    p.opticalDepth = 5.0f;
                    p.color[0] = 0.9f; p.color[1] = 0.9f; p.color[2] = 0.9f;
                    p.life = float(std::min((double(p.radius) * p.radius * (p.opticalDepth / 0.02 - 1.0)) / (4.0 * p.diffusion), 240.0));
                    ps.Emit(p);
                }
            }
        }

        void SeparationMotors(Scene& scene, Entity& vehicle, double time, double h)
        {
            ParticleSystem& ps = scene.particles;
            VehicleComponent& v = *vehicle.vehicle;
            for (const FreeStageState& fs : v.freeStages)
            {
                if (fs.burnLeft <= 0.0) continue;   // yanma bitti
                const StageSpec& st = v.spec.stages[fs.stage];
                Entity* s = FindNamed(scene, st.entity);
                if (!s || !s->rigidBody) continue;
                const Air air = AirAt(scene, *s, time);
                double wind[3] = { s->rigidBody->velocity[0], s->rigidBody->velocity[1], s->rigidBody->velocity[2] };
                if (air.valid) for (int k = 0; k < 3; ++k) wind[k] = air.wind[k];
                VehicleState tmp;
                for (int k = 0; k < 4; ++k) tmp.q[k] = fs.q[k];
                double R[9];
                VehicleDynamics::BodyToWorld(tmp, R);
                double ex[3];
                const double sd[3] = { -fs.sepDir[0], -fs.sepDir[1], -fs.sepDir[2] };   // egzoz itkinin tersine
                Mul(R, sd, ex);
                double a[3], b[3];
                Basis(ex, a, b);
                const double thin = air.valid ? std::sqrt(SeaDensity / air.density) : 1e3;
                const double ys[2] = { st.sepPoint + st.sepArm, st.sepPoint - st.sepArm };
                const int clusters = st.sepArm > 0.0 ? 2 : 1;
                const double perCluster = st.sepThrust / clusters;
                const double size = std::clamp(std::sqrt(perCluster / 2.0e5), 0.5, 3.0);   // küme ağız yarıçapı (m), itkiyle
                // Eksik genleşmiş jet: sınır yarıçapı ~ ağız × √(p_e/p_a) (ana izle aynı model).
                const double expansion = std::clamp(std::sqrt(ExitPressure / std::max(air.valid ? air.pressure : 1.0, 1.0)), 1.0, 40.0);
                const double r0 = size * 3.0 * expansion;
                // Kümenin katı parçacık akısı: ṁ = F/(Isp g₀), Al₂O₃ oranı ana SRB ile aynı (katı yakıt).
                constexpr double SepIsp = 250.0;            // s: küçük katı motor (varsayım)
                constexpr double SolidFraction = 0.3;
                const double solidFlow = SolidFraction * perCluster / (SepIsp * 9.80665);
                const double tau = std::min(0.05 * thin, 1.0);   // egzozun havaya göre durma süresi (ana izle aynı)
                const double L = ExhaustSpeed * 0.8 * tau;       // jet durma uzaklığı
                constexpr double Spread = 0.094;                  // yuvarlak jet yayılması (Pope §5.1)
                const double rStop = r0 + Spread * L;
                for (int c = 0; c < clusters; ++c)
                {
                    const double local[3] = { 0.0, ys[c], 0.0 };
                    double off[3];
                    Mul(R, local, off);
                    const double base[3] = { s->transform.position.x + off[0], s->transform.position.y + off[1], s->transform.position.z + off[2] };
                    // Alev: ağızdan durma noktasına dek ışıyan jet; kararlı akış, eksen boyunca rastgele yerlerde kısa ömürlü
                    // parçacıklarla (Monte Carlo). Işıyan Al₂O₃ damlacıkları gazın genleşmesine uymaz (iki fazlı akışta
                    // parçacık geri kalması, Sutton & Biblarz §3.5): alev çekirdeği jet yayılmasıyla büyür, r = r_a + 0,094x.
                    // Yüzey parlaklığı ışıyan sütun yoğunluğuyla (∝ λ/r) ve soğumayla (e^{−3x/ℓ}) düşer.
                    constexpr double GlowRate = 1500.0, GlowLife = 0.04;   // sık örnekleme: ayrık leke görünmesin
                    const double visible = std::max(std::min(L, 20.0 * size), 1.0);   // görünür alev boyu ~ ağız çapının 10 katı
                    const int ng = int(std::ceil(h * GlowRate));
                    for (int i = 0; i < ng; ++i)
                    {
                        const double x = visible * ps.Random();
                        Particle g;
                        g.kind = ParticleKind::Glow;
                        for (int k = 0; k < 3; ++k)
                        {
                            g.position[k] = base[k] + ex[k] * x;
                            g.velocity[k] = 0.0f;
                            g.air[k] = float(s->rigidBody->velocity[k]);   // alev motora bağlı
                        }
                        g.birth = time - h * ps.Random();
                        g.tau = 1.0f;
                        const double r = size + Spread * x;
                        g.radius = float(r);
                        g.diffusion = 0.0f;
                        g.life = float(GlowLife);
                        g.decay = float(GlowLife);
                        // ~2400 K gri cisim alevi: güneşli beyaz yüzeyin ~30-60 katı (B(2400 K)·ε ≈ 1e6 cd/m², güneşli beyaz
                        // ≈ 3e4 cd/m²). Toplamalı karışımda üst üste binen parçacık sayısına (birim boydaki sayı × çap) bölünür.
                        const double overlap = std::max(1.0, GlowRate * GlowLife * 2.0 * r / visible);
                        const float I = float(60.0 * std::exp(-3.0 * x / visible) * (size / r) / overlap);
                        g.color[0] = I; g.color[1] = I * 0.63f; g.color[2] = I * 0.30f;
                        ps.Emit(g);
                    }
                    if (!air.valid || air.density < 1e-7) continue;
                    // Duman: jetin durduğu yerde havaya bırakılır, sonra havayla sürüklenip yayılır. Her parçacık bu adımda
                    // çıkan katı kütlenin payını taşır: m = ṁ_s h / n; Gauss bulut (σ = r/√12) merkez sütunu
                    // τ₀ = 6κm/(π r²) (Bohren & Huffman sönümü, κ ≈ 760 m²/kg).
                    const int n = int(std::ceil(h * 60.0));
                    const double m = solidFlow * h / n;
                    for (int i = 0; i < n; ++i)
                    {
                        Particle p;
                        const double x = L * (0.3 + 0.7 * ps.Random());
                        for (int k = 0; k < 3; ++k)
                        {
                            p.position[k] = base[k] + ex[k] * x + (ps.Random() - 0.5) * 0.4 * rStop * (a[k] + b[k]);
                            p.velocity[k] = 0.0f;
                            p.air[k] = float(wind[k]);
                        }
                        p.birth = time - h * ps.Random();
                        p.tau = 1.0f;
                        p.radius = float(rStop * (0.7 + 0.6 * ps.Random()));
                        p.diffusion = float(std::min(6.0 * thin, 300.0));
                        p.opticalDepth = float(std::min(6.0 * 760.0 * m / (3.14159265358979323846 * p.radius * p.radius), 400.0));
                        const float gr = float(0.82 + 0.08 * ps.Random());
                        p.color[0] = gr; p.color[1] = gr * 0.97f; p.color[2] = gr * 0.93f;
                        p.life = float(std::min((double(p.radius) * p.radius * (p.opticalDepth / 0.02 - 1.0)) / (4.0 * std::max(p.diffusion, 1e-3f)), 300.0));
                        if (p.life > 0.0f) ps.Emit(p);
                    }
                }
            }
        }
    }

    void Step(Scene& scene, double time, double h)
    {
        for (Entity& e : scene.Entities())
        {
            if (!e.active) continue;
            if (e.thruster && e.thruster->smoke > 0.0f) Smoke(scene, e, time, h);
            if (e.vehicle && !e.vehicle->freeStages.empty()) SeparationMotors(scene, e, time, h);
        }
        scene.particles.Update(time);
    }
}
