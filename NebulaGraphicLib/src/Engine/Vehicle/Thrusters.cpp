#include "Thrusters.h"

#include "../Physics/CelestialFrame.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace Thrusters
    {
        namespace
        {
            void Unit(const float in[3], double out[3])
            {
                const double l = std::sqrt(double(in[0]) * in[0] + double(in[1]) * in[1] + double(in[2]) * in[2]);
                for (int k = 0; k < 3; ++k) out[k] = l > 0.0 ? in[k] / l : (k == 1 ? -1.0 : 0.0);
            }
            const Entity* FindNamed(const Scene& scene, const std::string& name)
            {
                for (const Entity& e : scene.Entities())
                    if (e.active && e.name == name) return &e;
                return nullptr;
            }
        }

        void Allocate(const std::vector<const ThrusterComponent*>& thrusters, const double translate[3], const double rotate[3],
            std::vector<float>& levels)
        {
            const size_t n = thrusters.size();
            levels.assign(n, 0.0f);
            double command = 0.0;
            for (int k = 0; k < 3; ++k) command = std::max({ command, std::fabs(translate[k]), std::fabs(rotate[k]) });
            if (n == 0 || command < 1e-6) return;
            // Etki matrisinin sütunları (6 × n).
            std::vector<double> B(6 * n);
            double arm = 0.0;
            // Moment kolu kütle merkezine göre: mᵢ = mountᵢ − pivotᵢ.
            auto lever = [](const ThrusterComponent* t, double m[3]) {
                for (int k = 0; k < 3; ++k) m[k] = double(t->mount[k]) - double(t->pivot[k]);
            };
            for (const ThrusterComponent* t : thrusters)
            {
                double m[3];
                lever(t, m);
                arm += std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
            }
            arm = std::max(arm / double(n), 1e-6);
            for (size_t i = 0; i < n; ++i)
            {
                double d[3];
                Unit(thrusters[i]->direction, d);
                const double f[3] = { -d[0], -d[1], -d[2] };
                double m[3];
                lever(thrusters[i], m);
                const double tau[3] = { m[1] * f[2] - m[2] * f[1], m[2] * f[0] - m[0] * f[2], m[0] * f[1] - m[1] * f[0] };
                for (int k = 0; k < 3; ++k) { B[6 * i + k] = f[k]; B[6 * i + 3 + k] = tau[k] / arm; }
            }
            const double w[6] = { translate[0], translate[1], translate[2], rotate[0], rotate[1], rotate[2] };
            // Karesel program: ½ xᵀ Q x − cᵀ x, Q = BᵀB + λI, c = Bᵀw, x ≥ 0.
            constexpr double Lambda = 1e-6;
            std::vector<double> Q(n * n), c(n), x(n, 0.0);
            for (size_t i = 0; i < n; ++i)
            {
                for (size_t j = 0; j < n; ++j)
                {
                    double s = 0.0;
                    for (int k = 0; k < 6; ++k) s += B[6 * i + k] * B[6 * j + k];
                    Q[i * n + j] = s + (i == j ? Lambda : 0.0);
                }
                double s = 0.0;
                for (int k = 0; k < 6; ++k) s += B[6 * i + k] * w[k];
                c[i] = s;
            }
            // Etkin küme yöntemi (Lawson & Hanson, "Solving Least Squares Problems", 1974, böl. 23, NNLS): serbest küme P
            // üzerinde Q_P z = c_P kesin çözülür; negatif bileşen çıkarsa x'ten z'ye doğru olurluk sınırına kadar gidilir.
            std::vector<char> passive(n, 0);
            auto solvePassive = [&](std::vector<double>& z) {
                std::vector<size_t> idx;
                for (size_t i = 0; i < n; ++i) if (passive[i]) idx.push_back(i);
                const size_t p = idx.size();
                std::vector<double> M(p * (p + 1));
                for (size_t a = 0; a < p; ++a)
                {
                    for (size_t b = 0; b < p; ++b) M[a * (p + 1) + b] = Q[idx[a] * n + idx[b]];
                    M[a * (p + 1) + p] = c[idx[a]];
                }
                // Gauss yok etmesi (Q simetrik pozitif tanımlı: pivotsuz kararlı; yine de kısmi pivot).
                for (size_t col = 0; col < p; ++col)
                {
                    size_t piv = col;
                    for (size_t r = col + 1; r < p; ++r) if (std::fabs(M[r * (p + 1) + col]) > std::fabs(M[piv * (p + 1) + col])) piv = r;
                    if (piv != col) for (size_t k = 0; k <= p; ++k) std::swap(M[col * (p + 1) + k], M[piv * (p + 1) + k]);
                    for (size_t r = col + 1; r < p; ++r)
                    {
                        const double f = M[r * (p + 1) + col] / M[col * (p + 1) + col];
                        for (size_t k = col; k <= p; ++k) M[r * (p + 1) + k] -= f * M[col * (p + 1) + k];
                    }
                }
                std::vector<double> sol(p);
                for (size_t r = p; r-- > 0;)
                {
                    double s = M[r * (p + 1) + p];
                    for (size_t k = r + 1; k < p; ++k) s -= M[r * (p + 1) + k] * sol[k];
                    sol[r] = s / M[r * (p + 1) + r];
                }
                z.assign(n, 0.0);
                for (size_t a = 0; a < p; ++a) z[idx[a]] = sol[a];
            };
            for (size_t outer = 0; outer < 3 * n; ++outer)
            {
                // Eğim g = c − Q x (amaç fonksiyonunun eksi eğimi); sıfır kümesinde en büyük pozitif bileşen serbestleşir.
                size_t best = n;
                double gBest = 1e-12;
                for (size_t i = 0; i < n; ++i)
                {
                    if (passive[i]) continue;
                    double g = c[i];
                    for (size_t j = 0; j < n; ++j) g -= Q[i * n + j] * x[j];
                    if (g > gBest) { gBest = g; best = i; }
                }
                if (best == n) break;
                passive[best] = 1;
                for (size_t inner = 0; inner < 3 * n; ++inner)
                {
                    std::vector<double> z;
                    solvePassive(z);
                    bool feasible = true;
                    for (size_t i = 0; i < n; ++i) if (passive[i] && z[i] <= 0.0) feasible = false;
                    if (feasible) { x = z; break; }
                    double alpha = 1.0;
                    for (size_t i = 0; i < n; ++i)
                        if (passive[i] && z[i] <= 0.0) alpha = std::min(alpha, x[i] / (x[i] - z[i]));
                    for (size_t i = 0; i < n; ++i) x[i] += alpha * (z[i] - x[i]);
                    for (size_t i = 0; i < n; ++i) if (passive[i] && x[i] <= 1e-12) { passive[i] = 0; x[i] = 0.0; }
                }
            }
            double largest = 0.0;
            for (double v : x) largest = std::max(largest, v);
            if (largest <= 1e-9) return;
            for (size_t i = 0; i < n; ++i)
            {
                const double level = x[i] / largest * command;
                levels[i] = level < 1e-6 ? 0.0f : float(std::min(level, 1.0));
            }
        }

        void Select(Scene& scene, const std::string& vehicle, const double translate[3], const double rotate[3])
        {
            std::vector<const ThrusterComponent*> jets;
            std::vector<Entity*> owners;
            for (Entity& e : scene.Entities())
                if (e.thruster && e.thruster->group == 0 && e.thruster->vehicle == vehicle) { jets.push_back(&*e.thruster); owners.push_back(&e); }
            std::vector<float> levels;
            Allocate(jets, translate, rotate, levels);
            for (size_t i = 0; i < owners.size(); ++i) owners[i]->thruster->level = levels[i];
        }

        void SetGroupLevel(Scene& scene, const std::string& vehicle, int group, float level)
        {
            for (Entity& e : scene.Entities())
                if (e.thruster && e.thruster->group == group && e.thruster->vehicle == vehicle)
                    e.thruster->level = std::clamp(level, 0.0f, 1.0f);
        }

        void Update(Scene& scene, double time)
        {
            int index = 0;
            for (Entity& e : scene.Entities())
            {
                if (!e.thruster || !e.meshRenderer) continue;
                const ThrusterComponent& t = *e.thruster;
                const Entity* v = FindNamed(scene, t.vehicle);
                const bool on = v && t.level > 0.01f;
                e.meshRenderer->visible = on;
                ++index;
                if (!on) continue;
                double M[9];
                RotationMatrix(v->transform, M);
                double y[3];
                Unit(t.direction, y);
                // Koninin yerel eksenleri gövdede: Y = egzoz yönü, X ona dik herhangi bir birim vektör, Z = X × Y.
                const double a[3] = { std::fabs(y[0]) < 0.9 ? 1.0 : 0.0, std::fabs(y[0]) < 0.9 ? 0.0 : 1.0, 0.0 };
                const double dot = a[0] * y[0] + a[1] * y[1] + a[2] * y[2];
                double x[3] = { a[0] - dot * y[0], a[1] - dot * y[1], a[2] - dot * y[2] };
                const double xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
                for (double& c : x) c /= xl;
                const double z[3] = { x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0] };
                auto toWorld = [&](const double b[3], double w[3]) {
                    for (int r = 0; r < 3; ++r) w[r] = M[r * 3 + 0] * b[0] + M[r * 3 + 1] * b[1] + M[r * 3 + 2] * b[2];
                };
                double wx[3], wy[3], wz[3];
                toWorld(x, wx); toWorld(y, wy); toWorld(z, wz);
                const double flicker = 0.92 + 0.08 * std::sin(40.0 * time + 2.39996 * index);   // altın açı: iticiler aynı fazda değil
                const double length = t.minLength + (t.length - t.minLength) * t.level * flicker;
                const double c[3] = { t.mount[0] + y[0] * 0.5 * length, t.mount[1] + y[1] * 0.5 * length, t.mount[2] + y[2] * 0.5 * length };
                double cw[3];
                toWorld(c, cw);
                e.transform.position = Geometry::DVec3{ v->transform.position.x + cw[0], v->transform.position.y + cw[1], v->transform.position.z + cw[2] };
                e.transform.rotationDeg = CelestialFrame::EulerFromColumns(wx, wy, wz);
                // Koni primitifi: yükseklik 2, taban yarıçapı 1.
                e.transform.scale = Geometry::Vec3{ t.radius, float(0.5 * length), t.radius };
            }
        }
    }
}
