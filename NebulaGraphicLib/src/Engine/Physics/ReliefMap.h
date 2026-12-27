#pragma once

// Küresel yükseklik haritası (gök cismi topoğrafyası): eşdikdörtgen (enlem/boylam) ızgara, 16 bit işaretsiz değer.
// Yarıçap r = taban + ölçek × değer (m). Ay için NASA CGI Moon Kit / LRO LOLA (Assets/Moon, oyunun Tools/prepare_moon_maps.py):
// taban 1 727 400 m, ölçek 0,5 m.
//
// Örnekleme: Catmull-Rom bikübik ara değerleme (Catmull & Rom 1974; Keys 1981, "Cubic convolution interpolation for
// digital image processing", IEEE TASSP 29). Yüzey C¹ süreklidir: eğim (dolayısıyla normal) her yerde süreklidir;
// en yakın nokta Newton çözümü ve temas eğriliği bunu gerektirir. Türevler ağırlıkların analitik türevinden.
// Izgara düzeni: piksel merkezi boylam = −180° + (i + ½)·360°/W, enlem = 90° − (j + ½)·180°/H. Boylam sarmalanır;
// kutbun ötesindeki satırlar karşı boylamdan (λ + 180°) yansıtılır.
//
// Gövde çerçevesi: x boylam 0 / enlem 0, z kuzey kutbu, y boylam 90° D (IAU / LOLA "Mean Earth" çerçevesi).

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Nebula
{
    class ReliefMap
    {
    public:
        // Dosyadan (16 bit gri PNG) yükler.
        bool Load(const std::string& path, double baseRadius, double scale, std::string* error = nullptr);

        uint32_t Width() const { return m_width; }
        uint32_t Height() const { return m_height; }
        double MinRadius() const { return m_minRadius; }
        double MaxRadius() const { return m_maxRadius; }

        // Gövde çerçevesinde birim yön b için yarıçap (m). dLat / dLon: radyan başına türevler (m/rad).
        double Radius(const double b[3], double* dLat = nullptr, double* dLon = nullptr) const;
        // Enlem/boylam (radyan) ile.
        double RadiusAt(double latitude, double longitude, double* dLat = nullptr, double* dLon = nullptr) const;

        // Paylaşılan önbellek: aynı yol + parametre bir kez yüklenir. Göreli yollar çalışma klasörüne (içerik kökü,
        // Paths::EnterContentRoot) göredir. Yüklenemeyen harita yeniden denenmez (nullptr).
        static std::shared_ptr<const ReliefMap> Get(const std::string& path, double baseRadius, double scale, std::string* error = nullptr);

    private:
        double Value(int64_t i, int64_t j) const;

        uint32_t m_width = 0, m_height = 0;
        std::vector<uint16_t> m_data;
        double m_base = 0.0, m_scale = 1.0;
        double m_minRadius = 0.0, m_maxRadius = 0.0;
    };

    // Bölgesel ince yükseklik haritası: küresel haritanın bir enlem/boylam penceresini daha yüksek çözünürlükle değiştirir
    // (ör. üssün çevresinde LOLA 118 m/piksel). Izgara düzeni ve ara değerleme küresel haritayla aynıdır (eşdikdörtgen, piksel
    // merkezleri yarımda, Catmull-Rom). Pencerenin kenarındaki geçiş kuşağında iki yüzey ağırlıkla karışır:
    // r = r_k + w (r_b − r_k), w = s(t_φ) s(t_λ), s(t) = 3t² − 2t³; kenarda w = w′ = 0 olduğundan yüzey C¹ kalır.
    class ReliefPatch
    {
    public:
        // window: batı, güney, doğu, kuzey (derece; batı < doğu). blend: geçiş kuşağı (derece enlem; boylamda 1 / cos φ ile büyür).
        bool Load(const std::string& path, double baseRadius, double scale, const double window[4], double blend, std::string* error = nullptr);
        double MinRadius() const { return m_minRadius; }
        double MaxRadius() const { return m_maxRadius; }
        // Küresel haritanın yarıçapını (ve radyan başına türevlerini) pencere içindeyse karışımla değiştirir.
        void Apply(const double b[3], double& radius, double* dLat = nullptr, double* dLon = nullptr) const;

        static std::shared_ptr<const ReliefPatch> Get(const std::string& path, double baseRadius, double scale, const double window[4],
            double blend, std::string* error = nullptr);

    private:
        uint32_t m_width = 0, m_height = 0;
        std::vector<uint16_t> m_data;
        double m_base = 0.0, m_scale = 1.0;
        double m_minRadius = 0.0, m_maxRadius = 0.0;
        double m_west = 0.0, m_south = 0.0, m_lonSpan = 0.0, m_latSpan = 0.0, m_blendLat = 0.0, m_blendLon = 0.0;   // radyan
        double m_sinSouth = 0.0, m_sinNorth = 0.0;   // hızlı eleme
    };
}
