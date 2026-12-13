#include "ReliefMap.h"

#include "../Assets/ImageLoader.h"
#include "../Core/Utf8Path.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <mutex>

namespace Nebula
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;

        // Catmull-Rom ağırlıkları (a = −½) ve t'ye göre türevleri.
        void CatmullRom(double t, double w[4], double dw[4])
        {
            const double t2 = t * t, t3 = t2 * t;
            w[0] = 0.5 * (-t3 + 2.0 * t2 - t);
            w[1] = 0.5 * (3.0 * t3 - 5.0 * t2 + 2.0);
            w[2] = 0.5 * (-3.0 * t3 + 4.0 * t2 + t);
            w[3] = 0.5 * (t3 - t2);
            dw[0] = 0.5 * (-3.0 * t2 + 4.0 * t - 1.0);
            dw[1] = 0.5 * (9.0 * t2 - 10.0 * t);
            dw[2] = 0.5 * (-9.0 * t2 + 8.0 * t + 1.0);
            dw[3] = 0.5 * (3.0 * t2 - 2.0 * t);
        }

        std::mutex g_cacheMutex;
        std::map<std::string, std::shared_ptr<const ReliefMap>> g_cache;
    }

    bool ReliefMap::Load(const std::string& path, double baseRadius, double scale, std::string* error)
    {
        uint32_t w = 0, h = 0;
        std::vector<uint16_t> data;
        if (!Assets::LoadGray16File(path, w, h, data, error)) return false;
        if (w < 4 || h < 4 || w != 2 * h)
        {
            if (error) *error = "Eşdikdörtgen yükseklik haritası bekleniyordu (genişlik = 2 × yükseklik): " + path;
            return false;
        }
        m_width = w;
        m_height = h;
        m_data = std::move(data);
        m_base = baseRadius;
        m_scale = scale;
        const auto [lo, hi] = std::minmax_element(m_data.begin(), m_data.end());
        // Bikübik ara değer düğüm değerlerinin dışına taşabilir (Catmull-Rom aşımı). Bir eksende negatif ağırlıkların
        // toplamı N ≤ 1/8 (t = ½), pozitiflerinki 1 + N; iki eksenin çarpım ağırlıklarında negatiflerin toplamı
        // ≤ 2 (1 + N) N = 9/32. Aşım ≤ (9/32) × aralık: sınırlar bu payla genişletilir, çarpışma sınır küresi güvenli kalır.
        const double range = (static_cast<double>(*hi) - static_cast<double>(*lo)) * scale;
        m_minRadius = m_base + scale * static_cast<double>(*lo) - 0.28125 * range;
        m_maxRadius = m_base + scale * static_cast<double>(*hi) + 0.28125 * range;
        return true;
    }

    double ReliefMap::Value(int64_t i, int64_t j) const
    {
        const int64_t W = m_width, H = m_height;
        if (j < 0) { j = -1 - j; i += W / 2; }          // kutbun ötesi: karşı boylam
        else if (j >= H) { j = 2 * H - 1 - j; i += W / 2; }
        i %= W;
        if (i < 0) i += W;
        return static_cast<double>(m_data[static_cast<size_t>(j * W + i)]);
    }

    double ReliefMap::RadiusAt(double latitude, double longitude, double* dLat, double* dLon) const
    {
        if (m_data.empty()) { if (dLat) *dLat = 0.0; if (dLon) *dLon = 0.0; return m_base; }
        // Sürekli ızgara koordinatları (piksel merkezleri tam sayılarda).
        const double x = (longitude + Pi) * (m_width / (2.0 * Pi)) - 0.5;
        const double y = (0.5 * Pi - latitude) * (m_height / Pi) - 0.5;
        const double fx = std::floor(x), fy = std::floor(y);
        double wx[4], dwx[4], wy[4], dwy[4];
        CatmullRom(x - fx, wx, dwx);
        CatmullRom(y - fy, wy, dwy);
        const int64_t i0 = static_cast<int64_t>(fx) - 1, j0 = static_cast<int64_t>(fy) - 1;
        double v = 0.0, vx = 0.0, vy = 0.0;
        const int64_t W = m_width, H = m_height;
        if (j0 >= 0 && j0 + 3 < H)
        {
            // Kutuplardan uzak (sık yol): dört sütunun sarılmış dizini bir kez hesaplanır. Toplama sırası aşağıdakiyle aynı.
            int64_t cols[4];
            for (int a = 0; a < 4; ++a)
            {
                int64_t i = (i0 + a) % W;
                cols[a] = i < 0 ? i + W : i;
            }
            for (int b = 0; b < 4; ++b)
            {
                const uint16_t* line = &m_data[static_cast<size_t>((j0 + b) * W)];
                double row = 0.0, rowDx = 0.0;
                for (int a = 0; a < 4; ++a)
                {
                    const double s = static_cast<double>(line[cols[a]]);
                    row += wx[a] * s;
                    rowDx += dwx[a] * s;
                }
                v += wy[b] * row;
                vx += wy[b] * rowDx;
                vy += dwy[b] * row;
            }
        }
        else
            for (int b = 0; b < 4; ++b)
            {
                double row = 0.0, rowDx = 0.0;
                for (int a = 0; a < 4; ++a)
                {
                    const double s = Value(i0 + a, j0 + b);
                    row += wx[a] * s;
                    rowDx += dwx[a] * s;
                }
                v += wy[b] * row;
                vx += wy[b] * rowDx;
                vy += dwy[b] * row;
            }
        // x = (λ + π) W / 2π  →  dx/dλ = W / 2π;  y = (π/2 − φ) H / π  →  dy/dφ = −H / π.
        if (dLon) *dLon = m_scale * vx * (m_width / (2.0 * Pi));
        if (dLat) *dLat = -m_scale * vy * (m_height / Pi);
        return m_base + m_scale * v;
    }

    double ReliefMap::Radius(const double b[3], double* dLat, double* dLon) const
    {
        const double latitude = std::atan2(b[2], std::sqrt(b[0] * b[0] + b[1] * b[1]));
        const double longitude = std::atan2(b[1], b[0]);
        return RadiusAt(latitude, longitude, dLat, dLon);
    }

    std::shared_ptr<const ReliefMap> ReliefMap::Get(const std::string& path, double baseRadius, double scale, std::string* error)
    {
        if (path.empty()) return nullptr;
        std::lock_guard<std::mutex> lock(g_cacheMutex);
        namespace fs = std::filesystem;
        const fs::path p = Core::Utf8Path(path);
        const std::string key = p.lexically_normal().u8string() + "|" + std::to_string(baseRadius) + "|" + std::to_string(scale);
        const auto it = g_cache.find(key);
        if (it != g_cache.end()) return it->second;
        auto map = std::make_shared<ReliefMap>();
        std::string message;
        if (!map->Load(p.u8string(), baseRadius, scale, &message))
        {
            if (error) *error = message;
            g_cache[key] = nullptr;   // başarısız yükleme her çağrıda yeniden denenmez
            return nullptr;
        }
        g_cache[key] = map;
        return map;
    }
}
