#include "Ephemeris.h"

#include "EphemerisKernel.h"

#include <atomic>
#include <cmath>
#include <map>
#include <mutex>

namespace Nebula
{
    namespace Ephemeris
    {
        namespace
        {
            constexpr double Deg = 3.14159265358979323846 / 180.0;

            const BodyInfo Bodies[] = {
                // ad, GM, yarıçap, kutup/ekvator, kutup α0, δ0, W0, Ẇ
                { "Güneş", 1.32712440041279e20, 6.957e8, 1.0, 286.13, 63.87, 84.176, 14.1844000 },
                { "Merkür", 2.2031868551e13, 2.4397e6, 1.0, 281.0103, 61.4155, 329.5988, 6.1385108 },
                { "Venüs", 3.24858592e14, 6.0518e6, 1.0, 272.76, 67.16, 160.20, -1.4813688 },
                { "Dünya", 3.98600435507e14, 6.3710e6, 0.99665, 0.0, 90.0, 190.147, 360.9856235, 1.0826359e-3, 6378136.6 },
                { "Ay", 4.902800118e12, 1.7374e6, 1.0, 269.9949, 66.5392, 38.3213, 13.17635815 },
                { "Mars", 4.2828375816e13, 3.3895e6, 0.99411, 317.681, 52.887, 176.049, 350.891983 },
                { "Jüpiter", 1.267127641e17, 6.9911e7, 0.93513, 268.056595, 64.495303, 284.95, 870.5360000 },
                { "Satürn", 3.79405848418e16, 5.8232e7, 0.90204, 40.589, 83.537, 38.90, 810.7939024 },
                { "Uranüs", 5.7945564e15, 2.5362e7, 0.97707, 257.311, -15.175, 203.81, -501.1600928 },
                { "Neptün", 6.83652710058e15, 2.4622e7, 0.98292, 299.36, 43.46, 249.978, 541.1397757 },
            };

            // Standish Tablo 1: a (AU), e, I, L, ϖ, Ω (derece) ve yüzyıllık değişimleri.
            struct Elements { double v[6]; double rate[6]; };
            const Elements PlanetElements[] = {
                { { 0.38709927, 0.20563593, 7.00497902, 252.25032350, 77.45779628, 48.33076593 },
                  { 0.00000037, 0.00001906, -0.00594749, 149472.67411175, 0.16047689, -0.12534081 } },     // Merkür
                { { 0.72333566, 0.00677672, 3.39467605, 181.97909950, 131.60246718, 76.67984255 },
                  { 0.00000390, -0.00004107, -0.00078890, 58517.81538729, 0.00268329, -0.27769418 } },     // Venüs
                { { 1.00000261, 0.01671123, -0.00001531, 100.46457166, 102.93768193, 0.0 },
                  { 0.00000562, -0.00004392, -0.01294668, 35999.37244981, 0.32327364, 0.0 } },             // Dünya-Ay barisentri
                { { 1.52371034, 0.09339410, 1.84969142, -4.55343205, -23.94362959, 49.55953891 },
                  { 0.00001847, 0.00007882, -0.00813131, 19140.30268499, 0.44441088, -0.29257343 } },       // Mars
                { { 5.20288700, 0.04838624, 1.30439695, 34.39644051, 14.72847983, 100.47390909 },
                  { -0.00011607, -0.00013253, -0.00183714, 3034.74612775, 0.21252668, 0.20469106 } },       // Jüpiter
                { { 9.53667594, 0.05386179, 2.48599187, 49.95424423, 92.59887831, 113.66242448 },
                  { -0.00125060, -0.00050991, 0.00193609, 1222.49362201, -0.41897216, -0.28867794 } },      // Satürn
                { { 19.18916464, 0.04725744, 0.77263783, 313.23810451, 170.95427630, 74.01692503 },
                  { -0.00196176, -0.00004397, -0.00242939, 428.48202785, 0.40805281, 0.04240589 } },        // Uranüs
                { { 30.06992276, 0.00859048, 1.77004347, -55.12002969, 44.96476227, 131.78422574 },
                  { 0.00026291, 0.00005105, 0.00035372, 218.45945325, -0.32241464, -0.00508664 } },         // Neptün
            };

