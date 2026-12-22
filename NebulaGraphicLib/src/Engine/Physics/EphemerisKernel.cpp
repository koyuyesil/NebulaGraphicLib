#include "EphemerisKernel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace Nebula
{
    namespace
    {
        constexpr double Day = 86400.0;
        constexpr int EarthMoonBarycenter = 3, Moon = 301, Earth = 399;

        int NaifTarget(Ephemeris::Body body)
        {
            static const int ids[] = { 10, 1, 2, Earth, Moon, 4, 5, 6, 7, 8 };   // Ephemeris::Body sırası
            return ids[static_cast<int>(body)];
        }
    }

    double EphemerisKernel::TdbMinusUtc(double jdUtc)
    {
        // TAI − UTC (s) ve yürürlüğe girdiği UTC anı (IERS Bulletin C).
        struct Leap { double jd; int seconds; };
        static const Leap table[] = {
            { 2441317.5, 10 }, { 2441499.5, 11 }, { 2441683.5, 12 }, { 2442048.5, 13 }, { 2442413.5, 14 }, { 2442778.5, 15 },
            { 2443144.5, 16 }, { 2443509.5, 17 }, { 2443874.5, 18 }, { 2444239.5, 19 }, { 2444786.5, 20 }, { 2445151.5, 21 },
            { 2445516.5, 22 }, { 2446247.5, 23 }, { 2447161.5, 24 }, { 2447892.5, 25 }, { 2448257.5, 26 }, { 2448804.5, 27 },
            { 2449169.5, 28 }, { 2449534.5, 29 }, { 2450083.5, 30 }, { 2450630.5, 31 }, { 2451179.5, 32 }, { 2453736.5, 33 },
            { 2454832.5, 34 }, { 2456109.5, 35 }, { 2457204.5, 36 }, { 2457754.5, 37 } };
        if (jdUtc < table[0].jd) return 40.0;
        int leap = table[0].seconds;
        for (const Leap& l : table) if (jdUtc >= l.jd) leap = l.seconds;
        return 32.184 + leap;
    }

    std::shared_ptr<const EphemerisKernel> EphemerisKernel::Load(const std::string& path, std::string* error)
    {
        const auto fail = [&](const char* why) -> std::shared_ptr<const EphemerisKernel> {
            if (error) *error = path + ": " + why;
            return nullptr;
        };
        std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
        if (!in) return fail("efemeris dosyası açılamadı");
        char magic[8];
        uint32_t count = 0, reserved = 0;
        const auto read = [&](void* to, size_t bytes) { return static_cast<bool>(in.read(static_cast<char*>(to), static_cast<std::streamsize>(bytes))); };
        if (!read(magic, 8) || std::memcmp(magic, "NEPH0001", 8) != 0 || !read(&count, 4) || !read(&reserved, 4) || count == 0 || count > 64)
            return fail("efemeris biçimi tanınmadı");
        auto kernel = std::make_shared<EphemerisKernel>();
        for (uint32_t i = 0; i < count; ++i)
        {
            int32_t ids[2];
            double times[2];
            uint32_t sizes[2];
            if (!read(ids, 8) || !read(times, 16) || !read(sizes, 8) || !(times[1] > 0.0) || sizes[0] == 0 || sizes[0] > 1000000 || sizes[1] < 2 || sizes[1] > 64)
                return fail("bozuk parça başlığı");
            Segment s;
            s.target = ids[0]; s.center = ids[1];
            s.start = times[0]; s.interval = times[1];
            s.count = sizes[0]; s.coefficients = sizes[1];
            kernel->m_segments.push_back(std::move(s));
        }
        double first = -HUGE_VAL, last = HUGE_VAL;
        for (Segment& s : kernel->m_segments)
        {
            s.data.resize(static_cast<size_t>(s.count) * 3 * s.coefficients);
            if (!read(s.data.data(), s.data.size() * sizeof(double))) return fail("dosya eksik");
            first = std::max(first, s.start);
            last = std::min(last, s.start + s.interval * s.count);
        }
        for (int id : { 10, 1, 2, EarthMoonBarycenter, Moon, Earth, 4, 5, 6, 7, 8 })
            if (!kernel->Find(id)) return fail("eksik gök cismi");
        // Bir günlük pay: UTC–TDB farkı ve merkezi farklar aralığın dışına taşmaz.
        kernel->m_firstJd = Ephemeris::JulianDateJ2000 + first / Day + 1.0;
        kernel->m_lastJd = Ephemeris::JulianDateJ2000 + last / Day - 1.0;
        return kernel;
    }

    const EphemerisKernel::Segment* EphemerisKernel::Find(int target) const
    {
        for (const Segment& s : m_segments) if (s.target == target) return &s;
        return nullptr;
    }

    bool EphemerisKernel::Evaluate(const Segment& s, double seconds, double out[3])
    {
        const double at = (seconds - s.start) / s.interval;
        if (!(at >= 0.0) || at > s.count) return false;
        const unsigned index = std::min(static_cast<unsigned>(at), s.count - 1);
        const double tau = 2.0 * (at - index) - 1.0;
        const double* c = &s.data[static_cast<size_t>(index) * 3 * s.coefficients];
        for (int axis = 0; axis < 3; ++axis, c += s.coefficients)
        {
            double b1 = 0.0, b2 = 0.0;
            for (unsigned k = s.coefficients - 1; k > 0; --k)
            {
                const double b0 = 2.0 * tau * b1 - b2 + c[k];
                b2 = b1;
                b1 = b0;
            }
            out[axis] = (tau * b1 - b2 + c[0]) * 1000.0;
        }
        return true;
    }

    bool EphemerisKernel::MoonFromEarth(double jd, double out[3]) const
    {
        const double t = (jd - Ephemeris::JulianDateJ2000) * Day + TdbMinusUtc(jd);
        double moon[3], earth[3];
        if (!Covers(jd) || !Evaluate(*Find(Moon), t, moon) || !Evaluate(*Find(Earth), t, earth)) return false;
        for (int k = 0; k < 3; ++k) out[k] = moon[k] - earth[k];
        return true;
    }

    bool EphemerisKernel::Barycentric(Ephemeris::Body body, double jd, double out[3]) const
    {
        const double t = (jd - Ephemeris::JulianDateJ2000) * Day + TdbMinusUtc(jd);
        const Segment* s = Find(NaifTarget(body));
        if (!Covers(jd) || !Evaluate(*s, t, out)) return false;
        if (s->center == EarthMoonBarycenter)
        {
            double b[3];
            if (!Evaluate(*Find(EarthMoonBarycenter), t, b)) return false;
            for (int k = 0; k < 3; ++k) out[k] += b[k];
        }
        return true;
    }
}
