#include "PlanetRenderer.h"

#include "../../Engine/Graphics/Mesh/LitMesh.h"
#include "../../Engine/Math/Half.h"
#include "../../Engine/Physics/CraterTerrain.h"
#include "../../Engine/Physics/PhysicsWorld.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <future>
#include <thread>

namespace NebulaApp
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        constexpr int N = PlanetRenderer::GridCells;
        constexpr int V = N + 1;
        constexpr int T = PlanetRenderer::NormalTexels;
        constexpr int S = PlanetRenderer::NormalSamples;

        // Küp yüzleri: n normal, a ve b yüz içi eksenler (a × b = n).
        constexpr double Faces[6][3][3] = {
            { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } },  { { -1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },
            { { 0, 1, 0 }, { 0, 0, 1 }, { 1, 0, 0 } },  { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } },
            { { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } },  { { 0, 0, -1 }, { 0, 1, 0 }, { 1, 0, 0 } } };

        struct D3 { double x = 0, y = 0, z = 0; };
        D3 operator+(D3 a, D3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
        D3 operator-(D3 a, D3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
        D3 operator*(D3 a, double s) { return { a.x * s, a.y * s, a.z * s }; }
        double Dot(D3 a, D3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
        D3 Cross(D3 a, D3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
        double Len(D3 a) { return std::sqrt(Dot(a, a)); }
        D3 Unit(D3 a) { return a * (1.0 / Len(a)); }

        // Yüz parametresi (s, t) ∈ [−1, 1]² → birim yön (tanjant eşlemesi).
        D3 Direction(int face, double s, double t)
        {
            const auto& f = Faces[face];
            const double ts = std::tan(0.25 * Pi * s), tt = std::tan(0.25 * Pi * t);
            return Unit({ f[0][0] + f[1][0] * ts + f[2][0] * tt, f[0][1] + f[1][1] * ts + f[2][1] * tt, f[0][2] + f[1][2] * ts + f[2][2] * tt });
        }

        struct ChunkData
        {
            Nebula::MeshDescription mesh;
            std::vector<float> normals;     // T² × 3, ortalama nesne uzayı normalleri (normalleştirilmemiş)
            std::vector<std::byte> normalPixels; // aynısı RGBA16F
            D3 center;              // cisim merkezine göre
            double radius = 0.0;    // sınır küresi
            double error = 0.0;     // geometrik hata ε (m)
            double cell = 0.0;      // hücre boyu (m)
            double maxRadius = 0.0; // öbekteki en büyük yüzey yarıçapı
            D3 corners[5];          // köşe yönleri + orta yön (ufuk sınaması)
        };

        // Bir öbeğin CPU verisi (arka iş parçacığı; yalnız okunan şekil ve harita).
        std::unique_ptr<ChunkData> BuildChunk(const Nebula::CraterTerrain::Shape& planet, const double frame[9], int face, double s0, double t0, double size)
        {
            auto data = std::make_unique<ChunkData>();
            const double R = planet.radius;
            const D3 mid = Direction(face, s0 + 0.5 * size, t0 + 0.5 * size);
            data->corners[0] = Direction(face, s0, t0);
            data->corners[1] = Direction(face, s0 + size, t0);
            data->corners[2] = Direction(face, s0, t0 + size);
            data->corners[3] = Direction(face, s0 + size, t0 + size);
            data->corners[4] = mid;
            double angle = 0.0;   // öbeğin orta yönden açısal yarıçapı (köşeler en uzaktır)
            for (int k = 0; k < 4; ++k) angle = std::max(angle, std::acos(std::clamp(Dot(mid, data->corners[k]), -1.0, 1.0)));

            // Yalnız öbeğe etki edebilen kraterler (etki açısı + öbek açısı içinde): yükseklik hesabı hızlanır.
            Nebula::CraterTerrain::Shape shape = planet;
            std::vector<Nebula::CraterFeature> local;
            if (planet.craters)
                for (const Nebula::CraterFeature& c : *planet.craters)
                {
                    const double reach = Nebula::CraterTerrain::Reach * c.radius / R;
                    const D3 cd{ c.direction[0], c.direction[1], c.direction[2] };
                    if (std::acos(std::clamp(Dot(cd, mid), -1.0, 1.0)) < angle + reach + 1e-9) local.push_back(c);
                }
            shape.craters = &local;

            auto surface = [&](const D3& u, double* normal) {
                const double uu[3] = { u.x, u.y, u.z };
                double grad[3];
                const double h = Nebula::CraterTerrain::Height(shape, uu, normal ? grad : nullptr);
                if (normal) Nebula::CraterTerrain::SurfaceNormal(shape, uu, h, grad, normal);
                return u * (R + h);
            };

            std::vector<D3> pos(size_t(V) * V), nrm(size_t(V) * V);
            std::vector<double> lon(size_t(V) * V), lat(size_t(V) * V);
            const double step = size / N;
            for (int j = 0; j < V; ++j)
                for (int i = 0; i < V; ++i)
                {
                    const D3 u = Direction(face, s0 + i * step, t0 + j * step);
                    double n[3];
                    const size_t k = size_t(j) * V + i;
                    pos[k] = surface(u, n);
                    nrm[k] = { n[0], n[1], n[2] };
                    // Renk haritası: gövde çerçevesinde boylam/enlem (eşdikdörtgen).
                    const double bx = frame[0] * u.x + frame[1] * u.y + frame[2] * u.z;
                    const double by = frame[3] * u.x + frame[4] * u.y + frame[5] * u.z;
                    const double bz = frame[6] * u.x + frame[7] * u.y + frame[8] * u.z;
                    lon[k] = std::atan2(by, bx);
                    lat[k] = std::asin(std::clamp(bz, -1.0, 1.0));
                }

            // Geometrik hata: hücre ortasındaki gerçek nokta ile dört köşenin ortalaması arasındaki uzaklık (en büyük).
            double error = 0.0, maxR = 0.0, cell = 0.0;
            for (const D3& p : pos) maxR = std::max(maxR, Len(p));
            for (int j = 0; j < N; ++j)
                for (int i = 0; i < N; ++i)
                {
                    const D3 p = surface(Direction(face, s0 + (i + 0.5) * step, t0 + (j + 0.5) * step), nullptr);
                    const size_t a = size_t(j) * V + i;
                    const D3 avg = (pos[a] + pos[a + 1] + pos[a + V] + pos[a + V + 1]) * 0.25;
                    error = std::max(error, Len(p - avg));
                    maxR = std::max(maxR, Len(p));
                    cell = std::max(cell, Len(pos[a + 1] - pos[a]));
                }
            data->error = error;
            data->cell = cell;
            data->maxRadius = maxR;

            // Normal haritası: teksel (a, b) merkezi s = s0 + size a / (T − 1) (kenar teksel merkezleri öbek kenarındadır,
            // komşu öbeklerle aynı noktalar). Teksel, kapladığı [±Δ/2]² parçasındaki S × S düzgün alt örneğin birim
            // normallerinin ortalamasıdır (kutu süzgeci; ortalama normalleştirilmez, boyu dağılımın genişliğini taşır).
            {
                const double texel = size / (T - 1);
                data->normals.resize(size_t(T) * T * 3);
                data->normalPixels.resize(size_t(T) * T * 4 * sizeof(uint16_t));
                uint16_t* px = reinterpret_cast<uint16_t*>(data->normalPixels.data());
                const uint16_t one = Nebula::FloatToHalf(1.0f);
                for (int b = 0; b < T; ++b)
                    for (int a = 0; a < T; ++a)
                    {
                        D3 sum;
                        for (int q = 0; q < S; ++q)
                            for (int p = 0; p < S; ++p)
                            {
                                const double s = s0 + texel * (a + (p + 0.5) / S - 0.5);
                                const double t = t0 + texel * (b + (q + 0.5) / S - 0.5);
                                double n[3];
                                surface(Direction(face, s, t), n);
                                sum = sum + D3{ n[0], n[1], n[2] };
                            }
                        sum = sum * (1.0 / (S * S));
                        const size_t k = size_t(b) * T + a;
                        float* o = &data->normals[k * 3];
                        o[0] = float(sum.x); o[1] = float(sum.y); o[2] = float(sum.z);
                        px[k * 4 + 0] = Nebula::FloatToHalf(o[0]);
                        px[k * 4 + 1] = Nebula::FloatToHalf(o[1]);
                        px[k * 4 + 2] = Nebula::FloatToHalf(o[2]);
                        px[k * 4 + 3] = one;
                    }
            }

            // Merkez: orta köşe; sınır küresi tüm köşeleri (etekler dahil) kapsar.
            const D3 center = pos[size_t(N / 2) * V + N / 2];
            data->center = center;
            // Etek derinliği: komşu (daha kaba) öbeğin hatasını örtecek kadar (Ulrich §4). Komşu bir-iki düzey kaba
            // olabilir ve hatası bu öbeğinkinden çok büyük olabilir (ör. komşuda krater): derinlik hücre boyuyla da
            // sınırlanır (kaba komşunun hatası ≲ eğim × hücresi). Etekler yüzeyin altındadır, yalnız çatlaktan görünür.
            const double skirt = std::max(8.0 * error, 2.0 * cell);

            // UV: boylam dikişi (±180°) öbek içinde açılmasın diye orta boylama göre sarılır (örnekleyici tekrar eder).
            const double lonMid = lon[size_t(N / 2) * V + N / 2];
            Nebula::MeshDescription& m = data->mesh;
            m.layout = Nebula::Geometry::LitVertexUV1Layout();
            m.vertexStrideBytes = Nebula::Geometry::LitVertexUV1Floats * sizeof(float);
            m.topology = Nebula::PrimitiveTopology::Triangles;
            const size_t skirtCount = size_t(4) * V;
            m.vertices.reserve((size_t(V) * V + skirtCount) * Nebula::Geometry::LitVertexUV1Floats);
            double radius = 0.0;
            auto emit = [&](const D3& p, size_t k) {
                double l = lon[k];
                while (l - lonMid > Pi) l -= 2.0 * Pi;
                while (l - lonMid < -Pi) l += 2.0 * Pi;
                const D3 r = p - center;
                radius = std::max(radius, Len(r));
                const float v[10] = { float(r.x), float(r.y), float(r.z), float(nrm[k].x), float(nrm[k].y), float(nrm[k].z),
                    float((l + Pi) / (2.0 * Pi)), float((0.5 * Pi - lat[k]) / Pi),
                    float(PlanetRenderer::NormalUV(double(k % V) / N)), float(PlanetRenderer::NormalUV(double(k / V) / N)) };
                m.vertices.insert(m.vertices.end(), v, v + 10);
            };
            for (size_t k = 0; k < pos.size(); ++k) emit(pos[k], k);
            // Etek köşeleri: kenar köşelerinin radyal olarak içe indirilmiş kopyası (aynı normal ve UV).
            std::vector<uint32_t> edge[4];   // her kenar için ızgara dizini, sırayla
            for (int i = 0; i < V; ++i)
            {
                edge[0].push_back(uint32_t(i));                       // t = t0
                edge[1].push_back(uint32_t(N * V + i));               // t = t0 + size
                edge[2].push_back(uint32_t(i * V));                   // s = s0
                edge[3].push_back(uint32_t(i * V + N));               // s = s0 + size
            }
            uint32_t next = uint32_t(pos.size());
            std::vector<uint32_t> skirtIndex[4];
            for (int e = 0; e < 4; ++e)
                for (uint32_t g : edge[e])
                {
                    const D3 p = pos[g];
                    emit(p - Unit(p) * skirt, g);
                    skirtIndex[e].push_back(next++);
                }
            data->radius = radius;

            // Üçgenler dışa bakar (saat yönü tersine, dışarıdan): geometrik normal ile dış yön karşılaştırılıp düzeltilir.
            std::vector<D3> all = pos;
            for (int e = 0; e < 4; ++e)
                for (uint32_t g : edge[e]) all.push_back(pos[g] - Unit(pos[g]) * skirt);
            auto triangle = [&](uint32_t a, uint32_t b, uint32_t c, const D3& outward) {
                const D3 n = Cross(all[b] - all[a], all[c] - all[a]);
                if (Dot(n, outward) < 0.0) std::swap(b, c);
                m.indices.insert(m.indices.end(), { a, b, c });
            };
            m.indices.reserve(size_t(N) * N * 6 + size_t(4) * N * 6);
            for (int j = 0; j < N; ++j)
                for (int i = 0; i < N; ++i)
                {
                    const uint32_t a = uint32_t(j * V + i), b = a + 1, c = a + V, d = a + V + 1;
                    const D3 up = Unit(pos[a] + pos[d]);
                    triangle(a, b, d, up);
                    triangle(a, d, c, up);
                }
            // Etekler: öbek dışına bakar (çatlaktan bakan göz eteğin dış yüzünü görür).
            for (int e = 0; e < 4; ++e)
                for (int i = 0; i < N; ++i)
                {
                    const uint32_t a = edge[e][i], b = edge[e][i + 1], c = skirtIndex[e][i], d = skirtIndex[e][i + 1];
                    const D3 outward = all[a] + all[b] - center * 2.0;
                    triangle(a, b, d, outward);
                    triangle(a, d, c, outward);
                }
            return data;
        }

        // Ufuk ayıklaması (Ring 2013): göz E, örtücü küre yarıçapı ro (cisim merkezine göre). Nokta küre arkasında mı?
        bool Occluded(const D3& eye, double ro, const D3& point)
        {
            const D3 vc = eye * (1.0 / ro);
            const double vh = Dot(vc, vc) - 1.0;
            if (vh <= 0.0) return false;
            const D3 vt = point * (1.0 / ro) - vc;
            const double vtDotVc = -Dot(vt, vc);
            return vtDotVc > vh && vtDotVc * vtDotVc / Dot(vt, vt) > vh;
        }
    }

    struct PlanetRenderer::Node
    {
        int face = 0, level = 0;
        double s0 = -1.0, t0 = -1.0, size = 2.0;
        std::unique_ptr<ChunkData> data;      // kurulunca (mesh dışındaki bilgiler)
        std::shared_ptr<Nebula::Mesh> mesh;
        std::shared_ptr<Nebula::Texture> normalMap;
        std::future<std::unique_ptr<ChunkData>> pending;
        std::unique_ptr<Node> children[4];
        uint64_t lastUsed = 0;

        bool Busy() const
        {
            if (pending.valid()) return true;
            for (const auto& c : children) if (c && c->Busy()) return true;
            return false;
        }
        uint64_t LastUsedInSubtree() const
        {
            uint64_t t = lastUsed;
            for (const auto& c : children) if (c) t = std::max(t, c->LastUsedInSubtree());
            return t;
        }
        size_t Count() const
        {
            size_t n = 1;
            for (const auto& c : children) if (c) n += c->Count();
            return n;
        }
    };

    struct PlanetRenderer::Planet
    {
        uint64_t fingerprint = 0;
        uint64_t lastUsed = 0;
        Nebula::ColliderComponent collider;   // kopya: şekil buna işaret eder, arka iş parçacıkları güvenle okur
        Nebula::CraterTerrain::Shape shape;
        std::unique_ptr<Node> roots[6];
        std::vector<Node*> pending;
        std::string error;

        ~Planet()
        {
            // Bekleyen kurulumlar biter (future yıkıcısı bekler); ağaç ondan sonra silinir.
            for (Node* n : pending) if (n->pending.valid()) n->pending.wait();
        }
    };

    Nebula::MeshDescription PlanetRenderer::BuildChunkMesh(const Nebula::ColliderComponent& collider, double radius, int face,
        double s0, double t0, double size, double center[3], double* error, std::vector<float>* normals)
    {
        const Nebula::CraterTerrain::Shape shape = Nebula::CraterTerrain::MakeShape(collider, radius);
        if (!shape.Valid()) return {};
        std::unique_ptr<ChunkData> d = BuildChunk(shape, collider.reliefFrame, face, s0, t0, size);
        center[0] = d->center.x; center[1] = d->center.y; center[2] = d->center.z;
        if (error) *error = d->error;
        if (normals) *normals = std::move(d->normals);
        return std::move(d->mesh);
    }

    PlanetRenderer::PlanetRenderer() = default;
    PlanetRenderer::~PlanetRenderer() { Shutdown(); }

    void PlanetRenderer::Shutdown()
    {
        m_planets.clear();
        m_inFlight = 0;
    }

    PlanetRenderer::Stats PlanetRenderer::GetStats() const { return m_last; }

    void PlanetRenderer::Request(Planet& planet, Node& node)
    {
        if (node.mesh || node.pending.valid()) return;
        const size_t maxInFlight = std::clamp<size_t>(std::thread::hardware_concurrency() > 2 ? std::thread::hardware_concurrency() - 2 : 1, 1, 8);
        if (m_inFlight >= maxInFlight) return;
        const Nebula::CraterTerrain::Shape* shape = &planet.shape;
        const double* frame = planet.collider.reliefFrame;
        const int face = node.face;
        const double s0 = node.s0, t0 = node.t0, size = node.size;
        node.pending = std::async(std::launch::async, [shape, frame, face, s0, t0, size] { return BuildChunk(*shape, frame, face, s0, t0, size); });
        planet.pending.push_back(&node);
        ++m_inFlight;
    }

    void PlanetRenderer::Visit(Planet& planet, Node& node, const FrameContext& frame, const DVec3& center, std::vector<Chunk>& out)
    {
        node.lastUsed = m_frame;
        if (!node.mesh) { Request(planet, node); return; }
        const ChunkData& d = *node.data;

        // Görüş hacmi yan düzlemleri (Gribb & Hartmann): çizim uzayında sınır küresi.
        const DVec3 world = center + DVec3(d.center.x, d.center.y, d.center.z);
        const DVec3 rel = world - frame.origin;
        const float* m = frame.viewProjection.m;
        for (int p = 0; p < 4; ++p)
        {
            const int row = p / 2;
            const double sign = (p % 2) ? -1.0 : 1.0;
            const double a = m[3] + sign * m[row], b = m[7] + sign * m[4 + row], c = m[11] + sign * m[8 + row], w = m[15] + sign * m[12 + row];
            const double l = std::sqrt(a * a + b * b + c * c);
            if (l > 0.0 && (a * rel.x + b * rel.y + c * rel.z + w) / l < -d.radius) return;
        }
        // Ufuk: öbeğin köşe yönleri en büyük yarıçapta küre arkasındaysa öbek görünmez.
        const DVec3 eyeD = frame.origin - center;
        const D3 eye{ eyeD.x, eyeD.y, eyeD.z };
        const double ro = planet.shape.radius + planet.shape.minHeight;
        bool hidden = ro > 0.0;
        for (int k = 0; k < 5 && hidden; ++k) hidden = Occluded(eye, ro, d.corners[k] * d.maxRadius);
        if (hidden) return;

        // Ekran hatası: ρ = ε K / D; normal haritası tekselinin ekran boyu texel K / D.
        const double distance = std::max(Length(rel) - d.radius, 1e-3);
        const double K = frame.viewportHeight / (2.0 * std::tan(std::max(frame.fovYRadians, 1e-3f) * 0.5));
        const double texel = d.cell * N / (T - 1);
        const bool split = node.level < MaxLevel && (d.error * K / distance > Tau || texel * K / distance > TexelPixels);
        if (split)
        {
            bool ready = true;
            for (int q = 0; q < 4; ++q)
            {
                if (!node.children[q])
                {
                    auto child = std::make_unique<Node>();
                    child->face = node.face;
                    child->level = node.level + 1;
                    child->size = node.size * 0.5;
                    child->s0 = node.s0 + (q & 1) * child->size;
                    child->t0 = node.t0 + (q >> 1) * child->size;
                    node.children[q] = std::move(child);
                }
                Node& c = *node.children[q];
                c.lastUsed = m_frame;
                if (!c.mesh) { Request(planet, c); ready = false; }
            }
            if (ready)
            {
                for (auto& c : node.children) Visit(planet, *c, frame, center, out);
                return;
            }
        }
        else if (node.children[0] || node.children[1] || node.children[2] || node.children[3])
        {
            // Önbellek: ~10 s kullanılmayan alt ağaç silinir (kurulumu süren yoksa).
            bool stale = true;
            for (const auto& c : node.children) if (c && (c->Busy() || c->LastUsedInSubtree() + 600 > m_frame)) stale = false;
            if (stale) for (auto& c : node.children) c.reset();
        }
        out.push_back({ node.mesh, node.normalMap, world, d.radius });
    }

    void PlanetRenderer::Select(const std::string& meshName, const Nebula::Entity& body, const FrameContext& frame, std::vector<Chunk>& out)
    {
        if (!m_renderer || !body.collider || !body.collider->IsTerrain()) return;
        const Nebula::ColliderComponent& collider = *body.collider;
        const double radius = Nebula::ColliderWorldRadius(body);

        // Parmak izi (FNV-1a): çarpıştırıcı değişince ağaç baştan kurulur.
        uint64_t h = 1469598103934665603ull;
        auto mix = [&](const void* p, size_t n) {
            const unsigned char* c = static_cast<const unsigned char*>(p);
            for (size_t i = 0; i < n; ++i) { h ^= c[i]; h *= 1099511628211ull; }
        };
        mix(&radius, sizeof radius);
        mix(collider.reliefMap.data(), collider.reliefMap.size());
        mix(&collider.reliefBase, sizeof collider.reliefBase);
        mix(&collider.reliefScale, sizeof collider.reliefScale);
        mix(collider.reliefFrame, sizeof collider.reliefFrame);
        for (const Nebula::CraterFeature& c : collider.craters) { mix(c.direction, sizeof c.direction); mix(&c.radius, sizeof c.radius); }

        std::unique_ptr<Planet>& slot = m_planets[meshName];
        if (!slot || slot->fingerprint != h)
        {
            if (slot) m_inFlight -= std::min(m_inFlight, slot->pending.size());
            slot.reset();
            auto planet = std::make_unique<Planet>();
            planet->fingerprint = h;
            planet->collider = collider;
            planet->shape = Nebula::CraterTerrain::MakeShape(planet->collider, radius, &planet->error);
            for (int f = 0; f < 6; ++f)
            {
                planet->roots[f] = std::make_unique<Node>();
                planet->roots[f]->face = f;
            }
            slot = std::move(planet);
        }
        Planet& planet = *slot;
        planet.lastUsed = m_frame;
        if (!planet.shape.Valid()) { m_stats.error = planet.error; return; }

        // Biten kurulumlar GPU'ya yüklenir (kare başına sınırlı).
        for (size_t i = 0; i < planet.pending.size();)
        {
            Node* n = planet.pending[i];
            if (m_uploads < 48 && n->pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            {
                n->data = n->pending.get();
                n->mesh = m_renderer->CreateMesh(n->data->mesh);
                Nebula::TextureDescription td;
                td.width = td.height = uint32_t(T);
                td.format = Nebula::TextureFormat::RGBA16F;
                td.pixels = std::move(n->data->normalPixels);
                td.generateMips = true;
                td.clampToEdge = true;
                td.debugName = "Planet chunk normals";
                n->normalMap = m_renderer->CreateTexture(td);
                n->data->mesh = {};   // CPU kopyaları gerekmez
                n->data->normals = {};
                ++m_uploads;
                ++m_stats.built;
                --m_inFlight;
                planet.pending[i] = planet.pending.back();
                planet.pending.pop_back();
                continue;
            }
            ++i;
        }

        const DVec3 center = body.transform.position;
        const size_t before = out.size();
        for (auto& root : planet.roots) Visit(planet, *root, frame, center, out);
        m_stats.drawn += out.size() - before;
        m_stats.pending += planet.pending.size();
        for (auto& root : planet.roots) m_stats.nodes += root->Count();
        if (!planet.error.empty()) m_stats.error = planet.error;
    }

    void PlanetRenderer::EndFrame()
    {
        // Bu karede seçilmeyen gezegenler bırakılır (sahne değişti ya da mesh kaldırıldı).
        for (auto it = m_planets.begin(); it != m_planets.end();)
        {
            if (it->second->lastUsed != m_frame)
            {
                m_inFlight -= std::min(m_inFlight, it->second->pending.size());
                it = m_planets.erase(it);
            }
            else ++it;
        }
        ++m_frame;
        m_uploads = 0;
        m_last = m_stats;
        m_stats = {};
        m_stats.built = m_last.built;
    }
}
