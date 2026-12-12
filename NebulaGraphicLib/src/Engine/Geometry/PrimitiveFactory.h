#pragma once

#include "../Graphics/Renderer/Resources.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Nebula::Geometry {

struct Vec3 { float x{}, y{}, z{}; };
struct Vec2 { float x{}, y{}; };

struct PrimitiveData {
    std::vector<Vec3> vertices;
    std::vector<uint32_t> triangles;
    std::vector<uint32_t> lines;
    bool pointCloud = false;
    // İsteğe bağlı köşe öznitelikleri (içe aktarılan modeller). Varsa boyutları vertices ile aynıdır.
    // uvs: doku koordinatı (glTF kuralı: v aşağı doğru artar, (0,0) görüntünün sol üstü).
    // normals: dosyadaki köşe normalleri; yoksa kırılma açısına göre hesaplanır (bkz. MeshProcessing).
    std::vector<Vec2> uvs;
    std::vector<Vec3> normals;
    // Alt mesh'ler: triangles dizisinde ardışık aralıklar, her biri bir malzeme dizinine bağlı (çok malzemeli modeller).
    // Boşsa tüm mesh tek alt mesh'tir (malzeme 0). firstIndex ve indexCount triangles dizisindeki dizin sayısıdır.
    struct SubMesh { uint32_t firstIndex = 0; uint32_t indexCount = 0; uint32_t material = 0; };
    std::vector<SubMesh> submeshes;
};

class IPrimitiveGenerator {
public:
    virtual ~IPrimitiveGenerator() = default;
    virtual std::string Name() const = 0;
    virtual PrimitiveData Generate() const = 0;
};

struct PrimitiveBuildOptions {
    bool wireframe = true;
    bool asPoints = false;
};

std::vector<std::shared_ptr<IPrimitiveGenerator>> CreateDefaultPrimitivePipeline();
MeshDescription BuildMeshDescription(const PrimitiveData& data, PrimitiveBuildOptions options);
PrimitiveData TransformPrimitive(const PrimitiveData& source, const Vec3& position, const Vec3& rotation, const Vec3& scale);

// Üçgenlerden "özellik kenarları" çıkarır: dörtgen/çokgen köşegenlerini atar.
// Bir kenar, paylaşan iki üçgen arasındaki açı creaseAngleDegrees'ten küçükse ve kenar bu üçgenlerden
// en az birinin en uzun kenarıysa köşegen sayılır. Sınırlar, ızgara çizgileri ve keskin kenarlar korunur.
std::vector<uint32_t> ExtractFeatureEdges(const PrimitiveData& data, float creaseAngleDegrees);

struct Bounds {
    Vec3 min{};
    Vec3 max{};
    float radius = 0.0f; // orijine göre en uzak köşe
};
Bounds ComputeBounds(const PrimitiveData& data);

} // namespace Nebula::Geometry