            // Güneş merkezli ekliptik (J2000) konum, m. index: PlanetElements sırası.
            void Heliocentric(int index, double T, double out[3])
            {
                const Elements& el = PlanetElements[index];
                double k[6];
                for (int i = 0; i < 6; ++i) k[i] = el.v[i] + el.rate[i] * T;
                const double a = k[0], e = k[1], I = k[2] * Deg, L = k[3], varpi = k[4], node = k[5];
                const double omega = (varpi - node) * Deg;           // günberi argümanı
                double M = std::fmod(L - varpi, 360.0);               // ortalama anomali, [−180, 180]
                if (M > 180.0) M -= 360.0;
                if (M < -180.0) M += 360.0;
                M *= Deg;
                // Kepler denklemi M = E − e sin E (Newton; e < 0,21 için birkaç yinelemede makine duyarlığı).
                double E = M + e * std::sin(M);
                for (int i = 0; i < 30; ++i)
                {
                    const double dE = (E - e * std::sin(E) - M) / (1.0 - e * std::cos(E));
                    E -= dE;
                    if (std::fabs(dE) < 1e-15) break;
                }
                const double xp = a * (std::cos(E) - e), yp = a * std::sqrt(1.0 - e * e) * std::sin(E);
                const double co = std::cos(omega), so = std::sin(omega), cO = std::cos(node * Deg), sO = std::sin(node * Deg);
                const double cI = std::cos(I), sI = std::sin(I);
                out[0] = ((co * cO - so * sO * cI) * xp + (-so * cO - co * sO * cI) * yp) * AstronomicalUnit;
                out[1] = ((co * sO + so * cO * cI) * xp + (-so * sO + co * cO * cI) * yp) * AstronomicalUnit;
                out[2] = ((so * sI) * xp + (co * sI) * yp) * AstronomicalUnit;
            }

            // Yer merkezli Ay, J2000 ekliptik, m (Astronomical Almanac düşük duyarlık formülü).
            void MoonGeocentric(double T, double out[3])
            {
                auto s = [](double d) { return std::sin(d * Deg); };
                auto c = [](double d) { return std::cos(d * Deg); };
                const double lambda = 218.32 + 481267.881 * T + 6.29 * s(135.0 + 477198.87 * T) - 1.27 * s(259.3 - 413335.36 * T)
                    + 0.66 * s(235.7 + 890534.22 * T) + 0.21 * s(269.9 + 954397.74 * T) - 0.19 * s(357.5 + 35999.05 * T)
                    - 0.11 * s(186.5 + 966404.03 * T);
                const double beta = 5.13 * s(93.3 + 483202.02 * T) + 0.28 * s(228.2 + 960400.89 * T) - 0.28 * s(318.3 + 6003.15 * T)
                    - 0.17 * s(217.6 - 407332.21 * T);
                const double parallax = 0.9508 + 0.0518 * c(135.0 + 477198.87 * T) + 0.0095 * c(259.3 - 413335.36 * T)
                    + 0.0078 * c(235.7 + 890534.22 * T) + 0.0028 * c(269.9 + 954397.74 * T);
                const double r = 6378140.0 / std::sin(parallax * Deg);   // Almanac'ın Dünya ekvator yarıçapı
                const double l = lambda - 1.39697 * T;                    // tarih ekinoksu → J2000 (genel presesyon)
                out[0] = r * c(beta) * c(l);
                out[1] = r * c(beta) * s(l);
                out[2] = r * s(beta);
            }

            void EclipticToEquatorial(const double v[3], double out[3])
            {
                constexpr double Epsilon = 23.43928 * Deg;
                const double ce = std::cos(Epsilon), se = std::sin(Epsilon);
                out[0] = v[0];
                out[1] = ce * v[1] - se * v[2];
                out[2] = se * v[1] + ce * v[2];
            }
        }

        namespace
        {
            std::atomic<const EphemerisKernel*> g_kernel{ nullptr };
        }

        bool Use(const std::string& path, std::string* error)
        {
            if (path.empty())
            {
                g_kernel.store(nullptr, std::memory_order_release);
                return true;
            }
            // Okunan dosyalar programın sonuna kadar tutulur: etkin işaretçi hiç boşa düşmez.
            static std::mutex mutex;
            static std::map<std::string, std::shared_ptr<const EphemerisKernel>> loaded;
            static std::map<std::string, std::string> errors;
            std::lock_guard<std::mutex> lock(mutex);
            auto it = loaded.find(path);
            if (it == loaded.end()) it = loaded.emplace(path, EphemerisKernel::Load(path, &errors[path])).first;
            g_kernel.store(it->second.get(), std::memory_order_release);
            if (!it->second && error) *error = errors[path];
            return it->second != nullptr;
        }

        const void* ActiveKernel() { return g_kernel.load(std::memory_order_acquire); }

        const BodyInfo& Info(Body body) { return Bodies[static_cast<int>(body)]; }

        void MoonCentric(Body body, double jd, double out[3])
        {
            Centric(Body::Moon, body, jd, out);
        }

