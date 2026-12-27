#pragma once

// Yüzey malzemesi: glTF 2.0 metal-pürüzlülük modeli (Khronos, glTF 2.0 Spec. §3.9 "Materials").
// Yalnız veri: sahne (MeshRenderer), model içe aktarıcı ve varlık kütüphanesi ortak kullanır; çizici GPU'ya çevirir.
// Renkler sRGB'dir (kullanıcı ve dosya biçimleri böyle verir); çizici doğrusal uzaya çevirir.
// Doku yolları: dosya (UTF-8; mutlak ya da proje klasörüne göreli) veya "builtin:<ad>" yordamsal doku.

#include <string>

namespace Nebula
{
    struct SurfaceMaterial
    {
        std::string name;                 // görünen ad (içe aktarılan malzemenin adı); dosyaya yazılmaz
        float baseColor[4] = { 0.8f, 0.8f, 0.8f, 1.0f };
        float metallic = 0.0f;
        float roughness = 0.5f;
        float emissive[3] = { 0.0f, 0.0f, 0.0f };
        float emissiveStrength = 0.0f;    // 0: yayılım yok; HDR: 1 üstü değerler bloom eşiğini aşar
        float normalScale = 1.0f;
        float occlusionStrength = 1.0f;
        float uvScale = 1.0f;             // UV çarpanı; UV'siz mesh'te birim uzunluk başına tekrar
        float alphaCutoff = 0.0f;         // 0: kapalı (opak); glTF alphaMode MASK
        // glTF alphaMode BLEND: baseColor alfası örtme oranıdır (cam: ~0,05). Aynasal yansıma alfayla azalmaz; geçen ışık (1 − α)(1 − F).
        // Opak yüzeylerden sonra uzaktan yakına çizilir, gölge düşürmez.
        bool blend = false;
        bool doubleSided = false;         // true: arka yüzler de çizilir (açık ağlar her zaman iki yüzlüdür)
        std::string baseColorMap;
        std::string metallicRoughnessMap; // G = pürüzlülük, B = metallik
        std::string normalMap;            // teğet uzayı, +Y yukarı (glTF kuralı)
        std::string occlusionMap;         // R
        std::string emissiveMap;
        // Kademeli görüntü (yalnız gezegen yüzeyi, PlanetRenderer): pafta piramidi klasörü (Assets/ImageryPyramid.h).
        // Doluysa her LOD öbeği kendi çözünürlüğüne uyan düzeyden renk dokusu alır; baseColorMap yalnız yedektir.
        std::string imagery;
        // Gece ışıkları piramidi (aynı düzen; yalnız imagery ile): öbek başına ince gece ışığı parlaklığı. Renk tonu
        // emissiveMap'ten (küresel gece dokusu), parlaklık bu piramitten (pan-sharpening, Brovey dönüşümü).
        std::string nightImagery;
        // Yakın plan yüzey ayrıntısı: eğim + albedo dokusu ("builtin:regolith" biçimi, Assets/ProceduralTextures.h) nesne uzayında
        // üç düzlemle, dört ölçekte (detailTile, 13×, 169×, 2197× m) eklenir. Gölgelenmeyi değiştirir, geometriyi değil.
        std::string detailMap;
        float detailTile = 3.0f;          // m: en ince ölçekte bir döşemenin kenarı
        float detailStrength = 1.0f;      // eğim çarpanı
    };
}
