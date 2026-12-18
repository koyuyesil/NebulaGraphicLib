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
//   - Nokta yayılım işlevi (PSF): her yıldız ekranda yıldız başına bir dörtgenle, normalize Gauss çekirdeği
//     w(r) = exp(−r²/2σ²) / (2πσ²) (piksel, 3σ'da kesilir ve yeniden normalize edilir) ile çizilir; toplam akı korunur,
//     alt piksel konumu doğru örneklenir. Parlak yıldızların hâlesi post-process bloom zincirinden gelir.
//   - Özdevinim: katalog konumları J2000.0 içindir; sahne tarihine uzay hareketi vektörüyle taşınır
//     p(t) = norm(p + (μα* ê_α + μδ ê_δ) t) (Meeus, "Astronomical Algorithms" bölüm 21; ESA Hipparcos Cilt 1 §1.2.8).
//   - Arka plan (isteğe bağlı): sönük yıldızlar ve Samanyolu ışığı, J2000 ekvator koordinatlarında eşdikdörtgen HDR
//     dokusundan (NASA SVS "Deep Star Maps 2020", milkyway_2020: Hipparcos/Tycho yıldızları çıkarılmış Gaia DR2 haritası).
//     Gök küresine birim küp ile çizilir, her pikselde yön → (α, δ) → doku. Parlaklık: dokunun kuzey gök kutbundaki
//     ortalama ışıklılığı ölçülen tümleşik yıldız ışığına eşitlenir (63 S10(V) = 23,28 V mag/arcsec², Nawar ve ark.;
//     1 S10 = 27,78 mag/arcsec², Leinert ve ark. 1998). Yaklaşık kalibrasyon: ölçüm V < ~11 yıldızları da içerir.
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
        float viewportWidth = 1920.0f, viewportHeight = 1080.0f;   // piksel (PSF dörtgenleri)
        float psfSigmaPx = 0.8f;          // PSF standart sapması (piksel)
        double epochJd = 2451545.0;       // özdevinim için tarih (Jülyen günü)
        std::string backgroundPath;       // mutlak yol, Radiance .hdr (boş: arka plan yok)
        float backgroundNcpMag = 23.28f;  // kuzey gök kutbunda tümleşik yıldız ışığı (V mag/arcsec²)
    };

    struct StarRecord { float raDeg, decDeg, vmag, bv; float pmRa = 0.0f, pmDec = 0.0f; };   // pm: ″/yıl (μα·cosδ, μδ)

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
        // J2000.0 konumu + özdevinim → jd tarihindeki birim yön (J2000 ekvator eksenleri).
        static void ApparentDirection(const StarRecord& star, double jd, double out[3]);
        // Eşdikdörtgen gök haritası (u = 0,5 − α/2π, v = 0,5 − δ/π) için kuzey gök kutbu kapağının (δ > 80°) alan
        // ağırlıklı ortalama ışıklılığı (Rec. 709 Y). rgb: width × height × 3.
        static double PolarCapLuminance(const float* rgb, int width, int height, double minDecDeg = 80.0);
        // J2000 ekvator birim vektörü → yerel sahne (+X doğu, +Y başucu, +Z güney; kuzey −Z). out: satır ana 3×3, dönme (det +1).
        static void CelestialToLocal(double poleRaDeg, double poleDecDeg, double latitudeDeg, double localAngleDeg, double out[9]);

    private:
        bool Load(Renderer& renderer, const std::string& path, double jd);
        bool LoadBackground(Renderer& renderer, const std::string& path);

        std::shared_ptr<Material> m_material;
        std::shared_ptr<Mesh> m_mesh;
        std::vector<StarRecord> m_records;
        std::string m_loadedPath;
        double m_meshJd = 0.0;
        std::string m_error;
        size_t m_count = 0;
        // Arka plan (Samanyolu)
        std::shared_ptr<Material> m_backgroundMaterial;
        std::shared_ptr<Mesh> m_cube;
        std::shared_ptr<Texture> m_background;
        std::string m_backgroundPath;
        double m_backgroundNcpLuminance = 0.0;
    };
}
