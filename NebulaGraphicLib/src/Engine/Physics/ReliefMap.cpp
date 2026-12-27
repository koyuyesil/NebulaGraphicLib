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
        std::map<std::string, std::shared_ptr<const ReliefPatch>> g_patches;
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
        // Fizik şekli her adımda yeniden kurar: son sorgu iş parçacığı başına hatırlanır (anahtar metni ve kilit gerekmez).
        // Önbellekteki harita değişmediği için kayıt bayatlamaz; başarısız yükleme hatırlanmaz.
        struct Recent { std::string path; double base = 0.0, scale = 0.0; std::shared_ptr<const ReliefMap> map; };
        thread_local Recent recent;
        if (recent.map && recent.base == baseRadius && recent.scale == scale && recent.path == path) return recent.map;
        std::lock_guard<std::mutex> lock(g_cacheMutex);
        namespace fs = std::filesystem;
        const fs::path p = Core::Utf8Path(path);
        const std::string key = p.lexically_normal().u8string() + "|" + std::to_string(baseRadius) + "|" + std::to_string(scale);
        const auto it = g_cache.find(key);
        if (it != g_cache.end())
        {
            recent = { path, baseRadius, scale, it->second };
            return it->second;
        }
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

    bool ReliefPatch::Load(const std::string& path, double baseRadius, double scale, const double window[4], double blend, std::string* error)
    {
        constexpr double Deg = Pi / 180.0;
        const double lonSpan = window[2] - window[0], latSpan = window[3] - window[1];
        if (!(lonSpan > 0.0) || !(lonSpan <= 360.0) || !(latSpan > 0.0) || !(window[1] > -90.0) || !(window[3] < 90.0) || !(blend > 0.0))
        {
            if (error) *error = "Bölgesel yükseklik haritasının penceresi geçersiz: " + path;
            return false;
        }
        uint32_t w = 0, h = 0;
        std::vector<uint16_t> data;
        if (!Assets::LoadGray16File(path, w, h, data, error)) return false;
        if (w < 4 || h < 4)
        {
            if (error) *error = "Bölgesel yükseklik haritası en az 4×4 olmalıdır: " + path;
            return false;
        }
        m_width = w;
        m_height = h;
        m_data = std::move(data);
        m_base = baseRadius;
        m_scale = scale;
        m_west = window[0] * Deg;
        m_south = window[1] * Deg;
        m_lonSpan = lonSpan * Deg;
        m_latSpan = latSpan * Deg;
        // Kuşak pencerenin yarısını aşamaz: karşı kenarların kuşakları örtüşmesin.
        m_blendLat = std::min(blend * Deg, 0.5 * m_latSpan);
        m_blendLon = std::min(blend * Deg / std::cos((window[1] + 0.5 * latSpan) * Deg), 0.5 * m_lonSpan);
        m_sinSouth = std::sin(window[1] * Deg);
        m_sinNorth = std::sin(window[3] * Deg);
        const auto [lo, hi] = std::minmax_element(m_data.begin(), m_data.end());
        const double range = (static_cast<double>(*hi) - static_cast<double>(*lo)) * scale;   // aşım payı: ReliefMap::Load
        m_minRadius = m_base + scale * static_cast<double>(*lo) - 0.28125 * range;
        m_maxRadius = m_base + scale * static_cast<double>(*hi) + 0.28125 * range;
        return true;
    }

    void ReliefPatch::Apply(const double b[3], double& radius, double* dLat, double* dLon) const
    {
        if (m_data.empty() || b[2] <= m_sinSouth || b[2] >= m_sinNorth) return;
        double lon = std::atan2(b[1], b[0]) - m_west;
        lon -= 2.0 * Pi * std::floor(lon / (2.0 * Pi));
        const double lat = std::atan2(b[2], std::sqrt(b[0] * b[0] + b[1] * b[1])) - m_south;
        if (lon >= m_lonSpan || lat <= 0.0 || lat >= m_latSpan) return;

        // Kenara uzaklıktan ağırlık ve türevi (radyan başına).
        const auto edge = [](double at, double span, double band, double& slope) {
            const bool low = at < 0.5 * span;
            const double t = (low ? at : span - at) / band;
            if (t >= 1.0) { slope = 0.0; return 1.0; }
            slope = (low ? 6.0 : -6.0) * t * (1.0 - t) / band;
            return t * t * (3.0 - 2.0 * t);
        };
        double sLat = 0.0, sLon = 0.0;
        const double wLat = edge(lat, m_latSpan, m_blendLat, sLat), wLon = edge(lon, m_lonSpan, m_blendLon, sLon);

        const double kx = m_width / m_lonSpan, ky = m_height / m_latSpan;
        const double x = lon * kx - 0.5, y = (m_latSpan - lat) * ky - 0.5, fx = std::floor(x), fy = std::floor(y);
        double wx[4], dwx[4], wy[4], dwy[4];
        CatmullRom(x - fx, wx, dwx);
        CatmullRom(y - fy, wy, dwy);
        const int64_t i0 = static_cast<int64_t>(fx) - 1, j0 = static_cast<int64_t>(fy) - 1, W = m_width, H = m_height;
        double v = 0.0, vx = 0.0, vy = 0.0;
        for (int r = 0; r < 4; ++r)
        {
            // Pencere dışındaki düğüm kenara sıkıştırılır; orada ağırlık zaten sıfıra iner.
            const uint16_t* line = &m_data[static_cast<size_t>(std::clamp<int64_t>(j0 + r, 0, H - 1) * W)];
            double row = 0.0, rowDx = 0.0;
            for (int c = 0; c < 4; ++c)
            {
                const double s = static_cast<double>(line[std::clamp<int64_t>(i0 + c, 0, W - 1)]);
                row += wx[c] * s;
                rowDx += dwx[c] * s;
            }
            v += wy[r] * row;
            vx += wy[r] * rowDx;
            vy += dwy[r] * row;
        }
        const double w = wLat * wLon, difference = m_base + m_scale * v - radius;
        if (dLat) *dLat += w * (-m_scale * vy * ky - *dLat) + sLat * wLon * difference;
        if (dLon) *dLon += w * (m_scale * vx * kx - *dLon) + wLat * sLon * difference;
        radius += w * difference;
    }

    std::shared_ptr<const ReliefPatch> ReliefPatch::Get(const std::string& path, double baseRadius, double scale, const double window[4],
        double blend, std::string* error)
    {
        if (path.empty()) return nullptr;
        struct Recent { std::string path; double values[7] = {}; std::shared_ptr<const ReliefPatch> patch; };
        thread_local Recent recent;   // ReliefMap::Get'teki gibi
        const double values[7] = { baseRadius, scale, window[0], window[1], window[2], window[3], blend };
        if (recent.patch && std::equal(values, values + 7, recent.values) && recent.path == path) return recent.patch;
        std::lock_guard<std::mutex> lock(g_cacheMutex);
        const std::filesystem::path p = Core::Utf8Path(path);
        std::string key = p.lexically_normal().u8string();
        for (double v : values) key += "|" + std::to_string(v);
        const auto it = g_patches.find(key);
        if (it != g_patches.end())
        {
            recent.path = path;
            std::copy(values, values + 7, recent.values);
            recent.patch = it->second;
            return it->second;
        }
        auto patch = std::make_shared<ReliefPatch>();
        std::string message;
        if (!patch->Load(p.u8string(), baseRadius, scale, window, blend, &message))
        {
            if (error) *error = message;
            g_patches[key] = nullptr;
            return nullptr;
        }
        g_patches[key] = patch;
        return patch;
    }
}
