#include "RockFieldRenderer.h"

#include "../../Engine/Physics/PhysicsWorld.h"
#include "../Assets/TerrainMesh.h"

#include <algorithm>
#include <cmath>

namespace NebulaApp
{
    void RockFieldRenderer::Shutdown()
    {
        m_fields.clear();
        m_buffer.reset();
        m_capacity = 0;
        m_instances.clear();
    }

    std::string RockFieldRenderer::LodName(const std::string& mesh, int lod)
    {
        const size_t dot = mesh.find_last_of('.');
        if (lod <= 0 || dot == std::string::npos) return mesh;
        return mesh.substr(0, dot) + "_lod" + std::to_string(lod) + mesh.substr(dot);
    }

    void RockFieldRenderer::Select(const std::string& name, const Nebula::RockFieldComponent& field, const Nebula::Entity& body,
        const FrameContext& frame, std::vector<Batch>& batches, float& reach)
    {
        using namespace Nebula;
        reach = 0.0f;
        if (!m_renderer || !m_renderer->SupportsCompute() || frame.orthographic || field.meshes.empty() || !body.collider || !body.collider->IsTerrain())
            return;   // SupportsCompute: yapılandırılmış tampon (GL 4.3 SSBO) gerekir
        const double radius = ColliderWorldRadius(body);

        uint64_t h = TerrainMesh::Fingerprint(*body.collider, radius);
        auto mix = [&](const void* data, size_t size) {
            const unsigned char* p = static_cast<const unsigned char*>(data);
            for (size_t i = 0; i < size; ++i) { h ^= p[i]; h *= 1099511628211ull; }
        };
        mix(&field.seed, sizeof field.seed); mix(&field.coverage, sizeof field.coverage);
        mix(&field.minDiameter, sizeof field.minDiameter); mix(&field.maxDiameter, sizeof field.maxDiameter);
        for (const RockFieldComponent::Clearing& c : field.clearings) { mix(c.direction, sizeof c.direction); mix(&c.radius, sizeof c.radius); }
        std::unique_ptr<Field>& slot = m_fields[name];
        if (!slot || slot->fingerprint != h)
        {
            slot = std::make_unique<Field>();
            slot->fingerprint = h;
            slot->collider = *body.collider;
            slot->shape = CraterTerrain::MakeShape(slot->collider, radius);
        }
        Field& f = *slot;
        f.lastUsed = m_frame;
        if (!f.shape.Valid()) return;

        // Göz, cismin yerel ekseninde.
        double R[9];
        RotationMatrix(body.transform, R);
        const DVec3 w = frame.origin + DVec3{ frame.cameraPosition.x, frame.cameraPosition.y, frame.cameraPosition.z } - body.transform.position;
        const double eye[3] = { R[0] * w.x + R[3] * w.y + R[6] * w.z, R[1] * w.x + R[4] * w.y + R[7] * w.z, R[2] * w.x + R[5] * w.y + R[8] * w.z };
        const double eyeRadius = std::sqrt(eye[0] * eye[0] + eye[1] * eye[1] + eye[2] * eye[2]);
        if (!(eyeRadius > 0.0)) return;
        const double direction[3] = { eye[0] / eyeRadius, eye[1] / eyeRadius, eye[2] / eyeRadius };
        // K: piksel = K · boy / uzaklık. Uzun odakta alan sınırsız büyümesin: en çok 2400 (1080p'de ~25°).
        const double K = std::min(frame.viewportHeight / (2.0 * std::tan(std::max(frame.fovYRadians, 1e-3f) * 0.5)), 2400.0);
        // Yüzeyden yükseklik (gözün altındaki noktaya); bundan yakın kaya yoktur.
        const double altitude = std::max(0.0, eyeRadius - radius - CraterTerrain::Height(f.shape, direction));

        // Görüş hacmi yan düzlemleri (Gribb & Hartmann 2001), birim normalli.
        double planes[4][4];
        for (int p = 0; p < 4; ++p)
        {
            const float* m = frame.viewProjection.m;
            const int row = p / 2;
            const double sign = (p % 2) ? -1.0 : 1.0;
            for (int c = 0; c < 4; ++c) planes[p][c] = m[c * 4 + 3] + sign * m[c * 4 + row];
            const double l = std::sqrt(planes[p][0] * planes[p][0] + planes[p][1] * planes[p][1] + planes[p][2] * planes[p][2]);
            if (l > 0.0) for (double& v : planes[p]) v /= l;
        }
        double bodyQ[4];   // cismin dönüşü (dördey), kaya duruşuna eklenir
        {
            const double t = R[0] + R[4] + R[8];
            if (t > 0.0) { const double s = std::sqrt(t + 1.0) * 2.0; bodyQ[3] = 0.25 * s; bodyQ[0] = (R[7] - R[5]) / s; bodyQ[1] = (R[2] - R[6]) / s; bodyQ[2] = (R[3] - R[1]) / s; }
            else
            {
                const int a = R[0] > R[4] ? (R[0] > R[8] ? 0 : 2) : (R[4] > R[8] ? 1 : 2), b = (a + 1) % 3, c = (a + 2) % 3;
                const double s = std::sqrt(std::max(1.0 + R[a * 4] - R[b * 4] - R[c * 4], 1e-12)) * 2.0;
                bodyQ[a] = 0.25 * s; bodyQ[b] = (R[a * 3 + b] + R[b * 3 + a]) / s; bodyQ[c] = (R[a * 3 + c] + R[c * 3 + a]) / s;
                bodyQ[3] = (R[c * 3 + b] - R[b * 3 + c]) / s;
            }
        }

        std::vector<std::vector<float>> buckets(field.meshes.size() * 3);
        const DVec3 toDraw = body.transform.position - frame.origin;
        size_t budget = RocksPerFrame;
        for (int c = RockField::ClassCount(field) - 1; c >= 0; --c)   // büyükler önce: bütçe görünür olana gider
        {
            double low = 0.0, high = 0.0;
            RockField::ClassRange(field, c, low, high);
            const double range = high * K / MinPixels;
            if (altitude >= range) continue;
            m_cells.clear();
            RockField::CellsAround(field, c, radius, direction, std::sqrt(range * range - altitude * altitude), m_cells);
            for (const RockField::Cell& id : m_cells)
            {
                auto it = f.cells.find(id);
                if (it == f.cells.end())
                {
                    if (budget == 0) { ++m_stats.pending; continue; }
                    it = f.cells.emplace(id, CachedCell{}).first;
                    RockField::Build(field, f.shape, id, it->second.rocks);
                    budget -= std::min(budget, it->second.rocks.size() + 1);
                }
                it->second.lastUsed = m_frame;
                m_stats.rocks += it->second.rocks.size();
                for (const RockField::Rock& rock : it->second.rocks)
                {
                    const double* p = rock.position;
                    const double x = R[0] * p[0] + R[1] * p[1] + R[2] * p[2] + toDraw.x, y = R[3] * p[0] + R[4] * p[1] + R[5] * p[2] + toDraw.y,
                        z = R[6] * p[0] + R[7] * p[1] + R[8] * p[2] + toDraw.z;
                    const double dx = x - frame.cameraPosition.x, dy = y - frame.cameraPosition.y, dz = z - frame.cameraPosition.z;
                    const double distance = std::sqrt(dx * dx + dy * dy + dz * dz), pixels = rock.diameter * K / std::max(distance, 1e-3);
                    if (pixels < MinPixels) continue;
                    bool visible = true;
                    for (int s = 0; s < 4 && visible; ++s)   // 4 D pay: ekran dışındaki kayanın gölgesi ekrana düşebilir
                        visible = planes[s][0] * x + planes[s][1] * y + planes[s][2] * z + planes[s][3] > -4.0 * rock.diameter;
                    if (!visible) continue;
                    reach = std::max(reach, static_cast<float>(distance) + rock.diameter);
                    const size_t shape = rock.shape % field.meshes.size();
                    const int lod = pixels > Lod0Pixels ? 0 : pixels > Lod1Pixels ? 1 : 2;
                    const float* q = rock.rotation;
                    const float instance[Pbr::InstanceFloats] = {
                        float(x), float(y), float(z), rock.diameter * 0.5f,   // modellerin yarıçapı ~1
                        float(bodyQ[3] * q[0] + bodyQ[0] * q[3] + bodyQ[1] * q[2] - bodyQ[2] * q[1]),
                        float(bodyQ[3] * q[1] - bodyQ[0] * q[2] + bodyQ[1] * q[3] + bodyQ[2] * q[0]),
                        float(bodyQ[3] * q[2] + bodyQ[0] * q[1] - bodyQ[1] * q[0] + bodyQ[2] * q[3]),
                        float(bodyQ[3] * q[3] - bodyQ[0] * q[0] - bodyQ[1] * q[1] - bodyQ[2] * q[2]),
                        rock.tone, float(rock.shape & 1023u) / 64.0f, float((rock.shape >> 10) & 1023u) / 64.0f, 0.0f };
                    std::vector<float>& bucket = buckets[shape * 3 + size_t(lod)];
                    bucket.insert(bucket.end(), instance, instance + Pbr::InstanceFloats);
                    ++m_stats.drawn;
                }
            }
        }
        for (size_t b = 0; b < buckets.size(); ++b)
        {
            if (buckets[b].empty()) continue;
            batches.push_back({ LodName(field.meshes[b / 3], int(b % 3)), uint32_t(m_instances.size() / Pbr::InstanceFloats),
                uint32_t(buckets[b].size() / Pbr::InstanceFloats) });
            m_instances.insert(m_instances.end(), buckets[b].begin(), buckets[b].end());
        }
        m_stats.cells += f.cells.size();
        for (auto it = f.cells.begin(); it != f.cells.end();)   // ~5 s kullanılmayan hücre bırakılır
            it = it->second.lastUsed + 300 < m_frame ? f.cells.erase(it) : std::next(it);

        // Tampon: örnekler bu karenin çizimlerinden önce yazılır. Büyürken iki kat ayrılır.
        const uint32_t count = uint32_t(m_instances.size() / Pbr::InstanceFloats);
        if (count == 0) return;
        if (count > m_capacity)
        {
            m_capacity = std::max(count * 2, 4096u);
            GpuBufferDescription d;
            d.elementSize = 16;
            d.elementCount = m_capacity * uint32_t(Pbr::InstanceFloats / 4);
            d.unorderedAccess = false;
            d.debugName = "Rock instances";
            m_buffer = m_renderer->CreateGpuBuffer(d);
        }
        m_renderer->WriteGpuBuffer(m_buffer, 0, count * uint32_t(Pbr::InstanceFloats / 4), m_instances.data());
    }

    void RockFieldRenderer::EndFrame()
    {
        for (auto it = m_fields.begin(); it != m_fields.end();)
            it = it->second->lastUsed != m_frame ? m_fields.erase(it) : std::next(it);
        m_instances.clear();
        ++m_frame;
        m_last = m_stats;
        m_stats = {};
    }
}
