#pragma once

// Kaya alanı (Scene.h, RockFieldComponent): arazi küresinin yüzeyine belirlenimci olarak saçılan kayalar.
//
// BOY DAĞILIMI (Golombek & Rapp 1997, "Size-frequency distributions of rocks on Mars and Earth analog sites", JGR 102, 4117):
//   çapı D'den büyük kayaların kapladığı alan oranı F(>D) = k e^(−q D), q(k) = 1,79 + 0,152 / k  (1/m).
//   Birim alandaki sayı bundan çıkar (kaya D çaplı daire kaplar): dn/dD = 4 k q e^(−q D) / (π D²).
//   Bağıntı Mars ve Dünya sahalarından uydurulmuştur; Ay'da da kaya bolluğu için kullanılır (Bandfield ve ark. 2011, JGR 116).
// YERLEŞİM: küp-küre (PlanetRenderer ile aynı tanjant eşlemesi) boy sınıfı başına hücrelere bölünür. Hücredeki kaya sayısı Poisson
//   dağılımlıdır (düzgün rastgele nokta süreci), çap ters dönüşümle örneklenir. Hücrenin dizisi (tohum, sınıf, yüz, i, j) ile
//   tohumlanır: aynı yer her gelişte aynı kayaları verir, hücreler birbirinden bağımsız üretilir.
// Yükseklik CraterTerrain::Height'tandır: kaya çarpışma yüzeyine oturur. Kayaların kendisi çarpışmaz.

#include "../Scene/Scene.h"
#include "CraterTerrain.h"

#include <cstdint>
#include <vector>

namespace Nebula::RockField
{
    struct Rock
    {
        double position[3] = { 0, 0, 0 };       // cisim merkezine göre, yerel eksende (m): modelin kökeni
        float rotation[4] = { 0, 0, 0, 1 };     // model → yerel eksen (x, y, z, w)
        float diameter = 0.0f;                  // m
        float tone = 1.0f;                      // albedo çarpanı
        uint32_t shape = 0;                     // model seçimi için rastgele sayı
    };

    struct Cell
    {
        int sizeClass = 0, face = 0;
        int64_t i = 0, j = 0;
        bool operator<(const Cell& o) const
        {
            if (sizeClass != o.sizeClass) return sizeClass < o.sizeClass;
            if (face != o.face) return face < o.face;
            return i != o.i ? i < o.i : j < o.j;
        }
    };

    // q(k), 1/m.
    double DecayRate(double coverage);
    // Çapı [low, high] aralığındaki kayaların sayısı (1/m²).
    double NumberDensity(double coverage, double low, double high);

    // Boy sınıfları: [min·2ᶜ, min·2ᶜ⁺¹), sonuncusu maxDiameter'da biter.
    int ClassCount(const RockFieldComponent& field);
    void ClassRange(const RockFieldComponent& field, int sizeClass, double& low, double& high);
    // Küp yüzü kenarındaki hücre sayısı: hücre başına ortalama ~16 kaya (en az 2 m, en çok 200 m kenar).
    int64_t CellsPerFace(const RockFieldComponent& field, int sizeClass, double radius);

    // Merkez yönü çevresindeki `reach` metrelik daireye değen hücreler.
    void CellsAround(const RockFieldComponent& field, int sizeClass, double radius, const double direction[3], double reach, std::vector<Cell>& out);
    // Hücrenin kayaları. Kayasız bölgeler (clearings) ve arazi tesviyeleri (pads, düz kısım) atlanır.
    void Build(const RockFieldComponent& field, const CraterTerrain::Shape& terrain, const Cell& cell, std::vector<Rock>& out);
}
