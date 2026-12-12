#pragma once

// Fiziksel malzeme: bir nesnenin yapıldığı madde. Fizik için yoğunluk, sürtünme ve sekme; görünüm için PBR malzemesi.
//
// Kaynaklar:
//  - Yoğunluk ρ (20 °C, buz 0 °C): CRC Handbook of Chemistry and Physics (Haynes, 97. bs.), "Density of Various Solids".
//    Ahşap, beton, tuğla gibi doğal/karışım maddelerde tablo bir aralık verir; aralığın orta değeri alınır.
//  - Kinetik sürtünme μ: Serway & Jewett, "Physics for Scientists and Engineers", Tablo 5.1 (kuru yüzey çiftleri).
//  - Sekme katsayısı e ve sürtünme μ gerçekte bir malzeme ÇİFTİNİN özelliğidir; buradaki değerler malzemenin kendi
//    cinsiyle (ya da tabloda verilen çiftle) çarpışması için temsilî değerlerdir. Oyun modu çözücüsü iki nesnenin
//    değerlerini Box2D kuralıyla birleştirir: μ = √(μA μB), e = max(eA, eB). Fizik modunda e sahne ayarıdır.
//  - Metallerin taban rengi (F0, doğrusal): Akenine-Möller ve ark., "Real-Time Rendering", 4. bs., Tablo 9.2.

#include "SurfaceMaterial.h"

#include <string>
#include <vector>

namespace Nebula
{
    struct PhysicalMaterial
    {
        std::string id;              // dosyalarda kullanılan kalıcı kimlik (ör. "steel")
        std::string name;            // görünen ad
        double density = 1000.0;     // kg/m³
        double friction = 0.5;       // kinetik sürtünme katsayısı μ
        double restitution = 0.5;    // sekme katsayısı e
        SurfaceMaterial look;        // önerilen görünüm (sRGB taban rengi)
        std::string source;          // değerlerin dayandığı kaynak / not
    };

    class PhysicalMaterialDatabase
    {
    public:
        // Yerleşik malzemeler (değiştirilemez).
        static const PhysicalMaterialDatabase& BuiltIn();

        const PhysicalMaterial* Find(const std::string& id) const;
        const std::vector<PhysicalMaterial>& All() const { return m_materials; }

        void Add(PhysicalMaterial material);

    private:
        std::vector<PhysicalMaterial> m_materials;
    };

    // Doğrusal → sRGB (IEC 61966-2-1 aktarım işlevi); malzeme tablolarındaki doğrusal değerleri renk seçiciye taşır.
    float LinearToSrgb(float linear);
}
