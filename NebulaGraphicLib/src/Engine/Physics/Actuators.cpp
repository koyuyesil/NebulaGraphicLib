#include "Actuators.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Nebula
{
    namespace Actuators
    {
        void Effect(const Actuator& a, double c[6])
        {
            const double l = std::sqrt(a.direction[0] * a.direction[0] + a.direction[1] * a.direction[1] + a.direction[2] * a.direction[2]);
            double f[3];
            for (int k = 0; k < 3; ++k) f[k] = l > 0.0 ? a.direction[k] / l * a.maxForce : 0.0;
            const double* r = a.position;
            c[0] = f[0]; c[1] = f[1]; c[2] = f[2];
            c[3] = r[1] * f[2] - r[2] * f[1] + a.reactionTorque * f[0];
            c[4] = r[2] * f[0] - r[0] * f[2] + a.reactionTorque * f[1];
            c[5] = r[0] * f[1] - r[1] * f[0] + a.reactionTorque * f[2];
        }

        Wrench Evaluate(const std::vector<Actuator>& actuators, const std::vector<float>& levels)
        {
            Wrench w;
            const size_t n = std::min(actuators.size(), levels.size());
            for (size_t i = 0; i < n; ++i)
            {
                if (levels[i] <= 0.0f) continue;
                double c[6];
                Effect(actuators[i], c);
                for (int k = 0; k < 3; ++k) { w.force[k] += levels[i] * c[k]; w.torque[k] += levels[i] * c[3 + k]; }
            }
            return w;
        }

        double MassFlow(const std::vector<Actuator>& actuators, const std::vector<float>& levels)
        {
            double m = 0.0;
            const size_t n = std::min(actuators.size(), levels.size());
            for (size_t i = 0; i < n; ++i)
                if (levels[i] > 0.0f && actuators[i].isp > 0.0) m += levels[i] * actuators[i].maxForce / (actuators[i].isp * G0);
            return m;
        }

        void SolveNonNegative(const std::vector<double>& B, size_t rows, const double* w, std::vector<double>& x)
        {
            const size_t n = rows ? B.size() / rows : 0;
            x.assign(n, 0.0);
            if (n == 0) return;
            // Karesel program: ½ xᵀ Q x − cᵀ x, Q = BᵀB + λI, c = Bᵀw, x ≥ 0. λ küçük: eş çözümler arasında en küçük normlu
            // olanı seçer, serbest kümedeki doğrusal sistemi tekil olmaktan korur.
            constexpr double Lambda = 1e-9;
            std::vector<double> Q(n * n), c(n);
            for (size_t i = 0; i < n; ++i)
            {
                for (size_t j = 0; j < n; ++j)
                {
                    double s = 0.0;
                    for (size_t k = 0; k < rows; ++k) s += B[k * n + i] * B[k * n + j];
                    Q[i * n + j] = s + (i == j ? Lambda : 0.0);
                }
                double s = 0.0;
                for (size_t k = 0; k < rows; ++k) s += B[k * n + i] * w[k];
                c[i] = s;
            }
            // Etkin küme yöntemi (Lawson & Hanson 1974, böl. 23): serbest küme P üzerinde Q_P z = c_P kesin çözülür; negatif
            // bileşen çıkarsa x'ten z'ye doğru olurluk sınırına kadar gidilir.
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
                // Gauss yok etmesi, kısmi pivot.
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
                // Eğim g = c − Q x; sıfır kümesinde en büyük pozitif bileşen serbestleşir.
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
        }

        namespace
        {
            void Rotate(const double v[3], const double k[3], double angle, double out[3])
            {
                // Rodrigues: v cos θ + (k × v) sin θ + k (k·v)(1 − cos θ)
                const double c = std::cos(angle), s = std::sin(angle), kv = k[0] * v[0] + k[1] * v[1] + k[2] * v[2];
                const double kx[3] = { k[1] * v[2] - k[2] * v[1], k[2] * v[0] - k[0] * v[2], k[0] * v[1] - k[1] * v[0] };
                for (int i = 0; i < 3; ++i) out[i] = v[i] * c + kx[i] * s + k[i] * kv * (1.0 - c);
            }
            void Cross(const double a[3], const double b[3], double o[3])
            {
                o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
            }
            // Etki matrisi B (3 × 2n, satır öncelikli): açının tork türevi.
            void GimbalMatrix(const std::vector<GimbalEngine>& engines, std::vector<double>& B)
            {
                const size_t m = 2 * engines.size();
                B.assign(3 * m, 0.0);
                for (size_t i = 0; i < engines.size(); ++i)
                    for (int j = 0; j < 2; ++j)
                    {
                        double f[3], t[3];
                        Cross(engines[i].axis[j], engines[i].direction, f);
                        for (double& c : f) c *= engines[i].thrust;
                        Cross(engines[i].position, f, t);
                        for (int k = 0; k < 3; ++k) B[k * m + 2 * i + j] = t[k];
                    }
            }
            bool Solve3(double M[9], const double b[3], double x[3])
            {
                const double det = M[0] * (M[4] * M[8] - M[5] * M[7]) - M[1] * (M[3] * M[8] - M[5] * M[6]) + M[2] * (M[3] * M[7] - M[4] * M[6]);
                if (std::fabs(det) < 1e-300) return false;
                const double inv[9] = { M[4] * M[8] - M[5] * M[7], M[2] * M[7] - M[1] * M[8], M[1] * M[5] - M[2] * M[4],
                                        M[5] * M[6] - M[3] * M[8], M[0] * M[8] - M[2] * M[6], M[2] * M[3] - M[0] * M[5],
                                        M[3] * M[7] - M[4] * M[6], M[1] * M[6] - M[0] * M[7], M[0] * M[4] - M[1] * M[3] };
                for (int i = 0; i < 3; ++i) x[i] = (inv[i * 3] * b[0] + inv[i * 3 + 1] * b[1] + inv[i * 3 + 2] * b[2]) / det;
                return true;
            }
            // Yeniden dağıtılmış ağırlıklı sözde ters: B δ = want, |δⱼ| ≤ maxⱼ. clamp=false: sınırsız (kapasite için).
            void Redistribute(const std::vector<double>& B, const std::vector<double>& maxAngle, const double want[3], bool clamp,
                std::vector<double>& x)
            {
                const size_t m = maxAngle.size();
                x.assign(m, 0.0);
                std::vector<char> fixed(m, 0);
                for (size_t round = 0; round <= m; ++round)
                {
                    double r[3] = { want[0], want[1], want[2] };
                    for (size_t j = 0; j < m; ++j)
                        if (fixed[j]) for (int k = 0; k < 3; ++k) r[k] -= B[k * m + j] * x[j];
                    double M[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
                    for (size_t j = 0; j < m; ++j)
                    {
                        if (fixed[j]) continue;
                        const double w = maxAngle[j] * maxAngle[j];
                        for (int a = 0; a < 3; ++a)
                            for (int b = 0; b < 3; ++b) M[a * 3 + b] += B[a * m + j] * w * B[b * m + j];
                    }
                    // Sönümlü en küçük kareler (Levenberg): denetlenemeyen eksende tekilliği önler.
                    const double eps = 1e-9 * (M[0] + M[4] + M[8]) / 3.0 + 1e-30;
                    M[0] += eps; M[4] += eps; M[8] += eps;
                    double y[3];
                    if (!Solve3(M, r, y)) return;
                    bool over = false;
                    for (size_t j = 0; j < m; ++j)
                    {
                        if (fixed[j]) continue;
                        x[j] = maxAngle[j] * maxAngle[j] * (B[j] * y[0] + B[m + j] * y[1] + B[2 * m + j] * y[2]);
                        if (clamp && std::fabs(x[j]) > maxAngle[j]) over = true;
                    }
                    if (!over) return;
                    for (size_t j = 0; j < m; ++j)
                        if (!fixed[j] && std::fabs(x[j]) > maxAngle[j]) { x[j] = std::copysign(maxAngle[j], x[j]); fixed[j] = 1; }
                }
            }
            void MaxAngles(const std::vector<GimbalEngine>& engines, std::vector<double>& out)
            {
                out.clear();
                for (const GimbalEngine& e : engines) { out.push_back(e.maxAngle[0]); out.push_back(e.maxAngle[1]); }
            }
        }

        void GimbalDirection(const GimbalEngine& e, double a, double b, double out[3])
        {
            double first[3];
            Rotate(e.direction, e.axis[0], a, first);
            Rotate(first, e.axis[1], b, out);
        }

        Wrench EvaluateGimbals(const std::vector<GimbalEngine>& engines, const std::vector<double>& angles)
        {
            Wrench w;
            for (size_t i = 0; i < engines.size(); ++i)
            {
                double d[3];
                const double a = 2 * i < angles.size() ? angles[2 * i] : 0.0, b = 2 * i + 1 < angles.size() ? angles[2 * i + 1] : 0.0;
                GimbalDirection(engines[i], a, b, d);
                double f[3], t[3];
                for (int k = 0; k < 3; ++k) f[k] = d[k] * engines[i].thrust;
                Cross(engines[i].position, f, t);
                for (int k = 0; k < 3; ++k) { w.force[k] += f[k]; w.torque[k] += t[k]; }
            }
            return w;
        }

        void AllocateGimbals(const std::vector<GimbalEngine>& engines, const double torque[3], std::vector<double>& angles)
        {
            std::vector<double> B, maxAngle;
            GimbalMatrix(engines, B);
            MaxAngles(engines, maxAngle);
            const Wrench trim = EvaluateGimbals(engines, {});
            const double want[3] = { torque[0] - trim.torque[0], torque[1] - trim.torque[1], torque[2] - trim.torque[2] };
            Redistribute(B, maxAngle, want, true, angles);
        }

        void GimbalCapability(const std::vector<GimbalEngine>& engines, double capability[3])
        {
            std::vector<double> B, maxAngle, x;
            GimbalMatrix(engines, B);
            MaxAngles(engines, maxAngle);
            const size_t m = maxAngle.size();
            for (int axis = 0; axis < 3; ++axis)
            {
                capability[axis] = 0.0;
                double want[3] = { 0, 0, 0 };
                want[axis] = 1.0;
                Redistribute(B, maxAngle, want, false, x);
                double scale = 1e300, along = 0.0;
                for (size_t j = 0; j < m; ++j)
                {
                    if (std::fabs(x[j]) > 1e-300) scale = std::min(scale, maxAngle[j] / std::fabs(x[j]));
                    along += B[axis * m + j] * x[j];
                }
                if (scale < 1e300 && along > 0.5) capability[axis] = scale * along;
            }
        }

        void Set::Assign(std::vector<Actuator> actuators)
        {
            m_items = std::move(actuators);
            m_cache.clear();
            m_next = 0;
            m_capability = Wrench{};
            for (auto& r : m_reach) r[0] = r[1] = 0.0;
            const size_t n = m_items.size();
            m_columns.assign(6 * n, 0.0);
            if (n == 0) return;
            double force = 0.0, arm = 0.0;
            for (size_t i = 0; i < n; ++i)
            {
                Effect(m_items[i], &m_columns[6 * i]);
                const double* r = m_items[i].position;
                force += m_items[i].maxForce;
                arm += std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
            }
            force = std::max(force / double(n), 1e-9);
            arm = std::max(arm / double(n), 1e-3);
            // Ön ölçek: kuvvet satırları ortalama itkiye, tork satırları ortalama itki × ortalama kola göre birimsiz.
            const double pre[6] = { 1 / force, 1 / force, 1 / force, 1 / (force * arm), 1 / (force * arm), 1 / (force * arm) };
            for (int k = 0; k < 6; ++k) m_rowScale[k] = pre[k];
            // Kapasite: her eksen ve yönde saf komutun çözümü, en büyük düzey 1'e ölçeklenmiş; ± yönlerin küçüğü.
            double cap[6];
            for (int axis = 0; axis < 6; ++axis)
            {
                cap[axis] = 1e300;
                for (const double sign : { 1.0, -1.0 })
                {
                    double v[6] = { 0, 0, 0, 0, 0, 0 };
                    v[axis] = sign;
                    std::vector<float> levels;
                    Solve(v, levels);
                    float top = 0.0f;
                    for (float l : levels) top = std::max(top, l);
                    // Bileşimin etkisi (ön ölçekli birimde); başka eksenlerde etkisi kalıyorsa bu yön saf değildir: kapasite 0
                    // (ör. drone'da sapma torku toplu itki olmadan üretilemez).
                    double wrench[6] = { 0, 0, 0, 0, 0, 0 };
                    if (top > 1e-6f)
                        for (size_t i = 0; i < n; ++i)
                            for (int k = 0; k < 6; ++k) wrench[k] += double(levels[i]) / top * m_columns[6 * i + k];
                    const double along = sign * wrench[axis];
                    double cross = 0.0;
                    for (int k = 0; k < 6; ++k) if (k != axis) cross = std::max(cross, std::fabs(wrench[k]) * pre[k]);
                    const bool pure = along > 0.0 && cross <= 1e-6 * along * pre[axis];
                    m_reach[axis][sign > 0.0 ? 0 : 1] = pure && along > 1e-9 / pre[axis] ? along : 0.0;
                    cap[axis] = std::min(cap[axis], m_reach[axis][sign > 0.0 ? 0 : 1]);
                }
            }
            // Satır ölçeği: komut ±1, eksenin iki yönünden büyüğünün kapasitesidir (tek yönlü eksende o yönün; ör. drone'da
            // dik itki). Hiç saf ulaşılamayan eksen (drone'da sapma) ön ölçekte kalır.
            for (int k = 0; k < 6; ++k)
            {
                const double larger = std::max(m_reach[k][0], m_reach[k][1]);
                if (larger > 0.0) m_rowScale[k] = 1.0 / larger;
            }
            for (int k = 0; k < 3; ++k) { m_capability.force[k] = cap[k]; m_capability.torque[k] = cap[3 + k]; }
        }

        void Set::Solve(const double command[6], std::vector<float>& levels) const
        {
            const size_t n = m_items.size();
            levels.assign(n, 0.0f);
            double largest = 0.0;
            for (int k = 0; k < 6; ++k) largest = std::max(largest, std::fabs(command[k]));
            if (n == 0 || largest < 1e-9) return;
            std::vector<double> B(6 * n);
            for (int k = 0; k < 6; ++k)
                for (size_t i = 0; i < n; ++i) B[k * n + i] = m_columns[6 * i + k] * m_rowScale[k];
            std::vector<double> x;
            SolveNonNegative(B, 6, command, x);
            double top = 0.0;
            for (double v : x) top = std::max(top, v);
            const double scale = top > 1.0 ? 1.0 / top : 1.0;   // doyma: yön korunur
            for (size_t i = 0; i < n; ++i)
            {
                const double l = x[i] * scale;
                levels[i] = l < 1e-6 ? 0.0f : float(std::min(l, 1.0));
            }
        }

        const std::vector<float>& Set::Allocate(const double command[6]) const
        {
            for (const Entry& e : m_cache)
                if (std::equal(command, command + 6, e.command)) return e.levels;
            constexpr size_t CacheSize = 64;
            Entry entry;
            std::copy(command, command + 6, entry.command);
            Solve(command, entry.levels);
            if (m_cache.size() < CacheSize) { m_cache.push_back(std::move(entry)); return m_cache.back().levels; }
            const size_t slot = m_next;
            m_next = (m_next + 1) % CacheSize;
            m_cache[slot] = std::move(entry);
            return m_cache[slot].levels;
        }
    }
}
