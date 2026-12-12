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
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <tuple>
#include <unordered_map>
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
        namespace fs = std::filesystem;
        using Geometry::Vec2;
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

        // Doğrusal → sRGB (IEC 61966-2-1): glTF renk çarpanları doğrusaldır, SurfaceMaterial sRGB tutar.
        float LinearToSrgb(float c)
        {
            c = std::clamp(c, 0.0f, 1.0f);
            return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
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

        // Malzeme kovaları: üçgenler malzemeye göre toplanır, sonunda ardışık alt mesh aralıkları olur.
        struct MeshBuilder
        {
            Geometry::PrimitiveData& out;
            EdgeSet edges;
            std::vector<std::vector<uint32_t>> buckets; // malzeme dizini → üçgen dizinleri
            std::vector<Vec2> uvs;
            std::vector<Vec3> normals;
            bool allUVs = true;
            bool allNormals = true;

            explicit MeshBuilder(Geometry::PrimitiveData& o) : out(o) {}

            void AddVertex(const Vec3& p, const Vec3* n, const Vec2* uv)
            {
                out.vertices.push_back(p);
                normals.push_back(n ? *n : Vec3{ 0, 0, 0 });
                uvs.push_back(uv ? *uv : Vec2{ 0, 0 });
                if (!n) allNormals = false;
                if (!uv) allUVs = false;
            }

            void AddTriangle(uint32_t material, uint32_t a, uint32_t b, uint32_t c)
            {
                if (buckets.size() <= material) buckets.resize(material + 1);
                buckets[material].insert(buckets[material].end(), { a, b, c });
            }

            void Finish(ModelInfo* info)
            {
                out.triangles.clear();
                out.submeshes.clear();
                for (uint32_t m = 0; m < buckets.size(); ++m)
                {
                    if (buckets[m].empty()) continue;
                    out.submeshes.push_back({ static_cast<uint32_t>(out.triangles.size()), static_cast<uint32_t>(buckets[m].size()), m });
                    out.triangles.insert(out.triangles.end(), buckets[m].begin(), buckets[m].end());
                }
                if (allUVs && !out.vertices.empty()) out.uvs = std::move(uvs);
                if (allNormals && !out.vertices.empty()) out.normals = std::move(normals);
                out.pointCloud = false;
                if (!info) return;
                info->vertices = out.vertices.size();
                info->triangles = out.triangles.size() / 3;
                info->edges = out.lines.size() / 2;
                info->hasUVs = !out.uvs.empty();
                info->hasNormals = !out.normals.empty();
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
        };

        void Warn(ModelInfo* info, const std::string& text)
        {
            if (!info) return;
            for (const std::string& w : info->warnings)
                if (w == text) return;
            info->warnings.push_back(text);
        }

        bool WriteBytes(const fs::path& path, const void* data, size_t size)
        {
            std::error_code ec;
            fs::create_directories(path.parent_path(), ec);
            if (fs::exists(path, ec) && fs::file_size(path, ec) == size) return true; // önceki içe aktarmadan
            std::ofstream out(path, std::ios::binary);
            if (!out) return false;
            out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
            return static_cast<bool>(out);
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

        class GltfMaterials
        {
        public:
            GltfMaterials(const cgltf_options& options, const fs::path& modelDir, const fs::path& imageDir, ModelInfo* info)
                : m_options(options), m_modelDir(modelDir), m_imageDir(imageDir), m_info(info) {}

            // Primitifin malzeme dizini (ModelInfo::materials içinde); malzemesiz primitifler varsayılan malzemeyi paylaşır.
            uint32_t IndexOf(const cgltf_material* material)
            {
                const auto it = m_indices.find(material);
                if (it != m_indices.end()) return it->second;
                const uint32_t index = static_cast<uint32_t>(m_materials.size());
                m_indices.emplace(material, index);
                m_materials.push_back(material ? Convert(*material) : DefaultMaterial());
                return index;
            }

            std::vector<SurfaceMaterial> Take() { return std::move(m_materials); }

        private:
            static SurfaceMaterial DefaultMaterial()
            {
                // glTF belirtimi: malzemesiz primitif için varsayılan malzeme (taban 1, metallik 1, pürüzlülük 1).
                // Metal varsayılanı gri görünüm vermez; bu yüzden belirtimdeki değerler aynen kullanılır.
                SurfaceMaterial m;
                m.name = "Varsayılan";
                m.baseColor[0] = m.baseColor[1] = m.baseColor[2] = m.baseColor[3] = 1.0f;
                m.metallic = 1.0f;
                m.roughness = 1.0f;
                return m;
            }

            std::string ImagePath(const cgltf_texture_view& view)
            {
                if (!view.texture) return {};
                if (view.texcoord != 0) Warn(m_info, "TEXCOORD_1 kullanan doku desteklenmiyor (TEXCOORD_0 ile örneklenir).");
                if (view.has_transform) Warn(m_info, "KHR_texture_transform desteklenmiyor (dönüşümsüz örneklenir).");
                const cgltf_image* image = view.texture->image;
                if (!image)
                {
                    Warn(m_info, "Yalnız KTX2/WebP biçiminde doku var (desteklenmiyor).");
                    return {};
                }
                const auto cached = m_imagePaths.find(image);
                if (cached != m_imagePaths.end()) return cached->second;

                std::string result;
                const std::string mime = image->mime_type ? image->mime_type : "";
                const char* extension = mime == "image/jpeg" ? ".jpg" : ".png";
                const size_t imageIndex = m_imagePaths.size();
                const std::string baseName = (image->name && *image->name) ? std::string(image->name) : "image" + std::to_string(imageIndex);
                std::string safe;
                for (char c : baseName) safe += (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') ? c : '_';
                if (image->buffer_view && image->buffer_view->buffer && image->buffer_view->buffer->data)
                {
                    const uint8_t* bytes = static_cast<const uint8_t*>(image->buffer_view->buffer->data) + image->buffer_view->offset;
                    const fs::path target = m_imageDir / (std::to_string(imageIndex) + "_" + safe + extension);
                    if (WriteBytes(target, bytes, image->buffer_view->size))
                    {
                        result = target.u8string();
                        if (m_info) ++m_info->extractedImages;
                    }
                    else Warn(m_info, "Gömülü doku yazılamadı: " + target.u8string());
                }
                else if (image->uri && std::strncmp(image->uri, "data:", 5) == 0)
                {
                    const char* comma = std::strchr(image->uri, ',');
                    if (comma && std::strstr(image->uri, ";base64,"))
                    {
                        if (std::strncmp(image->uri, "data:image/jpeg", 15) == 0) extension = ".jpg";
                        const char* base64 = comma + 1;
                        size_t length = std::strlen(base64);
                        size_t padding = 0;
                        while (length > 0 && base64[length - 1] == '=') { --length; ++padding; }
                        const cgltf_size size = (length + padding) / 4 * 3 - padding;
                        void* decoded = nullptr;
                        if (cgltf_load_buffer_base64(&m_options, size, base64, &decoded) == cgltf_result_success)
                        {
                            const fs::path target = m_imageDir / (std::to_string(imageIndex) + "_" + safe + extension);
                            if (WriteBytes(target, decoded, size))
                            {
                                result = target.u8string();
                                if (m_info) ++m_info->extractedImages;
                            }
                            std::free(decoded);
                        }
                    }
                }
                else if (image->uri)
                {
                    std::string uri = image->uri;
                    std::vector<char> buffer(uri.begin(), uri.end());
                    buffer.push_back('\0');
                    cgltf_decode_uri(buffer.data()); // %20 vb.
                    result = (m_modelDir / fs::u8path(buffer.data())).lexically_normal().u8string();
                }
                m_imagePaths.emplace(image, result);
                return result;
            }

            SurfaceMaterial Convert(const cgltf_material& g)
            {
                SurfaceMaterial m;
                m.name = g.name ? g.name : "Malzeme " + std::to_string(m_materials.size());
                if (g.has_pbr_metallic_roughness)
                {
                    const cgltf_pbr_metallic_roughness& pbr = g.pbr_metallic_roughness;
                    for (int k = 0; k < 3; ++k) m.baseColor[k] = LinearToSrgb(pbr.base_color_factor[k]);
                    m.baseColor[3] = pbr.base_color_factor[3];
                    m.metallic = pbr.metallic_factor;
                    m.roughness = pbr.roughness_factor;
                    m.baseColorMap = ImagePath(pbr.base_color_texture);
                    m.metallicRoughnessMap = ImagePath(pbr.metallic_roughness_texture);
                }
                else if (g.has_pbr_specular_glossiness)
                {
                    Warn(m_info, "KHR_materials_pbrSpecularGlossiness desteklenmiyor: yalnız yayınık renk/dokusu alındı.");
                    for (int k = 0; k < 3; ++k) m.baseColor[k] = LinearToSrgb(g.pbr_specular_glossiness.diffuse_factor[k]);
                    m.baseColor[3] = g.pbr_specular_glossiness.diffuse_factor[3];
                    m.metallic = 0.0f;
                    m.baseColorMap = ImagePath(g.pbr_specular_glossiness.diffuse_texture);
                }
                else
                {
                    // pbrMetallicRoughness yoksa belirtimdeki varsayılanlar (taban 1, metallik 1, pürüzlülük 1).
                    m.baseColor[0] = m.baseColor[1] = m.baseColor[2] = 1.0f;
                    m.metallic = 1.0f;
                    m.roughness = 1.0f;
                }
                m.normalMap = ImagePath(g.normal_texture);
                if (g.normal_texture.texture) m.normalScale = g.normal_texture.scale;
                m.occlusionMap = ImagePath(g.occlusion_texture);
                if (g.occlusion_texture.texture) m.occlusionStrength = g.occlusion_texture.scale;
                m.emissiveMap = ImagePath(g.emissive_texture);
                // Yayılım: renk sRGB'ye, büyüklük şiddete (glTF'de çarpan 0..1; KHR_materials_emissive_strength ile >1).
                const float emax = std::max({ g.emissive_factor[0], g.emissive_factor[1], g.emissive_factor[2] });
                if (emax > 0.0f)
                {
                    for (int k = 0; k < 3; ++k) m.emissive[k] = LinearToSrgb(g.emissive_factor[k] / emax);
                    m.emissiveStrength = emax * (g.has_emissive_strength ? g.emissive_strength.emissive_strength : 1.0f);
                }
                if (g.alpha_mode == cgltf_alpha_mode_mask) m.alphaCutoff = std::max(g.alpha_cutoff, 1e-3f);
                else if (g.alpha_mode == cgltf_alpha_mode_blend)
                    Warn(m_info, "alphaMode BLEND (yarı saydamlık) desteklenmiyor: \"" + m.name + "\" opak çizilir.");
                m.doubleSided = g.double_sided != 0;
                return m;
            }

            const cgltf_options& m_options;
            fs::path m_modelDir;
            fs::path m_imageDir;
            ModelInfo* m_info;
            std::map<const cgltf_material*, uint32_t> m_indices;
            std::map<const cgltf_image*, std::string> m_imagePaths;
            std::vector<SurfaceMaterial> m_materials;
        };

        void AppendPrimitive(const cgltf_primitive& prim, const float world[16], MeshBuilder& builder, GltfMaterials& materials, ModelInfo* info)
        {
            const cgltf_accessor* positions = nullptr;
            const cgltf_accessor* normals = nullptr;
            const cgltf_accessor* texcoords = nullptr;
            for (cgltf_size a = 0; a < prim.attributes_count; ++a)
            {
                const cgltf_attribute& at = prim.attributes[a];
                if (at.type == cgltf_attribute_type_position) positions = at.data;
                else if (at.type == cgltf_attribute_type_normal) normals = at.data;
                else if (at.type == cgltf_attribute_type_texcoord && at.index == 0) texcoords = at.data;
            }
            const bool faces = prim.type == cgltf_primitive_type_triangles || prim.type == cgltf_primitive_type_triangle_strip ||
                prim.type == cgltf_primitive_type_triangle_fan;
            if (!positions || !faces || prim.has_draco_mesh_compression)
            {
                if (prim.has_draco_mesh_compression) Warn(info, "Draco sıkıştırmalı mesh desteklenmiyor (atlandı).");
                if (info) ++info->skippedPrimitives;
                return;
            }
            Geometry::PrimitiveData& out = builder.out;
            const uint32_t base = static_cast<uint32_t>(out.vertices.size());
            const size_t count = positions->count;
            std::vector<float> xyz(count * 3), nxyz, uv;
            cgltf_accessor_unpack_floats(positions, xyz.data(), xyz.size());
            if (normals && normals->count == count) { nxyz.resize(count * 3); cgltf_accessor_unpack_floats(normals, nxyz.data(), nxyz.size()); }
            if (texcoords && texcoords->count == count) { uv.resize(count * 2); cgltf_accessor_unpack_floats(texcoords, uv.data(), uv.size()); }

            // Normal matrisi: dünya matrisinin 3×3 kısmının ters devriği = kofaktör matrisi / det (sütunlar b×c, c×a, a×b).
            const Vec3 ca{ world[0], world[1], world[2] }, cb{ world[4], world[5], world[6] }, cc{ world[8], world[9], world[10] };
            auto cross = [](const Vec3& p, const Vec3& q) { return Vec3{ p.y * q.z - p.z * q.y, p.z * q.x - p.x * q.z, p.x * q.y - p.y * q.x }; };
            const Vec3 n0 = cross(cb, cc), n1 = cross(cc, ca), n2 = cross(ca, cb);
            const float det = ca.x * n0.x + ca.y * n0.y + ca.z * n0.z;

            for (size_t i = 0; i < count; ++i)
            {
                const float x = xyz[i * 3], y = xyz[i * 3 + 1], z = xyz[i * 3 + 2];
                // Sütun-öncelikli 4×4 matris (glTF): p' = M p
                const Vec3 p{ world[0] * x + world[4] * y + world[8] * z + world[12], world[1] * x + world[5] * y + world[9] * z + world[13],
                    world[2] * x + world[6] * y + world[10] * z + world[14] };
                Vec3 n{};
                if (!nxyz.empty())
                {
                    const float a = nxyz[i * 3], b = nxyz[i * 3 + 1], c = nxyz[i * 3 + 2];
                    n = { n0.x * a + n1.x * b + n2.x * c, n0.y * a + n1.y * b + n2.y * c, n0.z * a + n1.z * b + n2.z * c };
                    if (det < 0.0f) n = { -n.x, -n.y, -n.z };
                    const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
                    if (len > 0.0f) n = { n.x / len, n.y / len, n.z / len };
                }
                const Vec2 t = uv.empty() ? Vec2{} : Vec2{ uv[i * 2], uv[i * 2 + 1] };
                builder.AddVertex(p, nxyz.empty() ? nullptr : &n, uv.empty() ? nullptr : &t);
            }
            std::vector<uint32_t> idx;
            if (prim.indices)
            {
                idx.resize(prim.indices->count);
                cgltf_accessor_unpack_indices(prim.indices, idx.data(), sizeof(uint32_t), idx.size());
            }
            else
            {
                idx.resize(count);
                for (size_t i = 0; i < idx.size(); ++i) idx[i] = static_cast<uint32_t>(i);
            }
            const uint32_t material = materials.IndexOf(prim.material);
            // Negatif determinantlı (aynalayan) dönüşüm sargı yönünü çevirir: üçgen yönü korunur.
            auto addTriangle = [&](uint32_t a, uint32_t b, uint32_t c) {
                if (a >= count || b >= count || c >= count) return;
                if (det < 0.0f) std::swap(b, c);
                builder.AddTriangle(material, base + a, base + b, base + c);
                builder.edges.Add(base + a, base + b, out.lines);
                builder.edges.Add(base + b, base + c, out.lines);
                builder.edges.Add(base + c, base + a, out.lines);
            };
            if (prim.type == cgltf_primitive_type_triangles)
                for (size_t i = 0; i + 2 < idx.size(); i += 3) addTriangle(idx[i], idx[i + 1], idx[i + 2]);
            else if (prim.type == cgltf_primitive_type_triangle_strip)
                for (size_t i = 0; i + 2 < idx.size(); ++i)
                    (i % 2 == 0) ? addTriangle(idx[i], idx[i + 1], idx[i + 2]) : addTriangle(idx[i + 1], idx[i], idx[i + 2]);
            else
                for (size_t i = 1; i + 1 < idx.size(); ++i) addTriangle(idx[0], idx[i], idx[i + 1]);
        }

        fs::path DefaultImageDir(const std::string& modelPath)
        {
            const fs::path p = fs::u8path(modelPath);
            return p.parent_path() / fs::u8path(p.stem().u8string() + "_dokular");
        }

        bool ImportGltf(const std::string& path, Geometry::PrimitiveData& out, ModelInfo* info, std::string* error, const ModelImportOptions& opt)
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
            MeshBuilder builder(out);
            const fs::path modelDir = fs::absolute(fs::u8path(path)).parent_path();
            const fs::path imageDir = opt.embeddedImageDir.empty() ? DefaultImageDir(fs::absolute(fs::u8path(path)).u8string()) : fs::u8path(opt.embeddedImageDir);
            GltfMaterials materials(options, modelDir, imageDir, info);
            auto visit = [&](const cgltf_node* node) {
                if (!node->mesh) return;
                float world[16];
                cgltf_node_transform_world(node, world);
                for (cgltf_size p = 0; p < node->mesh->primitives_count; ++p) AppendPrimitive(node->mesh->primitives[p], world, builder, materials, info);
                if (info) ++info->meshes;
            };
            // Varsayılan sahnenin (yoksa ilk sahnenin) düğüm ağacı; sahne yoksa tüm düğümler.
            // Ön-sıra dolaşma, dosyadaki sırayla (yığına ters sırada konur): malzemeler dosyadaki sırayla listelenir.
            const cgltf_scene* scene = data->scene ? data->scene : (data->scenes_count > 0 ? &data->scenes[0] : nullptr);
            if (scene)
            {
                std::vector<const cgltf_node*> stack(scene->nodes, scene->nodes + scene->nodes_count);
                std::reverse(stack.begin(), stack.end());
                while (!stack.empty())
                {
                    const cgltf_node* node = stack.back();
                    stack.pop_back();
                    visit(node);
                    for (cgltf_size c = node->children_count; c > 0; --c) stack.push_back(node->children[c - 1]);
                }
            }
            else
            {
                for (cgltf_size n = 0; n < data->nodes_count; ++n) visit(&data->nodes[n]);
            }
            cgltf_free(data);
            if (info)
            {
                info->format = "glTF";
                info->materials = materials.Take();
            }
            if (builder.buckets.empty())
            {
                if (error) *error = "Modelde üçgen yüz yok.";
                return false;
            }
            builder.Finish(info);
            if (out.triangles.empty())
            {
                if (error) *error = "Modelde üçgen yüz yok.";
                return false;
            }
            return true;
        }

        // ---------------- OBJ / MTL ----------------
        // OBJ dizini: 1'den başlar; negatifse sondan sayılır (-1 = son eklenen).
        bool ResolveObjIndex(long value, size_t count, uint32_t& index)
        {
            long long i = value > 0 ? value - 1 : static_cast<long long>(count) + value;
            if (value == 0 || i < 0 || i >= static_cast<long long>(count)) return false;
            index = static_cast<uint32_t>(i);
            return true;
        }

        std::string Trim(const std::string& s)
        {
            size_t a = 0, b = s.size();
            while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
            while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
            return s.substr(a, b - a);
        }

        // map_* satırı: seçenekler (-s 1 1 1, -bm 1 ...) atlanır, son öğe dosya adıdır (boşluklu adlar için kalan metin).
        std::string MapFile(const std::string& rest, const fs::path& dir)
        {
            std::istringstream in(rest);
            std::vector<std::string> tokens;
            for (std::string t; in >> t;) tokens.push_back(t);
            if (tokens.empty()) return {};
            size_t i = 0;
            while (i < tokens.size() && tokens[i].size() > 1 && tokens[i][0] == '-')
            {
                const std::string option = tokens[i];
                ++i;
                // Seçeneklerin argüman sayısı (MTL belirtimi): -s/-o/-t 3, -mm 2, diğerleri 1.
                size_t args = (option == "-s" || option == "-o" || option == "-t") ? 3 : (option == "-mm" ? 2 : 1);
                while (args-- > 0 && i < tokens.size() && (std::isdigit(static_cast<unsigned char>(tokens[i][0])) || tokens[i][0] == '-' ||
                    tokens[i][0] == '.' || tokens[i] == "on" || tokens[i] == "off" || tokens[i].size() == 1))
                    ++i;
            }
            std::string name;
            for (; i < tokens.size(); ++i) name += (name.empty() ? "" : " ") + tokens[i];
            if (name.empty()) return {};
            std::replace(name.begin(), name.end(), '\\', '/');
            const fs::path p = fs::u8path(name);
            return (p.is_absolute() ? p : (dir / p)).lexically_normal().u8string();
        }

        void ParseMtl(const std::string& text, const fs::path& dir, std::map<std::string, SurfaceMaterial>& out, ModelInfo* info)
        {
            std::istringstream file(text);
            std::string line;
            SurfaceMaterial* current = nullptr;
            bool hasRoughness = false;
            auto finishCurrent = [&]() {
                if (current && !hasRoughness) Warn(info, "MTL: Pr (pürüzlülük) yok; Phong üsteli Ns PBR'ye çevrilmez, pürüzlülük 0,5.");
            };
            while (std::getline(file, line))
            {
                line = Trim(line);
                if (line.empty() || line[0] == '#') continue;
                std::istringstream in(line);
                std::string key;
                in >> key;
                std::string rest;
                std::getline(in, rest);
                rest = Trim(rest);
                std::istringstream values(rest);
                if (key == "newmtl")
                {
                    finishCurrent();
                    current = &out[rest];
                    *current = SurfaceMaterial{};
                    current->name = rest;
                    current->baseColor[0] = current->baseColor[1] = current->baseColor[2] = 0.8f;
                    hasRoughness = false;
                    continue;
                }
                if (!current) continue;
                if (key == "Kd") values >> current->baseColor[0] >> current->baseColor[1] >> current->baseColor[2];
                else if (key == "d") values >> current->baseColor[3];
                else if (key == "Tr") { float tr = 0; values >> tr; current->baseColor[3] = 1.0f - tr; }
                else if (key == "Ke")
                {
                    float e[3] = {};
                    values >> e[0] >> e[1] >> e[2];
                    const float emax = std::max({ e[0], e[1], e[2] });
                    if (emax > 0.0f)
                    {
                        for (int k = 0; k < 3; ++k) current->emissive[k] = e[k] / emax;
                        current->emissiveStrength = emax;
                    }
                }
                else if (key == "Pr") { values >> current->roughness; hasRoughness = true; }
                else if (key == "Pm") values >> current->metallic;
                else if (key == "map_Kd") current->baseColorMap = MapFile(rest, dir);
                else if (key == "map_Ke") current->emissiveMap = MapFile(rest, dir);
                else if (key == "norm" || key == "map_Kn") current->normalMap = MapFile(rest, dir);
                else if (key == "map_Bump" || key == "bump") Warn(info, "MTL: bump (yükseklik haritası) desteklenmiyor; normal haritası için 'norm' kullanın.");
                else if (key == "map_Pr" || key == "map_Pm") Warn(info, "MTL: ayrı pürüzlülük/metallik dokuları birleşik metal-pürüzlülük dokusuna çevrilmez.");
            }
            finishCurrent();
        }
    }

    bool ModelImporter::IsSupported(const std::string& path)
    {
        const std::string ext = Extension(path);
        return ext == ".obj" || ext == ".gltf" || ext == ".glb";
    }

    bool ModelImporter::ParseObj(const std::string& text, Geometry::PrimitiveData& out, ModelInfo* info, std::string* error, const std::string& baseDir)
    {
        out = Geometry::PrimitiveData{};
        MeshBuilder builder(out);
        std::vector<Vec3> positions;
        std::vector<Vec2> texcoords;
        std::vector<Vec3> normals;
        // (konum, doku, normal) üçlüsü başına bir köşe: aynı konum farklı UV/normal ile çoğaltılır (dikişler).
        std::map<std::tuple<uint32_t, uint32_t, uint32_t>, uint32_t> corners;
        std::map<std::string, SurfaceMaterial> library;
        std::vector<SurfaceMaterial> materials;
        std::map<std::string, uint32_t> materialIndex;
        uint32_t currentMaterial = std::numeric_limits<uint32_t>::max();
        const fs::path dir = baseDir.empty() ? fs::path() : fs::u8path(baseDir);

        auto materialFor = [&](const std::string& name) -> uint32_t {
            const auto it = materialIndex.find(name);
            if (it != materialIndex.end()) return it->second;
            SurfaceMaterial m;
            const auto lib = library.find(name);
            if (lib != library.end()) m = lib->second;
            else
            {
                m.name = name.empty() ? "Varsayılan" : name;
                if (!name.empty()) Warn(info, "MTL'de bulunmayan malzeme: " + name);
            }
            const uint32_t index = static_cast<uint32_t>(materials.size());
            materials.push_back(m);
            materialIndex.emplace(name, index);
            return index;
        };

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
            auto isKey = [&](const char* key) {
                const size_t n = std::strlen(key);
                return std::strncmp(s, key, n) == 0 && (s[n] == ' ' || s[n] == '\t' || s[n] == '\0');
            };
            if (isKey("v"))
            {
                char* end = nullptr;
                const float x = std::strtof(s + 2, &end);
                const float y = std::strtof(end, &end);
                const float z = std::strtof(end, &end);
                positions.push_back({ x, y, z });
            }
            else if (isKey("vt"))
            {
                char* end = nullptr;
                const float u = std::strtof(s + 3, &end);
                const float v = std::strtof(end, &end);
                texcoords.push_back({ u, 1.0f - v }); // OBJ: v yukarı → glTF/D3D: v aşağı
            }
            else if (isKey("vn"))
            {
                char* end = nullptr;
                const float x = std::strtof(s + 3, &end);
                const float y = std::strtof(end, &end);
                const float z = std::strtof(end, &end);
                normals.push_back({ x, y, z });
            }
            else if (isKey("f"))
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
                    uint32_t vi = 0, ti = 0, ni = 0;
                    bool hasT = false, hasN = false;
                    if (!ResolveObjIndex(value, positions.size(), vi))
                    {
                        if (error) *error = "Satır " + std::to_string(lineNumber) + ": geçersiz köşe dizini " + std::to_string(value);
                        return false;
                    }
                    p = end;
                    if (*p == '/')
                    {
                        ++p;
                        if (*p != '/')
                        {
                            const long t = std::strtol(p, &end, 10);
                            if (end != p) { hasT = ResolveObjIndex(t, texcoords.size(), ti); p = end; }
                        }
                        if (*p == '/')
                        {
                            ++p;
                            const long n = std::strtol(p, &end, 10);
                            if (end != p) { hasN = ResolveObjIndex(n, normals.size(), ni); p = end; }
                        }
                    }
                    while (*p && *p != ' ' && *p != '\t') ++p;
                    const auto key = std::make_tuple(vi, hasT ? ti + 1 : 0u, hasN ? ni + 1 : 0u);
                    auto it = corners.find(key);
                    if (it == corners.end())
                    {
                        Vec3 n{};
                        if (hasN)
                        {
                            n = normals[ni];
                            const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
                            if (len > 0.0f) n = { n.x / len, n.y / len, n.z / len };
                        }
                        builder.AddVertex(positions[vi], hasN ? &n : nullptr, hasT ? &texcoords[ti] : nullptr);
                        it = corners.emplace(key, static_cast<uint32_t>(out.vertices.size() - 1)).first;
                    }
                    face.push_back(it->second);
                }
                if (face.size() < 3) continue;
                if (currentMaterial == std::numeric_limits<uint32_t>::max()) currentMaterial = materialFor("");
                for (size_t i = 1; i + 1 < face.size(); ++i) builder.AddTriangle(currentMaterial, face[0], face[i], face[i + 1]);
                for (size_t i = 0; i < face.size(); ++i) builder.edges.Add(face[i], face[(i + 1) % face.size()], out.lines);
                if (!faceSinceGroup) { ++groups; faceSinceGroup = true; }
            }
            else if (isKey("o") || isKey("g"))
            {
                faceSinceGroup = false;
            }
            else if (isKey("usemtl"))
            {
                currentMaterial = materialFor(Trim(std::string(s + 6)));
            }
            else if (isKey("mtllib"))
            {
                std::istringstream names(std::string(s + 6));
                for (std::string name; names >> name;)
                {
                    const fs::path mtl = (dir / fs::u8path(name)).lexically_normal();
                    std::vector<char> bytes;
                    if (ReadFile(mtl.u8string(), bytes)) ParseMtl(std::string(bytes.begin(), bytes.end()), mtl.parent_path(), library, info);
                    else Warn(info, "Malzeme kütüphanesi açılamadı: " + mtl.u8string());
                }
            }
        }
        if (info)
        {
            info->format = "OBJ";
            info->meshes = groups;
            info->materials = materials;
        }
        builder.Finish(info);
        if (out.triangles.empty())
        {
            if (error) *error = "OBJ dosyasında yüz (f) yok.";
            return false;
        }
        return true;
    }

    bool ModelImporter::Import(const std::string& path, Geometry::PrimitiveData& out, ModelInfo* info, std::string* error, const ModelImportOptions& options)
    {
        if (info) *info = ModelInfo{};
        const std::string ext = Extension(path);
        if (ext == ".gltf" || ext == ".glb") return ImportGltf(path, out, info, error, options);
        if (ext == ".obj")
        {
            std::vector<char> bytes;
            if (!ReadFile(path, bytes))
            {
                if (error) *error = "Dosya açılamadı: " + path;
                return false;
            }
            const std::string dir = fs::absolute(fs::u8path(path)).parent_path().u8string();
            return ParseObj(std::string(bytes.begin(), bytes.end()), out, info, error, dir);
        }
        if (error) *error = "Desteklenmeyen biçim (" + ext + "). Desteklenen: .obj, .gltf, .glb";
        return false;
    }
}
