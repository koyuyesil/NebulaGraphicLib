#pragma once

// 3D model içe aktarma: Wavefront OBJ (+ MTL) ve glTF 2.0 (.gltf / .glb).
//
// Çıktı motorun mesh biçimidir (Geometry::PrimitiveData): konumlar, üçgenler, kenarlar; varsa köşe normalleri ve
// doku koordinatları; malzeme başına ardışık alt mesh aralıkları. Malzemeler ModelInfo::materials içindedir
// (alt mesh'in material alanı bu dizinin indisidir).
//
// glTF 2.0 (Khronos Group, "glTF 2.0 Specification"):
//  - Sahne düğümleri dolaşılır; her düğümün dünya matrisi (TRS veya matris, ataları dahil) konumlara, ters devriği
//    normallere uygulanır. TRIANGLES, TRIANGLE_STRIP ve TRIANGLE_FAN primitifleri üçgen listesine çevrilir.
//  - Malzeme: pbrMetallicRoughness (taban rengi, metallik, pürüzlülük ve dokuları), normal, örtme, yayılım dokuları,
//    alphaMode MASK (alfa kesme), doubleSided, KHR_materials_emissive_strength. glTF renk çarpanları doğrusaldır;
//    SurfaceMaterial sRGB tuttuğu için sRGB'ye kodlanır (IEC 61966-2-1).
//  - Gömülü görüntüler (GLB bufferView, data: URI) dosyaya çıkarılır: dokular diğer dosya dokuları gibi yüklenir.
//  - Desteklenmeyenler uyarı olarak bildirilir: alphaMode BLEND (opak çizilir), TEXCOORD_1, KHR_texture_transform,
//    KHR_materials_pbrSpecularGlossiness, Draco sıkıştırması.
//  - Ayrıştırma cgltf (MIT, J. Kuhlmann) ile; dosyalar UTF-8 yoldan geniş karakterli API ile okunur.
// OBJ (Wavefront Technologies, "Appendix B1: Object Files (.obj)" ve "B1: Material Library File (.mtl)"):
//  - v, vt, vn, f (v, v/vt, v//vn, v/vt/vn; negatif dizinler), o/g grupları, usemtl, mtllib.
//  - Çokgen yüzler yelpaze (fan) ile üçgenlenir (OBJ yüzleri dışbükey kabul edilir). Kenarlar çokgenin kendi kenarlarıdır.
//  - vt'nin v ekseni yukarı doğrudur; glTF kuralına (aşağı doğru) v' = 1 − v ile çevrilir.
//  - MTL: Kd, d/Tr, Ke, map_Kd, map_Ke, norm ve PBR uzantısı Pr, Pm (Clara.io/Blender). Phong üsteli Ns PBR'ye
//    çevrilmez (bire bir karşılığı yoktur); Pr yoksa pürüzlülük 0,5 kalır ve uyarılır.
// Birimler: glTF metredir ve +Y yukarıdır (motorla aynı). OBJ birimsizdir; değerler metre kabul edilir.

#include "../Geometry/PrimitiveFactory.h"
#include "SurfaceMaterial.h"

#include <string>
#include <vector>

namespace Nebula
{
    struct ModelInfo
    {
        std::string format;          // "OBJ" veya "glTF"
        size_t meshes = 0;           // OBJ: o/g grupları; glTF: mesh örnekleri (düğüm başına)
        size_t vertices = 0;
        size_t triangles = 0;
        size_t edges = 0;
        size_t skippedPrimitives = 0; // nokta/çizgi primitifleri (yüz değil) atlanır
        Geometry::Vec3 boundsMin{ 0, 0, 0 };
        Geometry::Vec3 boundsMax{ 0, 0, 0 };
        bool hasUVs = false;
        bool hasNormals = false;
        std::vector<SurfaceMaterial> materials; // alt mesh malzemeleri (doku yolları mutlak)
        size_t extractedImages = 0;             // dosyaya çıkarılan gömülü görüntü sayısı
        std::vector<std::string> warnings;
    };

    struct ModelImportOptions
    {
        // Gömülü görüntülerin çıkarılacağı klasör. Boş: modelin yanında "<model adı>_dokular".
        std::string embeddedImageDir;
    };

    class ModelImporter
    {
    public:
        // Uzantıya göre biçim seçilir (.obj, .gltf, .glb). Yol UTF-8'dir.
        static bool Import(const std::string& path, Geometry::PrimitiveData& out, ModelInfo* info, std::string* error,
            const ModelImportOptions& options = {});
        static bool IsSupported(const std::string& path);
        // Metinden OBJ (dosya okumadan; testler ve gömülü modeller için). baseDir: mtllib ve doku yollarının klasörü.
        static bool ParseObj(const std::string& text, Geometry::PrimitiveData& out, ModelInfo* info, std::string* error,
            const std::string& baseDir = {});

        // Dosya diyalogu süzgeci ve kullanıcıya gösterilecek açıklama.
        static constexpr const char* Extensions = "*.obj;*.gltf;*.glb";
    };
}
