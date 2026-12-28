#include "ImageryPyramid.h"

#include "ImageLoader.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace Nebula
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
    }

    bool ImageryPyramid::Open(const std::string& directory, std::string* error)
    {
        m_dir = directory;
        m_tile = 0;
        m_maxLevel = -1;
        m_exists.clear();
        m_files.clear();
        const fs::path root = fs::u8path(directory);
        std::ifstream in(root / "pafta.txt");
        if (!in)
        {
            if (error) *error = "pafta.txt bulunamadı: " + directory;
            return false;
        }
        std::string line;
        int tile = 0;
        while (std::getline(in, line))
        {
            std::istringstream s(line);
            std::string key;
            s >> key;
            if (key == "tile") s >> tile;
            else if (key == "ellipsoid") s >> m_a >> m_b;
        }
        if (tile <= 0 || !(m_a > 0.0) || !(m_b > 0.0))
        {
            if (error) *error = "pafta.txt geçersiz: " + directory;
            return false;
        }
        std::error_code ec;
        for (int z = 0; z <= 24; ++z)
        {
            const fs::path dir = root / std::to_string(z);
            if (!fs::is_directory(dir, ec)) continue;
            for (const fs::directory_entry& f : fs::directory_iterator(dir, ec))
            {
                const std::string stem = f.path().stem().u8string(), ext = f.path().extension().u8string();
                if (ext != ".jpg" && ext != ".png") continue;
                int x = -1, y = -1;
                char sep = 0;
                std::istringstream s(stem);
                if (!(s >> x >> sep >> y) || sep != '_' || x < 0 || y < 0) continue;
                const uint64_t k = Key(z, x, y);
                m_exists.insert(k);
                m_files[k] = f.path().u8string();
                m_maxLevel = std::max(m_maxLevel, z);
            }
        }
        if (m_maxLevel < 0)
        {
            if (error) *error = "pafta yok: " + directory;
            return false;
        }
        m_tile = tile;
        return true;
    }

    double ImageryPyramid::GeodeticLatitude(double geocentricRad) const
    {
        if (m_a == m_b) return geocentricRad;
        const double k = (m_a / m_b) * (m_a / m_b);
        return std::atan2(std::sin(geocentricRad) * k, std::cos(geocentricRad));
    }

    double ImageryPyramid::GeodeticLatitudeFromSine(double sinGeocentric) const
    {
        const double s = std::clamp(sinGeocentric, -1.0, 1.0);
        return std::atan2(s * (m_a / m_b) * (m_a / m_b), std::sqrt(1.0 - s * s));
    }

    int ImageryPyramid::LevelFor(double texelRad) const
    {
        // Düzey z'de piksel açısı π / (2^z W). İstenen ≥ piksel açısı olan en kaba düzey.
        if (!(texelRad > 0.0)) return m_maxLevel;
        const double z = std::ceil(std::log2(Pi / (double(m_tile) * texelRad)));
        return std::clamp(int(z), 0, m_maxLevel);
    }

    int ImageryPyramid::FinestAt(double lonRad, double latRad) const
    {
        double lon = std::fmod(lonRad * 180.0 / Pi + 180.0, 360.0);
        if (lon < 0.0) lon += 360.0;
        const double colat = std::clamp(90.0 - latRad * 180.0 / Pi, 0.0, 180.0);
        for (int z = m_maxLevel; z >= 0; --z)
        {
            const double span = std::ldexp(180.0, -z);
            if (m_exists.count(Key(z, std::min(int(lon / span), (2 << z) - 1), std::min(int(colat / span), (1 << z) - 1)))) return z;
        }
        return -1;
    }

    double ImageryPyramid::PixelAngle(int level) const { return std::ldexp(Pi / double(std::max(m_tile, 1)), -level); }

    std::shared_ptr<const ImageryPyramid::Tile> ImageryPyramid::Get(int z, int x, int y) const
    {
        const uint64_t k = Key(z, x, y);
        if (!m_exists.count(k)) return nullptr;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            for (;;)
            {
                auto it = m_cache.find(k);
                if (it != m_cache.end())
                {
                    m_lru.splice(m_lru.begin(), m_lru, it->second.second);
                    return it->second.first;
                }
                if (m_loading.insert(k).second) break;   // çözmek bu iş parçacığına düştü
                m_loaded.wait(lock);
            }
        }
        // Çözme kilit dışında. Kayıt her çıkışta (hata fırlatılsa da) silinir: bekleyen takılı kalmaz.
        struct Release
        {
            const ImageryPyramid& owner;
            uint64_t key;
            ~Release()
            {
                { std::lock_guard<std::mutex> lock(owner.m_mutex); owner.m_loading.erase(key); }
                owner.m_loaded.notify_all();
            }
        } release{ *this, k };
        auto tile = std::make_shared<Tile>();
        Assets::Image img;
        if (Assets::LoadImageFile(m_files.at(k), img))
        {
            tile->w = img.width;
            tile->h = img.height;
            tile->rgba = std::move(img.rgba);
        }
        std::lock_guard<std::mutex> lock(m_mutex);
        m_lru.push_front(k);
        m_cache.emplace(k, std::make_pair(std::shared_ptr<const Tile>(tile), m_lru.begin()));
        while (m_cache.size() > CacheTiles)
        {
            m_cache.erase(m_lru.back());
            m_lru.pop_back();
        }
        return tile;
    }

    bool ImageryPyramid::Sample(double lonRad, double latRad, double texelRad, float rgb[3], Cursor* cursor) const
    {
        if (!Valid()) return false;
        double lon = lonRad * 180.0 / Pi + 180.0;
        if (lon < 0.0 || lon >= 360.0) lon = std::fmod(lon, 360.0);
        if (lon < 0.0) lon += 360.0;                       // [0, 360): 180° B'den doğuya
        const double colat = std::clamp(90.0 - latRad * 180.0 / Pi, 0.0, 180.0);   // 90° K'den güneye
        double acc = 0.0, c[3] = { 0.0, 0.0, 0.0 };
        int finest;
        if (cursor)
        {
            if (cursor->texel != texelRad) { cursor->texel = texelRad; cursor->finest = LevelFor(texelRad); }
            finest = cursor->finest;
        }
        else finest = LevelFor(texelRad);
        double span = std::ldexp(180.0, -finest);
        for (int z = finest; z >= 0 && acc < 0.998; --z, span *= 2.0)
        {
            const int nx = 2 << z, ny = 1 << z;
            const int x = std::min(int(lon / span), nx - 1), y = std::min(int(colat / span), ny - 1);
            Cursor::Entry local;
            Cursor::Entry& entry = cursor && z < 24 ? cursor->level[z] : local;
            if (entry.x != x || entry.y != y) entry = { x, y, Get(z, x, y) };
            const Tile* t = entry.tile.get();
            if (!t || t->w == 0) continue;
            // Pafta içi çift doğrusal (piksel merkezli, kenarda sıkıştırılır).
            const double fx = (lon / span - x) * t->w - 0.5, fy = (colat / span - y) * t->h - 0.5;
            const int x0 = std::clamp(int(std::floor(fx)), 0, int(t->w) - 1), y0 = std::clamp(int(std::floor(fy)), 0, int(t->h) - 1);
            const int x1 = std::min(x0 + 1, int(t->w) - 1), y1 = std::min(y0 + 1, int(t->h) - 1);
            const double ax = std::clamp(fx - x0, 0.0, 1.0), ay = std::clamp(fy - y0, 0.0, 1.0);
            double p[4] = { 0, 0, 0, 0 };
            const int xs[2] = { x0, x1 }, ys[2] = { y0, y1 };
            const double wx[2] = { 1.0 - ax, ax }, wy[2] = { 1.0 - ay, ay };
            for (int j = 0; j < 2; ++j)
                for (int i = 0; i < 2; ++i)
                {
                    const uint8_t* q = &t->rgba[(size_t(ys[j]) * t->w + xs[i]) * 4];
                    const double wa = wx[i] * wy[j] * q[3] * (1.0 / 255.0);
                    // Önceden çarpılmış saydamlık: veri dışı piksellerin rengi karışmaz.
                    for (int k = 0; k < 3; ++k) p[k] += wa * q[k] * (1.0 / 255.0);
                    p[3] += wa;
                }
            // Önden arkaya birleştirme (Porter & Duff "over").
            for (int k = 0; k < 3; ++k) c[k] += (1.0 - acc) * p[k];
            acc += (1.0 - acc) * p[3];
        }
        if (acc <= 1e-6) return false;
        for (int k = 0; k < 3; ++k) rgb[k] = float(std::clamp(c[k] / acc, 0.0, 1.0));
        return true;
    }
}