        namespace
        {
        void MoonCentricLow(Body body, double jd, double out[3])
        {
            const double T = (jd - JulianDateJ2000) / 36525.0;
            double barycenter[3], moon[3];
            Heliocentric(2, T, barycenter);
            MoonGeocentric(T, moon);
            const double mu = 1.0 / (1.0 + 81.30056);   // Ay / (Dünya + Ay) kütle oranı
            double earth[3], moonHelio[3];
            for (int k = 0; k < 3; ++k)
            {
                earth[k] = barycenter[k] - mu * moon[k];
                moonHelio[k] = earth[k] + moon[k];
            }
            double ecliptic[3] = { 0, 0, 0 };
            switch (body)
            {
            case Body::Sun: for (int k = 0; k < 3; ++k) ecliptic[k] = -moonHelio[k]; break;
            case Body::Earth: for (int k = 0; k < 3; ++k) ecliptic[k] = -moon[k]; break;
            case Body::Moon: break;
            default:
            {
                static const int index[] = { -1, 0, 1, -1, -1, 3, 4, 5, 6, 7 };
                double p[3];
                Heliocentric(index[static_cast<int>(body)], T, p);
                for (int k = 0; k < 3; ++k) ecliptic[k] = p[k] - moonHelio[k];
                break;
            }
            }
            EclipticToEquatorial(ecliptic, out);
        }
        }

        void MoonOrientation(double jd, double& poleRaDeg, double& poleDecDeg, double& primeMeridianDeg)
        {
            const double d = jd - JulianDateJ2000, T = d / 36525.0;
            const double E[14] = { 0.0,
                125.045 - 0.0529921 * d, 250.089 - 0.1059842 * d, 260.008 + 13.0120009 * d, 176.625 + 13.3407154 * d,
                357.529 + 0.9856003 * d, 311.589 + 26.4057084 * d, 134.963 + 13.0649930 * d, 276.617 + 0.3287146 * d,
                34.226 + 1.7484877 * d, 15.134 - 0.1589763 * d, 119.743 + 0.0036096 * d, 239.961 + 0.1643573 * d,
                25.053 + 12.9590088 * d };
            auto s = [&](int i) { return std::sin(E[i] * Deg); };
            auto c = [&](int i) { return std::cos(E[i] * Deg); };
            poleRaDeg = 269.9949 + 0.0031 * T - 3.8787 * s(1) - 0.1204 * s(2) + 0.0700 * s(3) - 0.0172 * s(4) + 0.0072 * s(6)
                - 0.0052 * s(10) + 0.0043 * s(13);
            poleDecDeg = 66.5392 + 0.0130 * T + 1.5419 * c(1) + 0.0239 * c(2) - 0.0278 * c(3) + 0.0068 * c(4) - 0.0029 * c(6)
                + 0.0009 * c(7) + 0.0008 * c(10) - 0.0009 * c(13);
            primeMeridianDeg = 38.3213 + 13.17635815 * d - 1.4e-12 * d * d + 3.5610 * s(1) + 0.1208 * s(2) - 0.0642 * s(3)
                + 0.0158 * s(4) + 0.0252 * s(5) - 0.0066 * s(6) - 0.0047 * s(7) - 0.0046 * s(8) + 0.0028 * s(9) + 0.0052 * s(10)
                + 0.0040 * s(11) + 0.0019 * s(12) - 0.0044 * s(13);
            primeMeridianDeg = std::fmod(primeMeridianDeg, 360.0);
            if (primeMeridianDeg < 0.0) primeMeridianDeg += 360.0;
        }

        void Centric(Body center, Body body, double jd, double out[3])
        {
            if (center == body)
            {
                out[0] = out[1] = out[2] = 0.0;
                return;
            }
            double c[3];
            if (const EphemerisKernel* kernel = g_kernel.load(std::memory_order_acquire))
            {
                if (kernel->Covers(jd))
                {
                    const bool moon = center == Body::Earth && body == Body::Moon, earth = center == Body::Moon && body == Body::Earth;
                    if ((moon || earth) && kernel->MoonFromEarth(jd, out))
                    {
                        if (earth) for (int k = 0; k < 3; ++k) out[k] = -out[k];
                        return;
                    }
                    if (kernel->Barycentric(body, jd, out) && kernel->Barycentric(center, jd, c))
                    {
                        for (int k = 0; k < 3; ++k) out[k] -= c[k];
                        return;
                    }
                }
            }
            MoonCentricLow(body, jd, out);
            if (center == Body::Moon) return;
            MoonCentricLow(center, jd, c);
            for (int k = 0; k < 3; ++k) out[k] -= c[k];
        }

        void Orientation(Body body, double jd, double& poleRaDeg, double& poleDecDeg, double& primeMeridianDeg)
        {
            if (body == Body::Moon) { MoonOrientation(jd, poleRaDeg, poleDecDeg, primeMeridianDeg); return; }
            const BodyInfo& info = Info(body);
            poleRaDeg = info.poleRa;
            poleDecDeg = info.poleDec;
            primeMeridianDeg = std::fmod(info.w0 + info.wRate * (jd - JulianDateJ2000), 360.0);
            if (primeMeridianDeg < 0.0) primeMeridianDeg += 360.0;
        }
    }
}
