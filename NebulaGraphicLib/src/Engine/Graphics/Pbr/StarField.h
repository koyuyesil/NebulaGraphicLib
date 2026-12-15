#pragma once

// Yıldız alanı: gerçek yıldız kataloğundan (Yale Bright Star Catalogue, 5. bs.; Hoffleit & Warren 1991) gök küresi.
//
// Her yıldız bir nokta ışık kaynağıdır ve tek piksele düşer:
//   - Parlaklık: görünür kadir m'den aydınlanma E = E₀ · 10^(−0,4 m) (Pogson ölçeği). E₀, Güneş'in görünür kadirine
//     (V = −26,74, Allen's Astrophysical Quantities) göre sahnedeki Güneş ışınımından türetilir; böylece yıldızlar
//     Güneş ile aynı fiziksel ölçektedir. Pikselin ışıklılığı L = E / Ω_piksel (nokta kaynağın tüm akısı bir pikselde).
//   - Renk: B−V renk indisinden etkin sıcaklık (Ballesteros 2012, EPL 97, 34008), Planck yasası × CIE 1931 renk
//     eşleme fonksiyonları (Wyman, Sloan & Shirley 2013 çok-loblu analitik yaklaşımı) → XYZ → doğrusal sRGB.
//   - Konum: J2000 ekvator koordinatlarından, gök cisminin dönme kutbu (IAU WGCCRE) + yerel enlem + yerel dönme açısı
//     ile yerel ufuk sistemine (Meeus, "Astronomical Algorithms" bölüm 13). Sahne: +X doğu, +Y başucu, +Z kuzey.
//   - Çizim: yalnız dönme içeren görüş matrisiyle (kamera konumu yok: sonsuz uzaklık), derinliksiz ve toplamalı
//     karışımla, uzak gök cisimlerinden ve sahneden önce (onlar yıldızları örter).
// Gözün/kameranın Güneş aydınlığındaki pozlaması sönük yıldızları göstermez (Apollo fotoğraflarında yıldız yoktur);
// bu yüzden yalnız yıldızlara uygulanan ek pozlama (EV) parametresi vardır. 0 EV fiziksel olarak tutarlı ölçektir.

#include "../Renderer/Renderer.h"

#include <memory>
#include <string>
#include <vector>

namespace Nebula::Pbr
{
    struct StarSettings
    {
        bool enabled = false;
        std::string catalogPath;          // mutlak yol (CSV: ra_deg, dec_deg, vmag, b_v)
        float exposureEV = 0.0f;          // yalnız yıldızlara ek pozlama; 0: Güneş ile aynı fiziksel ölçek
        float poleRaDeg = 0.0f;           // gök cisminin kuzey dönme kutbu, J2000 (Dünya: 0, 90)
        float poleDecDeg = 90.0f;
        float latitudeDeg = 0.0f;         // gözlemcinin enlemi
        float localAngleDeg = 0.0f;       // yerel meridyenin kutup düğümünden açısı (Dünya'da yerel yıldız zamanı)
        float sunIrradiance = 3.0f;       // sahnedeki Güneş ışınımının ışıklılık (Y) bileşeni, doğrusal
        float pixelSolidAngle = 1e-6f;    // sr: (2·tan(fovY/2) / yükseklik_px)²
        float viewProjection[16] = {};    // izdüşüm × (yalnız dönme) görüş, sütun ana
        bool preExposed = false;          // kare dokusundaki ön pozlama uygulanır (PbrRenderer doldurur)
    };

    struct StarRecord { float raDeg, decDeg, vmag, bv; };

    class StarField
    {
    public:
        void Initialize(Renderer& renderer);
        void Shutdown();
        void Draw(Renderer& renderer, const StarSettings& settings);
        size_t Count() const { return m_count; }
        const std::string& LastError() const { return m_error; }

        // Test edilebilir parçalar.
        static bool ParseCatalog(const std::string& text, std::vector<StarRecord>& out, std::string* error);
        // B−V → etkin sıcaklık (K), Ballesteros 2012.
        static double TemperatureFromBV(double bv);
        // Kara cisim rengi, doğrusal sRGB, ışıklılık Y = 1 (gamut dışı negatif bileşenler 0'a kırpılır).
        static void BlackbodyRgb(double kelvin, float rgb[3]);
        // J2000 ekvator birim vektörü → yerel sahne (+X doğu, +Y başucu, +Z güney; kuzey −Z). out: satır ana 3×3, dönme (det +1).
        static void CelestialToLocal(double poleRaDeg, double poleDecDeg, double latitudeDeg, double localAngleDeg, double out[9]);

    private:
        bool Load(Renderer& renderer, const std::string& path);

        std::shared_ptr<Material> m_material;
        std::shared_ptr<Mesh> m_mesh;
        std::string m_loadedPath;
        std::string m_error;
        size_t m_count = 0;
    };
}
