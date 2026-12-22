#include "Fragmentation.h"

#include <algorithm>
#include <cmath>

namespace Nebula::Fragmentation
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        constexpr double Ln10 = 2.302585092994046;
        constexpr double Exponent = 1.71;      // çarpışma güç yasası üssü
        constexpr double SmallLimit = 0.08, LargeLimit = 0.11;   // m: tek ve iki tepeli A/m bölgeleri

        // Parçalı doğrusal katsayı: λ ≤ lo → a, λ ≥ hi → b, arada f(λ).
        template <typename F>
        double Piecewise(double lambda, double lo, double hi, double a, double b, F f)
        {
            if (lambda <= lo) return a;
            if (lambda >= hi) return b;
            return f(lambda);
        }

        // E[10^−χ], χ ~ N(μ, σ): log-normal ortalaması 10^(−μ) e^(σ² ln²10 / 2).
        double MeanInverse(double mu, double sigma) { return std::pow(10.0, -mu) * std::exp(0.5 * sigma * sigma * Ln10 * Ln10); }

        // E[(A/m)^−1 | Lc]: Lc'ye göre tek, iki tepeli ya da geçiş karışımı.
        double MeanMassPerArea(double lc)
        {
            const double l = std::log10(lc);
            const double small = MeanInverse(MuSmall(l), SigmaSmall(l));
            const double a = Alpha(l);
            const double large = a * MeanInverse(Mu1(l), Sigma1(l)) + (1.0 - a) * MeanInverse(Mu2(l), Sigma2(l));
            if (lc <= SmallLimit) return small;
            if (lc >= LargeLimit) return large;
            const double w = (lc - SmallLimit) / (LargeLimit - SmallLimit);
            return (1.0 - w) * small + w * large;
        }
    }

    double Rng::Uniform()
    {
        // xorshift64* (Vigna 2016, "An experimental exploration of Marsaglia's xorshift generators, scrambled")
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        const uint64_t r = state * 0x2545F4914F6CDD1Dull;
        return double(r >> 11) * (1.0 / 9007199254740992.0);
    }

    double Rng::Normal()
    {
        // Box–Muller (Box & Muller 1958)
        double u1 = Uniform();
        while (u1 <= 1e-300) u1 = Uniform();
        const double u2 = Uniform();
        return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * Pi * u2);
    }

    // Johnson ve ark. 2001, uzay aracı parçaları (SC) için katsayılar.
    double Alpha(double l) { return Piecewise(l, -1.95, 0.55, 0.0, 1.0, [](double x) { return 0.3 + 0.4 * (x + 1.2); }); }
    double Mu1(double l) { return Piecewise(l, -1.1, 0.0, -0.6, -0.95, [](double x) { return -0.6 - 0.318 * (x + 1.1); }); }
    double Sigma1(double l) { return Piecewise(l, -1.3, -0.3, 0.1, 0.3, [](double x) { return 0.1 + 0.2 * (x + 1.3); }); }
    double Mu2(double l) { return Piecewise(l, -0.7, -0.1, -1.2, -2.0, [](double x) { return -1.2 - 1.333 * (x + 0.7); }); }
    double Sigma2(double l) { return Piecewise(l, -0.5, -0.3, 0.5, 0.3, [](double x) { return 0.5 - (x + 0.5); }); }
    double MuSmall(double l) { return Piecewise(l, -1.75, -1.25, -0.3, -1.0, [](double x) { return -0.3 - 1.4 * (x + 1.75); }); }
    double SigmaSmall(double l) { return l <= -3.5 ? 0.2 : 0.2 + 0.1333 * (l + 3.5); }

    double Area(double lc)
    {
        return lc < 0.00167 ? 0.540424 * lc * lc : 0.556945 * std::pow(lc, 2.0047077);
    }

    double CollisionCount(double fragmentMass, double lcMin)
    {
        return 0.1 * std::pow(std::max(fragmentMass, 0.0), 0.75) * std::pow(lcMin, -Exponent);
    }

    double CollisionMass(double targetMass, double projectileMass, double impactSpeed, bool* catastrophic)
    {
        // Özgül enerji (J/g): ½ m_p v² / (M_t · 1000 g/kg)
        const double specific = 0.5 * projectileMass * impactSpeed * impactSpeed / (std::max(targetMass, 1e-9) * 1000.0);
        const bool cat = specific >= 40.0;
        if (catastrophic) *catastrophic = cat;
        const double vk = impactSpeed / 1000.0;
        return cat ? targetMass + projectileMass : projectileMass * vk * vk;
    }

    double SampleChi(double lc, Rng& rng)
    {
        const double l = std::log10(lc);
        auto small = [&] { return MuSmall(l) + SigmaSmall(l) * rng.Normal(); };
        auto large = [&] {
            // İki tepeli karışım: α olasılıkla birinci bileşen.
            return rng.Uniform() < Alpha(l) ? Mu1(l) + Sigma1(l) * rng.Normal() : Mu2(l) + Sigma2(l) * rng.Normal();
        };
        if (lc <= SmallLimit) return small();
        if (lc >= LargeLimit) return large();
        // Geçiş bölgesi: iki dağılımın doğrusal birleşimi (karışım ağırlığı Lc ile doğrusal).
        const double w = (lc - SmallLimit) / (LargeLimit - SmallLimit);
        return rng.Uniform() < w ? large() : small();
    }

    double ExpectedMass(double fragmentMass, double lo, double hi)
    {
        if (!(hi > lo) || lo <= 0.0) return 0.0;
        const double k = 0.1 * std::pow(std::max(fragmentMass, 0.0), 0.75) * Exponent;   // |dN/dLc| = k Lc^−2,71
        constexpr int Steps = 400;
        const double a = std::log(lo), b = std::log(hi), d = (b - a) / Steps;
        double sum = 0.0;
        for (int i = 0; i < Steps; ++i)
        {
            const double lc = std::exp(a + (i + 0.5) * d);
            // dLc = Lc d(ln Lc)
            sum += Area(lc) * MeanMassPerArea(lc) * k * std::pow(lc, -Exponent - 1.0) * lc * d;
        }
        return sum;
    }

    std::vector<Fragment> Breakup(double fragmentMass, const Settings& s, Rng& rng)
    {
        std::vector<Fragment> out;
        if (!(fragmentMass > 0.0)) return out;
        const double hi = s.lcMax;
        double lo = std::min(s.lcMin, hi);
        const double nHi = CollisionCount(fragmentMass, hi);
        double count = CollisionCount(fragmentMass, lo) - nHi;
        if (count > double(s.maxCount))
        {
            // Sayı sınırı: N(lo) − N(hi) = maxCount olacak lo.
            lo = std::pow((double(s.maxCount) + nHi) / (0.1 * std::pow(fragmentMass, 0.75)), -1.0 / Exponent);
            count = double(s.maxCount);
        }
        const double dvMean = s.collision ? 2.9 : 1.85, dvSlope = s.collision ? 0.9 : 0.2;
        auto velocity = [&](Fragment& f) {
            const double chi = std::log10(f.areaToMass);
            const double dv = std::pow(10.0, dvSlope * chi + dvMean + 0.4 * rng.Normal());
            const double u = 2.0 * rng.Uniform() - 1.0, th = 2.0 * Pi * rng.Uniform(), r = std::sqrt(std::max(0.0, 1.0 - u * u));
            f.dv[0] = dv * r * std::cos(th); f.dv[1] = dv * r * std::sin(th); f.dv[2] = dv * u;
        };
        // Güç yasasından boy (ters dağılım): P(> L) = (L^−b − hi^−b) / (lo^−b − hi^−b).
        const double pl = std::pow(lo, -Exponent), ph = std::pow(hi, -Exponent);
        const size_t n = static_cast<size_t>(std::floor(count + 0.5));
        double used = 0.0;
        // [1 mm, lo] aralığının beklenen kütlesi (izlenmeyen küçük parçalar).
        const double untracked = ExpectedMass(fragmentMass, 0.001, lo);
        const double budget = std::max(0.0, fragmentMass - untracked);
        for (size_t i = 0; i < n; ++i)
        {
            Fragment f;
            f.lc = std::pow(ph + rng.Uniform() * (pl - ph), -1.0 / Exponent);
            f.area = Area(f.lc);
            f.areaToMass = std::pow(10.0, SampleChi(f.lc, rng));
            f.mass = f.area / f.areaToMass;
            if (used + f.mass > budget) break;   // kütle bütçesi doldu
            used += f.mass;
            velocity(f);
            out.push_back(f);
        }
        // Kalan kütle 1 m üstü büyük parçalara (Krisko 2011): eşit bölünür; A/m 1 m boyundaki dağılımdan.
        const double rest = budget - used;
        if (rest > 0.0 && s.largePieces > 0)
        {
            for (int i = 0; i < s.largePieces; ++i)
            {
                Fragment f;
                f.mass = rest / s.largePieces;
                f.areaToMass = std::pow(10.0, SampleChi(std::max(hi, 1.0), rng));
                f.area = f.mass * f.areaToMass;
                f.lc = std::pow(f.area / 0.556945, 1.0 / 2.0047077);
                velocity(f);
                out.push_back(f);
            }
        }
        return out;
    }
}
