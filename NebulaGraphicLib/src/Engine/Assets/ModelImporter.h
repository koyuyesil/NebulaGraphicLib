#pragma once

// 3D model içe aktarma: Wavefront OBJ ve glTF 2.0 (.gltf / .glb).
//
// Çıktı motorun mesh biçimidir (Geometry::PrimitiveData): konumlar + üçgen dizinleri + kenar dizinleri.
// Görünüm modlarının tamamı (tel kafes, gizli çizgi, katı, X-ray, nokta) ve fareyle seçme bu veriyle çalışır.
//
// OBJ (Wavefront Technologies, "Appendix B1: Object Files (.obj)", Advanced Visualizer kılavuzu):
//  - v (konum), f (yüz; v, v/vt, v//vn, v/vt/vn), negatif (göreli) dizinler, o/g grupları.
//  - Çokgen yüzler yelpaze (fan) ile üçgenlenir: OBJ yüzleri dışbükey kabul edilir (biçimin genel uygulaması).
//  - Kenarlar çokgenin kendi kenarlarıdır: dörtgen modellerde tel kafes köşegen içermez.
// glTF 2.0 (Khronos Group, "glTF 2.0 Specification"):
//  - Sahne düğümleri dolaşılır; her düğümün dünya matrisi (TRS veya matris, ataları dahil) konumlara uygulanır.
//  - TRIANGLES, TRIANGLE_STRIP ve TRIANGLE_FAN primitifleri üçgen listesine çevrilir.
//  - Ayrıştırma cgltf (MIT, J. Kuhlmann) ile; dosyalar UTF-8 yoldan geniş karakterli API ile okunur.
// Birimler: glTF metredir ve +Y yukarıdır (motorla aynı). OBJ birimsizdir; değerler metre kabul edilir.

#include "../Geometry/PrimitiveFactory.h"

#include <string>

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
    };

    class ModelImporter
    {
    public:
        // Uzantıya göre biçim seçilir (.obj, .gltf, .glb). Yol UTF-8'dir.
        static bool Import(const std::string& path, Geometry::PrimitiveData& out, ModelInfo* info, std::string* error);
        static bool IsSupported(const std::string& path);
        // Metinden OBJ (dosya okumadan; testler ve gömülü modeller için).
        static bool ParseObj(const std::string& text, Geometry::PrimitiveData& out, ModelInfo* info, std::string* error);

        // Dosya diyalogu süzgeci ve kullanıcıya gösterilecek açıklama.
        static constexpr const char* Extensions = "*.obj;*.gltf;*.glb";
    };
}
