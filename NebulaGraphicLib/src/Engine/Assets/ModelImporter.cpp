#include "ModelImporter.h"

// cgltf standart C işlevlerini (fopen, strncpy) kullanır; proje SDL denetimi bunları hata sayar. Yalnız bu
// üçüncü taraf başlık için uyarı kapatılır (dosya okumayı zaten kendi geniş karakterli okuyucumuz yapar).
#pragma warning(push)
#pragma warning(disable : 4996)
#define CGLTF_IMPLEMENTATION
#include "cgltf.h"
#pragma warning(pop)

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <unordered_set>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Nebula
{
    namespace
    {
        using Geometry::Vec3;

        std::string Lower(std::string s)
        {
            for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        }

        std::string Extension(const std::string& path)
        {
            const size_t dot = path.find_last_of('.');
            const size_t slash = path.find_last_of("/\\");
            if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return {};
            return Lower(path.substr(dot));
        }

        bool ReadFile(const std::string& path, std::vector<char>& bytes)
        {
#if defined(_WIN32)
            const int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
            std::wstring wide(static_cast<size_t>(n > 0 ? n - 1 : 0), L'\0');
            if (n > 1) MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wide.data(), n);
            std::ifstream in(wide, std::ios::binary);
#else
            std::ifstream in(path, std::ios::binary);
#endif
            if (!in) return false;
            in.seekg(0, std::ios::end);
            const std::streamoff size = in.tellg();
            if (size < 0) return false;
            in.seekg(0, std::ios::beg);
            bytes.resize(static_cast<size_t>(size));
            if (size > 0) in.read(bytes.data(), size);
            return static_cast<bool>(in) || in.eof();
        }

        // Benzersiz kenarlar: (min, max) çifti bir kez eklenir.
        class EdgeSet
        {
        public:
            void Add(uint32_t a, uint32_t b, std::vector<uint32_t>& lines)
            {
                if (a == b) return;
                const uint64_t key = (static_cast<uint64_t>(std::min(a, b)) << 32) | std::max(a, b);
                if (m_seen.insert(key).second) lines.insert(lines.end(), { a, b });
            }

        private:
            std::unordered_set<uint64_t> m_seen;
        };

        void Finish(Geometry::PrimitiveData& out, ModelInfo* info)
        {
            out.pointCloud = false;
            if (!info) return;
            info->vertices = out.vertices.size();
            info->triangles = out.triangles.size() / 3;
            info->edges = out.lines.size() / 2;
            if (!out.vertices.empty())
            {
                Vec3 lo = out.vertices[0], hi = out.vertices[0];
                for (const Vec3& v : out.vertices)
                {
                    lo = { std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z) };
                    hi = { std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z) };
                }
                info->boundsMin = lo;
                info->boundsMax = hi;
            }
        }

        // ---------------- glTF ----------------
        cgltf_result ReadCallback(const cgltf_memory_options*, const cgltf_file_options*, const char* path, cgltf_size* size, void** data)
        {
            std::vector<char> bytes;
            if (!ReadFile(path, bytes)) return cgltf_result_file_not_found;
            void* memory = std::malloc(bytes.empty() ? 1 : bytes.size());
            if (!memory) return cgltf_result_out_of_memory;
            if (!bytes.empty()) std::memcpy(memory, bytes.data(), bytes.size());
            *size = bytes.size();
            *data = memory;
            return cgltf_result_success;
        }

        void ReleaseCallback(const cgltf_memory_options*, const cgltf_file_options*, void* data) { std::free(data); }

        const char* ResultText(cgltf_result r)
        {
            switch (r)
            {
            case cgltf_result_data_too_short: return "veri kısa (dosya bozuk)";
            case cgltf_result_unknown_format: return "bilinmeyen biçim";
            case cgltf_result_invalid_json: return "geçersiz JSON";
            case cgltf_result_invalid_gltf: return "geçersiz glTF";
            case cgltf_result_invalid_options: return "geçersiz seçenek";
            case cgltf_result_file_not_found: return "dosya bulunamadı (harici .bin veya doku yolu?)";
            case cgltf_result_io_error: return "okuma hatası";
            case cgltf_result_out_of_memory: return "bellek yetersiz";
            case cgltf_result_legacy_gltf: return "glTF 1.0 desteklenmiyor (2.0 gerekli)";
            default: return "bilinmeyen hata";
            }
        }

        void AppendPrimitive(const cgltf_primitive& prim, const float world[16], Geometry::PrimitiveData& out, EdgeSet& edges, ModelInfo* info)
        {
            const cgltf_accessor* positions = nullptr;
            for (cgltf_size a = 0; a < prim.attributes_count; ++a)
                if (prim.attributes[a].type == cgltf_attribute_type_position) positions = prim.attributes[a].data;
            const bool faces = prim.type == cgltf_primitive_type_triangles || prim.type == cgltf_primitive_type_triangle_strip ||
                prim.type == cgltf_primitive_type_triangle_fan;
            if (!positions || !faces || prim.has_draco_mesh_compression)
            {
                if (info) ++info->skippedPrimitives;
                return;
            }
            const uint32_t base = static_cast<uint32_t>(out.vertices.size());
            std::vector<float> xyz(positions->count * 3);
            cgltf_accessor_unpack_floats(positions, xyz.data(), xyz.size());
            for (cgltf_size i = 0; i < positions->count; ++i)
            {
                const float x = xyz[i * 3], y = xyz[i * 3 + 1], z = xyz[i * 3 + 2];
                // Sütun-öncelikli 4×4 matris (glTF): p' = M p
                out.vertices.push_back({ world[0] * x + world[4] * y + world[8] * z + world[12],
                    world[1] * x + world[5] * y + world[9] * z + world[13],
                    world[2] * x + world[6] * y + world[10] * z + world[14] });
            }
            std::vector<uint32_t> idx;
            if (prim.indices)
            {
                idx.resize(prim.indices->count);
                cgltf_accessor_unpack_indices(prim.indices, idx.data(), sizeof(uint32_t), idx.size());
            }
            else
            {
                idx.resize(positions->count);
                for (size_t i = 0; i < idx.size(); ++i) idx[i] = static_cast<uint32_t>(i);
            }
            // Negatif determinantlı (aynalayan) dönüşüm sargı yönünü çevirir: üçgen yönü korunur.
            const float det = world[0] * (world[5] * world[10] - world[9] * world[6]) - world[4] * (world[1] * world[10] - world[9] * world[2]) +
                world[8] * (world[1] * world[6] - world[5] * world[2]);
            auto addTriangle = [&](uint32_t a, uint32_t b, uint32_t c) {
                if (a >= positions->count || b >= positions->count || c >= positions->count) return;
                if (det < 0.0f) std::swap(b, c);
                out.triangles.insert(out.triangles.end(), { base + a, base + b, base + c });
                edges.Add(base + a, base + b, out.lines);
                edges.Add(base + b, base + c, out.lines);
                edges.Add(base + c, base + a, out.lines);
            };
            if (prim.type == cgltf_primitive_type_triangles)
                for (size_t i = 0; i + 2 < idx.size(); i += 3) addTriangle(idx[i], idx[i + 1], idx[i + 2]);
            else if (prim.type == cgltf_primitive_type_triangle_strip)
                for (size_t i = 0; i + 2 < idx.size(); ++i)
                    (i % 2 == 0) ? addTriangle(idx[i], idx[i + 1], idx[i + 2]) : addTriangle(idx[i + 1], idx[i], idx[i + 2]);
            else
                for (size_t i = 1; i + 1 < idx.size(); ++i) addTriangle(idx[0], idx[i], idx[i + 1]);
        }

        bool ImportGltf(const std::string& path, Geometry::PrimitiveData& out, ModelInfo* info, std::string* error)
        {
            std::vector<char> bytes;
            if (!ReadFile(path, bytes))
            {
                if (error) *error = "Dosya açılamadı: " + path;
                return false;
            }
            cgltf_options options{};
            options.file.read = ReadCallback;
            options.file.release = ReleaseCallback;
            cgltf_data* data = nullptr;
            cgltf_result r = cgltf_parse(&options, bytes.data(), bytes.size(), &data);
            if (r == cgltf_result_success) r = cgltf_load_buffers(&options, data, path.c_str());
            if (r == cgltf_result_success) r = cgltf_validate(data);
            if (r != cgltf_result_success)
            {
                if (error) *error = std::string("glTF okunamadı: ") + ResultText(r);
                if (data) cgltf_free(data);
                return false;
            }
            out = Geometry::PrimitiveData{};
            EdgeSet edges;
            auto visit = [&](const cgltf_node* node) {
                if (!node->mesh) return;
                float world[16];
                cgltf_node_transform_world(node, world);
                for (cgltf_size p = 0; p < node->mesh->primitives_count; ++p) AppendPrimitive(node->mesh->primitives[p], world, out, edges, info);
                if (info) ++info->meshes;
            };
            // Varsayılan sahnenin (yoksa ilk sahnenin) düğüm ağacı; sahne yoksa tüm düğümler.
            const cgltf_scene* scene = data->scene ? data->scene : (data->scenes_count > 0 ? &data->scenes[0] : nullptr);
            if (scene)
            {
                std::vector<const cgltf_node*> stack(scene->nodes, scene->nodes + scene->nodes_count);
                while (!stack.empty())
                {
                    const cgltf_node* node = stack.back();
                    stack.pop_back();
                    visit(node);
                    for (cgltf_size c = 0; c < node->children_count; ++c) stack.push_back(node->children[c]);
                }
            }
            else
            {
                for (cgltf_size n = 0; n < data->nodes_count; ++n) visit(&data->nodes[n]);
            }
            cgltf_free(data);
            if (info) info->format = "glTF";
            if (out.triangles.empty())
            {
                if (error) *error = "Modelde üçgen yüz yok.";
                return false;
            }
            Finish(out, info);
            return true;
        }

        // OBJ dizini: 1'den başlar; negatifse sondan sayılır (-1 = son eklenen konum).
        bool ResolveObjIndex(long value, size_t count, uint32_t& index)
        {
            long long i = value > 0 ? value - 1 : static_cast<long long>(count) + value;
            if (value == 0 || i < 0 || i >= static_cast<long long>(count)) return false;
            index = static_cast<uint32_t>(i);
            return true;
        }
    }

    bool ModelImporter::IsSupported(const std::string& path)
    {
        const std::string ext = Extension(path);
        return ext == ".obj" || ext == ".gltf" || ext == ".glb";
    }

    bool ModelImporter::ParseObj(const std::string& text, Geometry::PrimitiveData& out, ModelInfo* info, std::string* error)
    {
        out = Geometry::PrimitiveData{};
        EdgeSet edges;
        std::istringstream file(text);
        std::string line;
        int lineNumber = 0;
        size_t groups = 0;
        bool faceSinceGroup = false;
        std::vector<uint32_t> face;
        while (std::getline(file, line))
        {
            ++lineNumber;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            // Ters eğik çizgiyle biten satır bir sonrakiyle birleşir.
            while (!line.empty() && line.back() == '\\')
            {
                std::string next;
                if (!std::getline(file, next)) break;
                ++lineNumber;
                line.pop_back();
                line += next;
            }
            const char* s = line.c_str();
            while (*s == ' ' || *s == '\t') ++s;
            if (s[0] == 'v' && (s[1] == ' ' || s[1] == '\t'))
            {
                char* end = nullptr;
                const float x = std::strtof(s + 2, &end);
                const float y = std::strtof(end, &end);
                const float z = std::strtof(end, &end);
                out.vertices.push_back({ x, y, z });
            }
            else if (s[0] == 'f' && (s[1] == ' ' || s[1] == '\t'))
            {
                face.clear();
                const char* p = s + 2;
                while (*p)
                {
                    while (*p == ' ' || *p == '\t') ++p;
                    if (!*p) break;
                    char* end = nullptr;
                    const long value = std::strtol(p, &end, 10);
                    if (end == p)
                    {
                        if (error) *error = "Satır " + std::to_string(lineNumber) + ": yüz dizini okunamadı";
                        return false;
                    }
                    uint32_t index = 0;
                    if (!ResolveObjIndex(value, out.vertices.size(), index))
                    {
                        if (error) *error = "Satır " + std::to_string(lineNumber) + ": geçersiz köşe dizini " + std::to_string(value);
                        return false;
                    }
                    face.push_back(index);
                    p = end;
                    while (*p && *p != ' ' && *p != '\t') ++p; // /vt/vn kısmı atlanır (yalnız konum kullanılır)
                }
                if (face.size() < 3) continue;
                for (size_t i = 1; i + 1 < face.size(); ++i) out.triangles.insert(out.triangles.end(), { face[0], face[i], face[i + 1] });
                for (size_t i = 0; i < face.size(); ++i) edges.Add(face[i], face[(i + 1) % face.size()], out.lines);
                if (!faceSinceGroup) { ++groups; faceSinceGroup = true; }
            }
            else if ((s[0] == 'o' || s[0] == 'g') && (s[1] == ' ' || s[1] == '\t' || s[1] == '\0'))
            {
                faceSinceGroup = false;
            }
        }
        if (info)
        {
            info->format = "OBJ";
            info->meshes = groups;
        }
        if (out.triangles.empty())
        {
            if (error) *error = "OBJ dosyasında yüz (f) yok.";
            return false;
        }
        Finish(out, info);
        return true;
    }

    bool ModelImporter::Import(const std::string& path, Geometry::PrimitiveData& out, ModelInfo* info, std::string* error)
    {
        if (info) *info = ModelInfo{};
        const std::string ext = Extension(path);
        if (ext == ".gltf" || ext == ".glb") return ImportGltf(path, out, info, error);
        if (ext == ".obj")
        {
            std::vector<char> bytes;
            if (!ReadFile(path, bytes))
            {
                if (error) *error = "Dosya açılamadı: " + path;
                return false;
            }
            return ParseObj(std::string(bytes.begin(), bytes.end()), out, info, error);
        }
        if (error) *error = "Desteklenmeyen biçim (" + ext + "). Desteklenen: .obj, .gltf, .glb";
        return false;
    }
}
