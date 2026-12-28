#pragma once

// Kademeli (çok çözünürlüklü) gezegen görüntüsü: coğrafi (eşdikdörtgen, EPSG:4326 benzeri) pafta piramidi.
//
// YÖNTEM: görüntü piramidi / pafta düzeni (Cozzi & Ring, "3D Engine Design for Virtual Globes", 2011, böl. 12–13;
// OGC WMTS / TMS "geodetic" düzeni): z düzeyinde pafta açısı 180° / 2^z; x ∈ [0, 2^(z+1)) 180° B'den doğuya,
// y ∈ [0, 2^z) 90° K'den güneye. Her pafta W × W piksel; düzey seçimi W'ye göre yapılır, dosyanın kendi
// boyu farklı olabilir (ör. z6 675 piksel: kaynak çözünürlüğü yeniden örneklenmeden) (piksel merkezli: boylam = −180 + açı (x + (i + ½)/W)).
// Paftalar seyrek olabilir (ör. yalnız fırlatma sahası çevresinde ince düzeyler); saydam pikseller "veri yok"tur.
// Örnekleme: istenen teksel açısına yeten en ince düzeyden başlanır, saydamlık önden arkaya birleştirilerek kaba
// düzeylere inilir (eksik ya da saydam yerde bir kaba düzey görünür). Taban düzeyleri (z ≤ 3) eksiksiz olmalıdır.
//
// Klasör düzeni: <klasör>/pafta.txt ve <klasör>/<z>/<x>_<y>.jpg|png. pafta.txt satırları:
//   tile <W>                    pafta kenarı (piksel)
//   ellipsoid <a> <b>           enlemler bu elipsoide göre JEODEZİK (m); yoksa küre (jeosentrik = jeodezik)
// Arka iş parçacıklarından aynı anda örneklenebilir (önbellek kilitli).

#include <condition_variable>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Nebula
{
    class ImageryPyramid
    {
    public:
        bool Open(const std::string& directory, std::string* error = nullptr);
        bool Valid() const { return m_tile > 0; }
        int MaxLevel() const { return m_maxLevel; }
        int TileSize() const { return m_tile; }

        // Jeosentrik enlem (birim yönden: asin z) → paftaların jeodezik enlemi: tan φ = tan ψ (a/b)² (yüzeydeki nokta).
        double GeodeticLatitude(double geocentricRad) const;
        double GeodeticLatitudeFromSine(double sinGeocentric) const;   // aynısı, sin ψ verilince (birim yönün z'si)

        // lon, lat: radyan (jeodezik). texelRad: istenen teksel açısı. rgb: sRGB [0, 1]. Hiç veri yoksa false.
        // cursor: ardışık örneklerin paftası (düzey başına sonuncusu); aynı paftada önbellek kilidine hiç gidilmez.
        struct Tile { uint32_t w = 0, h = 0; std::vector<uint8_t> rgba; };
        struct Cursor { double texel = -1.0; int finest = 0; struct Entry { int x = -1, y = -1; std::shared_ptr<const Tile> tile; }; Entry level[24]; };
        bool Sample(double lonRad, double latRad, double texelRad, float rgb[3], Cursor* cursor = nullptr) const;

        // Düzey seçimi: paftanın piksel açısı texelRad'ı aşmayan en kaba düzey (en ince mevcut düzeyle sınırlı).
        int LevelFor(double texelRad) const;

        // O noktayı örten en ince paftanın düzeyi (dosya açılmaz); yoksa −1. PixelAngle: düzeyin piksel açısı (rad).
        int FinestAt(double lonRad, double latRad) const;
        double PixelAngle(int level) const;

    private:
        static uint64_t Key(int z, int x, int y) { return (uint64_t(z) << 48) | (uint64_t(uint32_t(x)) << 24) | uint64_t(uint32_t(y)); }
        std::shared_ptr<const Tile> Get(int z, int x, int y) const;

        std::string m_dir;
        int m_tile = 0, m_maxLevel = -1;
        double m_a = 1.0, m_b = 1.0;
        std::unordered_set<uint64_t> m_exists;
        std::unordered_map<uint64_t, std::string> m_files;

        // LRU önbellek (çözülmüş RGBA)
        static constexpr size_t CacheTiles = 128;
        mutable std::mutex m_mutex;
        mutable std::condition_variable m_loaded;
        mutable std::unordered_set<uint64_t> m_loading;   // şu an çözülen paftalar: aynı paftayı isteyen öteki iş parçacığı bekler
        mutable std::list<uint64_t> m_lru;
        mutable std::unordered_map<uint64_t, std::pair<std::shared_ptr<const Tile>, std::list<uint64_t>::iterator>> m_cache;
    };
}
