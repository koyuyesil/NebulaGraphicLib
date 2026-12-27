#include "RockField.h"

#include <algorithm>
#include <cmath>

namespace Nebula::RockField
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        constexpr double RocksPerCell = 16.0;

        // Küp yüzleri: n normal, a ve b yüz içi eksenler.
        constexpr double Faces[6][3][3] = {
            { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } },  { { -1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },
            { { 0, 1, 0 }, { 0, 0, 1 }, { 1, 0, 0 } },  { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } },
            { { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } },  { { 0, 0, -1 }, { 0, 1, 0 }, { 1, 0, 0 } } };

        double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        void Cross(const double a[3], const double b[3], double o[3])
        {
            o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
        }
        void Normalize(double a[3]) { const double l = std::sqrt(Dot(a, a)); for (int k = 0; k < 3; ++k) a[k] /= l; }

        // Yüz parametresi (s, t) ∈ [−1, 1]² → birim yön; alan çarpanı dA/(ds dt) = R² (π/4)² sec²s sec²t / (1 + tan²s + tan²t)^(3/2).
        void Direction(int face, double s, double t, double u[3], double* area = nullptr)
        {
            const double ts = std::tan(0.25 * Pi * s), tt = std::tan(0.25 * Pi * t);
            for (int k = 0; k < 3; ++k) u[k] = Faces[face][0][k] + Faces[face][1][k] * ts + Faces[face][2][k] * tt;
            const double l2 = 1.0 + ts * ts + tt * tt;
            for (int k = 0; k < 3; ++k) u[k] /= std::sqrt(l2);
            if (area) *area = (0.25 * Pi) * (0.25 * Pi) * (1.0 + ts * ts) * (1.0 + tt * tt) / (l2 * std::sqrt(l2));
        }

        uint64_t Mix(uint64_t z)   // SplitMix64 son karıştırıcısı (Steele, Lea & Flood 2014)
        {
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            return z ^ (z >> 31);
        }
        struct Random
        {
            uint64_t state;
            uint64_t Bits() { return Mix(state += 0x9E3779B97F4A7C15ull); }
            double Next() { return static_cast<double>(Bits() >> 11) * (1.0 / 9007199254740992.0); }
        };

        double Density(double k, double q, double D) { return 4.0 * k * q * std::exp(-q * D) / (Pi * D * D); }
    }

    double DecayRate(double coverage) { return 1.79 + 0.152 / std::max(coverage, 1e-6); }

    double NumberDensity(double coverage, double low, double high)
    {
        if (!(coverage > 0.0) || !(high > low) || !(low > 0.0)) return 0.0;
        // ∫ n(D) dD = ∫ n D d(ln D), Simpson (64 aralık).
        const double q = DecayRate(coverage), a = std::log(low), h = (std::log(high) - a) / 64.0;
        double sum = 0.0;
        for (int i = 0; i <= 64; ++i)
        {
            const double D = std::exp(a + h * i);
            sum += (i == 0 || i == 64 ? 1.0 : (i & 1) ? 4.0 : 2.0) * Density(coverage, q, D) * D;
        }
        return sum * h / 3.0;
    }

    int ClassCount(const RockFieldComponent& field)
    {
        if (!(field.minDiameter > 0.0) || !(field.maxDiameter > field.minDiameter)) return 0;
        return std::clamp(static_cast<int>(std::ceil(std::log2(field.maxDiameter / field.minDiameter) - 1e-9)), 1, 12);
    }

    void ClassRange(const RockFieldComponent& field, int sizeClass, double& low, double& high)
    {
        low = field.minDiameter * std::exp2(sizeClass);
        high = sizeClass + 1 >= ClassCount(field) ? field.maxDiameter : low * 2.0;
    }

    int64_t CellsPerFace(const RockFieldComponent& field, int sizeClass, double radius)
    {
        double low = 0.0, high = 0.0;
        ClassRange(field, sizeClass, low, high);
        const double side = std::clamp(std::sqrt(RocksPerCell / std::max(NumberDensity(field.coverage, low, high), 1e-12)), 2.0, 200.0);
        return std::max<int64_t>(1, static_cast<int64_t>(std::llround(radius * 0.5 * Pi / side)));
    }

    void CellsAround(const RockFieldComponent& field, int sizeClass, double radius, const double direction[3], double reach, std::vector<Cell>& out)
    {
        if (!(radius > 0.0) || !(reach > 0.0) || sizeClass < 0 || sizeClass >= ClassCount(field)) return;
        const int64_t n = CellsPerFace(field, sizeClass, radius);
        const double cell = 2.0 / static_cast<double>(n);
        // Parametre başına yay: |∂u/∂s| ≥ π/4 · 1/√3 (yüz köşesi, en küçük); daire bu payla parametreye taşınır, sonra kesin elenir.
        const double margin = reach / radius / (0.25 * Pi / 1.7320508075688772);
        if (margin > 1.0) return;   // yakın alan için tasarlandı
        const double halfCell = 0.5 * cell * 0.25 * Pi * 1.4142135623730951;   // hücre yarı köşegeninin açısal üst sınırı
        const double cosLimit = std::cos(std::min(reach / radius + halfCell, Pi));
        for (int f = 0; f < 6; ++f)
        {
            const double dn = Dot(direction, Faces[f][0]);
            if (dn <= 0.2) continue;   // yüzün köşesinde dn = 1/√3
            const double s = std::atan(Dot(direction, Faces[f][1]) / dn) * 4.0 / Pi, t = std::atan(Dot(direction, Faces[f][2]) / dn) * 4.0 / Pi;
            if (std::fabs(s) > 1.0 + margin || std::fabs(t) > 1.0 + margin) continue;
            auto index = [&](double v) { return std::clamp<int64_t>(static_cast<int64_t>(std::floor((v + 1.0) / cell)), 0, n - 1); };
            const int64_t i0 = index(s - margin), i1 = index(s + margin), j0 = index(t - margin), j1 = index(t + margin);
            for (int64_t j = j0; j <= j1; ++j)
                for (int64_t i = i0; i <= i1; ++i)
                {
                    double u[3];
                    Direction(f, -1.0 + (static_cast<double>(i) + 0.5) * cell, -1.0 + (static_cast<double>(j) + 0.5) * cell, u);
                    if (Dot(u, direction) >= cosLimit) out.push_back({ sizeClass, f, i, j });
                }
        }
    }

    void Build(const RockFieldComponent& field, const CraterTerrain::Shape& terrain, const Cell& cell, std::vector<Rock>& out)
    {
        const double R = terrain.radius;
        if (!(R > 0.0) || cell.sizeClass < 0 || cell.sizeClass >= ClassCount(field)) return;
        double low = 0.0, high = 0.0;
        ClassRange(field, cell.sizeClass, low, high);
        const double size = 2.0 / static_cast<double>(CellsPerFace(field, cell.sizeClass, R));
        const double s0 = -1.0 + static_cast<double>(cell.i) * size, t0 = -1.0 + static_cast<double>(cell.j) * size;
        double mid[3], jacobian = 0.0;
        Direction(cell.face, s0 + 0.5 * size, t0 + 0.5 * size, mid, &jacobian);
        const double expected = NumberDensity(field.coverage, low, high) * jacobian * size * size * R * R;

        Random random{ Mix(Mix(Mix(field.seed + 0x9E3779B97F4A7C15ull * static_cast<uint64_t>(cell.sizeClass * 6 + cell.face + 1))
            ^ static_cast<uint64_t>(cell.i)) ^ (static_cast<uint64_t>(cell.j) << 1)) };
        // Poisson (Knuth, TAOCP cilt 2, §3.4.1 Q).
        int count = 0;
        {
            const double limit = std::exp(-std::min(expected, 200.0));
            for (double p = random.Next(); p > limit; p *= random.Next()) ++count;
        }
        if (count == 0) return;

        // Hücreye değebilen kraterler (etki uzaklığı içinde): yükseklik hesabı hızlanır, sonuç değişmez.
        CraterTerrain::Shape shape = terrain;
        shape.oriented = false;   // yerel eksende üretilir
        std::vector<CraterFeature> local;
        const double cellAngle = size * 0.25 * Pi;   // yarı köşegenin üst sınırından büyük
        if (terrain.craters)
            for (const CraterFeature& c : *terrain.craters)
                if (std::acos(std::clamp(Dot(c.direction, mid), -1.0, 1.0)) < cellAngle + CraterTerrain::Reach * c.radius / R) local.push_back(c);
        shape.craters = &local;

        const double q = DecayRate(field.coverage), peak = Density(field.coverage, q, low);
        for (int k = 0; k < count; ++k)
        {
            // Rastgele sayılar koşuldan bağımsız sırada çekilir: bir kayanın atlanması ötekileri değiştirmez.
            const double s = s0 + random.Next() * size, t = t0 + random.Next() * size;
            double D = low;
            for (int trial = 0; trial < 64; ++trial)   // reddetme örneklemesi (von Neumann): üst sınır n(low) · (low/D)²
            {
                const double x = 1.0 / (1.0 / low - random.Next() * (1.0 / low - 1.0 / high));   // ∝ D⁻²
                if (random.Next() * peak * (low / x) * (low / x) <= Density(field.coverage, q, x)) { D = x; break; }
            }
            const double yaw = 2.0 * Pi * random.Next(), tilt = 0.2 * random.Next(), tiltDir = 2.0 * Pi * random.Next(), tone = random.Next();
            const uint32_t pick = static_cast<uint32_t>(random.Bits() >> 32);

            double u[3];
            Direction(cell.face, s, t, u);
            bool skip = false;
            auto inside = [&](const double c[3], double radius) {
                const double d[3] = { u[0] - c[0], u[1] - c[1], u[2] - c[2] };   // kiriş ≈ yay (radius ≪ R)
                return Dot(d, d) * R * R < (radius + 0.5 * D) * (radius + 0.5 * D);
            };
            for (const RockFieldComponent::Clearing& c : field.clearings) skip = skip || inside(c.direction, c.radius);
            if (terrain.pads) for (const TerrainPad& p : *terrain.pads) skip = skip || inside(p.direction, p.radius);
            if (skip) continue;

            double grad[3], n[3];
            const double h = CraterTerrain::Height(shape, u, grad);
            CraterTerrain::SurfaceNormal(shape, u, h, grad, n);
            // Duruş: yüzey normali çevresinde rastgele dönüş, sonra küçük eğiklik.
            double ref[3] = { 0, 0, 0 };
            ref[std::fabs(n[0]) < 0.6 ? 0 : 2] = 1.0;
            double x[3], z[3];
            Cross(ref, n, x); Normalize(x); Cross(x, n, z);
            double up[3], right[3], back[3];
            for (int a = 0; a < 3; ++a) up[a] = n[a] * std::cos(tilt) + (x[a] * std::cos(tiltDir) + z[a] * std::sin(tiltDir)) * std::sin(tilt);
            for (int a = 0; a < 3; ++a) ref[a] = x[a] * std::cos(yaw) + z[a] * std::sin(yaw);
            Cross(up, ref, back); Normalize(back); Cross(up, back, right);
            // Dönme matrisi [right up back] → dördey (Shepperd 1978). right × up = back.
            for (double& v : right) v = -v;
            const double m[3][3] = { { right[0], up[0], -back[0] }, { right[1], up[1], -back[1] }, { right[2], up[2], -back[2] } };
            double e[4];
            const double trace = m[0][0] + m[1][1] + m[2][2];
            if (trace > 0.0)
            {
                const double w = std::sqrt(trace + 1.0) * 2.0;
                e[3] = 0.25 * w; e[0] = (m[2][1] - m[1][2]) / w; e[1] = (m[0][2] - m[2][0]) / w; e[2] = (m[1][0] - m[0][1]) / w;
            }
            else
            {
                const int a = m[0][0] > m[1][1] ? (m[0][0] > m[2][2] ? 0 : 2) : (m[1][1] > m[2][2] ? 1 : 2), b = (a + 1) % 3, c = (a + 2) % 3;
                const double w = std::sqrt(std::max(1.0 + m[a][a] - m[b][b] - m[c][c], 1e-12)) * 2.0;
                e[a] = 0.25 * w; e[b] = (m[a][b] + m[b][a]) / w; e[c] = (m[a][c] + m[c][a]) / w; e[3] = (m[c][b] - m[b][c]) / w;
            }
            Rock rock;
            for (int a = 0; a < 3; ++a) rock.position[a] = u[a] * (R + h);
            for (int a = 0; a < 4; ++a) rock.rotation[a] = static_cast<float>(e[a]);
            rock.diameter = static_cast<float>(D);
            rock.tone = static_cast<float>(1.0 + 0.7 * tone);   // taze kaya yüzeyi olgun regolitten parlaktır
            rock.shape = pick;
            out.push_back(rock);
        }
    }
}
