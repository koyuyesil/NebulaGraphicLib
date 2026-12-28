#include "PlanetRenderer.h"

#include "../../Engine/Assets/ImageryPyramid.h"
#include "../../Engine/Graphics/Mesh/LitMesh.h"
#include "../../Engine/Graphics/RenderCore/BlockCompression.h"
#include "../../Engine/Math/Half.h"
#include "../../Engine/Physics/CraterTerrain.h"
#include "../../Engine/Physics/PhysicsWorld.h"
#include "../../Engine/Physics/ReliefMap.h"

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
        double FaceTangent(double s) { return std::tan(0.25 * Pi * s); }
        // Tanjantlar önceden (ızgarada satır ve sütun başına bir kez; sonuç aynıdır).
        D3 DirectionFromTangents(int face, double ts, double tt)
        {
            const auto& f = Faces[face];
            return Unit({ f[0][0] + f[1][0] * ts + f[2][0] * tt, f[0][1] + f[1][1] * ts + f[2][1] * tt, f[0][2] + f[1][2] * ts + f[2][2] * tt });
        }

        D3 Direction(int face, double s, double t) { return DirectionFromTangents(face, FaceTangent(s), FaceTangent(t)); }

        struct ChunkData
        {
            Nebula::MeshDescription mesh;
            std::vector<float> normals;     // T² × 3, ortalama nesne uzayı normalleri (normalleştirilmemiş)
            std::vector<std::byte> normalPixels; // aynısı RGBA16F
            int colorTexels = 0;    // renk dokusu kenarı C (MinColorTexels–ColorTexels, 2'nin kuvveti)
            std::vector<std::byte> colorPixels;  // kademeli görüntüden C²: BC7 mip zinciri ya da RGBA8 sRGB (yoksa boş)
            D3 center;              // cisim merkezine göre
            double radius = 0.0;    // sınır küresi
            double error = 0.0;     // geometrik hata ε (m)
            double cell = 0.0;      // hücre boyu (m)
            double maxRadius = 0.0; // öbekteki en büyük yüzey yarıçapı
            D3 corners[5];          // köşe yönleri + orta yön (ufuk sınaması)
        };

        // Bir öbeğin CPU verisi (arka iş parçacığı; yalnız okunan şekil ve harita).
        std::unique_ptr<ChunkData> BuildChunk(const Nebula::CraterTerrain::Shape& planet, const double frame[9], int face, double s0, double t0,
            double size, const Nebula::ImageryPyramid* imagery = nullptr, const Nebula::ImageryPyramid* night = nullptr, bool compress = false)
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
            // Hız: teksel karoları (Tile × Tile) için krater listesi yeniden süzülür; etki açısı dışındaki kraterin katkısı
            // tam sıfırdır (profil x ≥ Reach'te 0), sonuç değişmez.
            {
                constexpr int Tile = 16;
                const double texel = size / (T - 1);
                data->normals.resize(size_t(T) * T * 3);
                data->normalPixels.resize(size_t(T) * T * 4 * sizeof(uint16_t));
                uint16_t* px = reinterpret_cast<uint16_t*>(data->normalPixels.data());
                const uint16_t one = Nebula::FloatToHalf(1.0f);
                Nebula::CraterTerrain::Shape tileShape = planet;
                // Teksel küresel yükseklik haritasının pikselinden dört kat inceyse ve yerel ayrıntı (krater, yama, tesviye) yoksa
                // normal tekselin içinde doğrusal değişir: kutu ortalaması orta nokta örneğine eşittir (orta nokta kuralı, hata O(Δ²)).
                const bool smooth = planet.relief && !planet.patch && (!planet.pads || planet.pads->empty()) && planet.relief->Width() > 0
                    && 2.0 * angle / (T - 1) < 0.25 * 2.0 * Pi / double(planet.relief->Width());
                std::vector<Nebula::CraterFeature> tileCraters;
                std::vector<double> ts(size_t(T) * S), tt(size_t(T) * S);   // alt örnek sütun ve satırlarının tanjantı
                std::vector<double> centerS(size_t(T), 0.0), centerT(size_t(T), 0.0);   // teksel merkezleri
                for (int a = 0; a < T; ++a) { centerS[size_t(a)] = FaceTangent(s0 + texel * a); centerT[size_t(a)] = FaceTangent(t0 + texel * a); }
                for (int a = 0; a < T; ++a)
                    for (int p = 0; p < S; ++p)
                    {
                        ts[size_t(a) * S + p] = FaceTangent(s0 + texel * (a + (p + 0.5) / S - 0.5));
                        tt[size_t(a) * S + p] = FaceTangent(t0 + texel * (a + (p + 0.5) / S - 0.5));
                    }
                for (int tb = 0; tb < T; tb += Tile)
                    for (int ta = 0; ta < T; ta += Tile)
                    {
                        // Karonun kapsadığı alt örnek bölgesi: [ta − ½, ta + Tile − ½] teksel.
                        const double sa = s0 + texel * (ta - 0.5), sb = s0 + texel * (ta + Tile - 0.5);
                        const double ua = t0 + texel * (tb - 0.5), ub = t0 + texel * (tb + Tile - 0.5);
                        const D3 tmid = Direction(face, 0.5 * (sa + sb), 0.5 * (ua + ub));
                        double tileAngle = 0.0;
                        for (const D3& corner : { Direction(face, sa, ua), Direction(face, sb, ua), Direction(face, sa, ub), Direction(face, sb, ub) })
                            tileAngle = std::max(tileAngle, std::acos(std::clamp(Dot(tmid, corner), -1.0, 1.0)));
                        tileCraters.clear();
                        for (const Nebula::CraterFeature& c : local)
                        {
                            const double reach = Nebula::CraterTerrain::Reach * c.radius / R;
                            const D3 cd{ c.direction[0], c.direction[1], c.direction[2] };
                            if (std::acos(std::clamp(Dot(cd, tmid), -1.0, 1.0)) < tileAngle + reach + 1e-9) tileCraters.push_back(c);
                        }
                        tileShape.craters = planet.craters ? &tileCraters : nullptr;
                        const bool single = smooth && tileCraters.empty();
                        for (int b = tb; b < std::min(tb + Tile, T); ++b)
                            for (int a = ta; a < std::min(ta + Tile, T); ++a)
                            {
                                D3 sum;
                                if (single)
                                {
                                    const D3 u = DirectionFromTangents(face, centerS[size_t(a)], centerT[size_t(b)]);
                                    const double uu[3] = { u.x, u.y, u.z };
                                    double grad[3], n[3];
                                    const double h = Nebula::CraterTerrain::Height(tileShape, uu, grad);
                                    Nebula::CraterTerrain::SurfaceNormal(tileShape, uu, h, grad, n);
                                    sum = { n[0], n[1], n[2] };
                                }
                                else for (int q = 0; q < S; ++q)
                                    for (int p = 0; p < S; ++p)
                                    {
                                        const D3 u = DirectionFromTangents(face, ts[size_t(a) * S + p], tt[size_t(b) * S + q]);
                                        const double uu[3] = { u.x, u.y, u.z };
                                        double grad[3], n[3];
                                        const double h = Nebula::CraterTerrain::Height(tileShape, uu, grad);
                                        Nebula::CraterTerrain::SurfaceNormal(tileShape, uu, h, grad, n);
                                        sum = sum + D3{ n[0], n[1], n[2] };
                                    }
                                if (!single) sum = sum * (1.0 / (S * S));
                                const size_t k = size_t(b) * T + a;
                                float* o = &data->normals[k * 3];
                                o[0] = float(sum.x); o[1] = float(sum.y); o[2] = float(sum.z);
                                px[k * 4 + 0] = Nebula::FloatToHalf(o[0]);
                                px[k * 4 + 1] = Nebula::FloatToHalf(o[1]);
                                px[k * 4 + 2] = Nebula::FloatToHalf(o[2]);
                                px[k * 4 + 3] = one;
                            }
                    }
            }

            // Renk dokusu (kademeli görüntü): teksel (a, b) merkezi s0 + size a / (C − 1): kenar tekselleri öbek kenarında,
            // normal haritası gibi. Pafta düzeyi teksel açısından seçilir (ImageryPyramid::LevelFor): öbek inceldikçe ince düzey, uzakta kaba
            // düzey (Cozzi & Ring böl. 12–13, görüntü katmanının öbek başına dokuya hazırlanması). Gövde çerçevesindeki birim yön
            // → boylam ve jeosentrik enlem → paftaların jeodezik enlemi.
            if (imagery && imagery->Valid())
            {
                const double chunkAngle = std::acos(std::clamp(Dot(Direction(face, s0, t0 + 0.5 * size),
                    Direction(face, s0 + size, t0 + 0.5 * size)), -1.0, 1.0));
                auto bodyDirection = [&](const D3& u) {
                    return D3{ frame[0] * u.x + frame[1] * u.y + frame[2] * u.z, frame[3] * u.x + frame[4] * u.y + frame[5] * u.z,
                        frame[6] * u.x + frame[7] * u.y + frame[8] * u.z };
                };
                // Doku boyu eldeki en ince paftadan: teksel, veri pikselinin yarısından ince olmaz (çift doğrusal örneklenen veri
                // bundan sık örneklenince yeni bilgi vermez). Küçültülebilen öbek paftadan çok küçüktür: 9 × 9 nokta paftayı kaçırmaz.
                double dataAngle = Pi;
                for (int j = 0; j <= 8; ++j)
                    for (int i = 0; i <= 8; ++i)
                    {
                        const D3 b = bodyDirection(Direction(face, s0 + size * i / 8.0, t0 + size * j / 8.0));
                        const double pointLon = std::atan2(b.y, b.x), pointLat = imagery->GeodeticLatitudeFromSine(b.z);
                        dataAngle = std::min(dataAngle, imagery->PixelAngle(std::max(imagery->FinestAt(pointLon, pointLat), 0)));
                        if (night && night->Valid()) dataAngle = std::min(dataAngle, night->PixelAngle(std::max(night->FinestAt(pointLon, pointLat), 0)));
                    }
                int C = PlanetRenderer::MinColorTexels;
                while (C < PlanetRenderer::ColorTexels && chunkAngle / (C - 1) > 0.5 * dataAngle) C *= 2;
                data->colorTexels = C;
                const double texel = size / (C - 1), texelAngle = chunkAngle / (C - 1);
                Nebula::ImageryPyramid::Cursor dayTile, nightTile;
                std::vector<double> ts(size_t(C), 0.0), tt(size_t(C), 0.0);
                for (int a = 0; a < C; ++a) { ts[size_t(a)] = FaceTangent(s0 + texel * a); tt[size_t(a)] = FaceTangent(t0 + texel * a); }
                data->colorPixels.resize(size_t(C) * C * 4);
                uint8_t* px = reinterpret_cast<uint8_t*>(data->colorPixels.data());
                for (int b = 0; b < C; ++b)
                    for (int a = 0; a < C; ++a)
                    {
                        const D3 u = DirectionFromTangents(face, ts[size_t(a)], tt[size_t(b)]);
                        const D3 body = bodyDirection(u);
                        float rgb[3] = { 0.0f, 0.0f, 0.0f };
                        const double sampleLon = std::atan2(body.y, body.x), sampleLat = imagery->GeodeticLatitudeFromSine(body.z);
                        imagery->Sample(sampleLon, sampleLat, texelAngle, rgb, &dayTile);
                        uint8_t* o = px + (size_t(b) * C + a) * 4;
                        for (int k = 0; k < 3; ++k) o[k] = uint8_t(std::lround(rgb[k] * 255.0f));
                        o[3] = 255;
                        if (night && night->Valid())
                        {
                            // Gece ışıkları ayrıntısı (gece pafta piramidi): doğrusal parlaklık L (Rec. 709), alfa = √L
                            // (karanlık uçta duyarlık). Renk tonu gölgelendiricide küresel gece dokusundan (Brovey dönüşümü).
                            float n[3] = { 0.0f, 0.0f, 0.0f };
                            night->Sample(sampleLon, sampleLat, texelAngle, n, &nightTile);
                            auto lin = [](float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };
                            const float L = 0.2126f * lin(n[0]) + 0.7152f * lin(n[1]) + 0.0722f * lin(n[2]);
                            o[3] = uint8_t(std::lround(std::sqrt(std::clamp(L, 0.0f, 1.0f)) * 255.0f));
                        }
                    }
                if (compress) data->colorPixels = Nebula::CompressBC7(px, uint32_t(C), uint32_t(C), true);
            }

            // Merkez: orta köşe; sınır küresi tüm köşeleri (etekler dahil) kapsar.
            const D3 center = pos[size_t(N / 2) * V + N / 2];
            data->center = center;
            // Etek derinliği: komşu (daha kaba) öbeğin hatasını örtecek kadar (Ulrich §4). Komşu bir-iki düzey kaba
            // olabilir ve hatası bu öbeğinkinden çok büyük olabilir (ör. komşuda krater): derinlik hücre boyuyla da
            // sınırlanır (kaba komşunun hatası ≲ eğim × hücresi). Etekler yüzeyin altındadır, yalnız çatlaktan görünür.
            const double skirt = std::max(8.0 * error, 2.0 * cell);

            // Geomorph farkı: ebeveyn öbek bu öbeğin çift dizinli köşelerinden oluşur (aynı yüz parametresi → aynı nokta) ve
            // dörtgenleri a–d köşegeniyle böler (aşağıdaki üçgenleme). Tek dizinli köşenin ebeveyn yüzeyindeki karşılığı o
            // kenarın ya da köşegenin ortasıdır.
            std::vector<D3> morph(pos.size());
            for (int j = 0; j < V; ++j)
                for (int i = 0; i < V; ++i)
                {
                    const size_t k = size_t(j) * V + i;
                    const bool oi = i & 1, oj = j & 1;
                    D3 target = pos[k];
                    if (oi && oj) target = (pos[k - V - 1] + pos[k + V + 1]) * 0.5;
                    else if (oi) target = (pos[k - 1] + pos[k + 1]) * 0.5;
                    else if (oj) target = (pos[k - V] + pos[k + V]) * 0.5;
                    morph[k] = target - pos[k];
                }

            // UV: boylam dikişi (±180°) öbek içinde açılmasın diye orta boylama göre sarılır (örnekleyici tekrar eder).
            const double lonMid = lon[size_t(N / 2) * V + N / 2];
            Nebula::MeshDescription& m = data->mesh;
            m.layout = Nebula::Geometry::LitVertexChunkLayout();
            m.vertexStrideBytes = Nebula::Geometry::LitVertexChunkFloats * sizeof(float);
            m.topology = Nebula::PrimitiveTopology::Triangles;
            const size_t skirtCount = size_t(4) * V;
            m.vertices.reserve((size_t(V) * V + skirtCount) * Nebula::Geometry::LitVertexChunkFloats);
            double radius = 0.0;
            auto emit = [&](const D3& p, size_t k) {
                double l = lon[k];
                while (l - lonMid > Pi) l -= 2.0 * Pi;
                while (l - lonMid < -Pi) l += 2.0 * Pi;
                const D3 r = p - center;
                radius = std::max(radius, Len(r));
                const float v[13] = { float(r.x), float(r.y), float(r.z), float(nrm[k].x), float(nrm[k].y), float(nrm[k].z),
                    float((l + Pi) / (2.0 * Pi)), float((0.5 * Pi - lat[k]) / Pi),
                    float(PlanetRenderer::NormalUV(double(k % V) / N)), float(PlanetRenderer::NormalUV(double(k / V) / N)),
                    float(morph[k].x), float(morph[k].y), float(morph[k].z) };   // etek köşesi kenar köşesinin farkıyla iner
                m.vertices.insert(m.vertices.end(), v, v + 13);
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
        std::shared_ptr<Nebula::Texture> colorMap;   // kademeli görüntü (varsa)
        std::future<std::unique_ptr<ChunkData>> pending;
        std::unique_ptr<Node> children[4];
        uint64_t lastUsed = 0;
        uint64_t requestedFrame = ~0ull;   // bu karede kuyruğa alındı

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
        std::shared_ptr<Nebula::ImageryPyramid> imagery;   // kademeli görüntü (yoksa boş)
        std::shared_ptr<Nebula::ImageryPyramid> night;     // gece ışıkları piramidi (yoksa boş; öbek dokusunun alfasına)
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
        m_requests.clear();
        m_planets.clear();
        m_inFlight = 0;
    }

    PlanetRenderer::Stats PlanetRenderer::GetStats() const { return m_last; }

    void PlanetRenderer::Request(Planet& planet, Node& node, double priority)
    {
        if (node.mesh || node.pending.valid() || node.requestedFrame == m_frame) return;
        node.requestedFrame = m_frame;
        m_requests.push_back({ &planet, &node, priority });
    }

    void PlanetRenderer::StartRequests()
    {
        // Arka plan kurucuları: çekirdek sayısı − 1 (ana iş parçacığı çizer), 1–8 arası.
        const unsigned hw = std::thread::hardware_concurrency();
        const size_t maxInFlight = std::clamp<size_t>(hw > 1 ? hw - 1 : 1, 1, 8);
        std::sort(m_requests.begin(), m_requests.end(), [](const PendingRequest& a, const PendingRequest& b) { return a.priority > b.priority; });
        for (const PendingRequest& r : m_requests)
        {
            if (m_inFlight >= maxInFlight) break;
            Node& node = *r.node;
            const Nebula::CraterTerrain::Shape* shape = &r.planet->shape;
            const double* frame = r.planet->collider.reliefFrame;
            const int face = node.face;
            const double s0 = node.s0, t0 = node.t0, size = node.size;
            std::shared_ptr<const Nebula::ImageryPyramid> imagery = r.planet->imagery;
            std::shared_ptr<const Nebula::ImageryPyramid> night = r.planet->night;
            const bool compress = m_renderer->SupportsCompute();   // D3D11 düzey 11 / OpenGL 4.3: BC7 var
            node.pending = std::async(std::launch::async, [shape, frame, face, s0, t0, size, imagery, night, compress] {
                return BuildChunk(*shape, frame, face, s0, t0, size, imagery.get(), night.get(), compress); });
            r.planet->pending.push_back(&node);
            ++m_inFlight;
        }
        m_requests.clear();
    }

    void PlanetRenderer::Visit(Planet& planet, Node& node, const FrameContext& frame, const DVec3& center, const ParentInfo& parent, std::vector<Chunk>& out)
    {
        node.lastUsed = m_frame;
        if (!node.mesh) { Request(planet, node, parent.node ? parent.split / parent.distance : 1e30); return; }
        const ChunkData& d = *node.data;

        // Görüş hacmi yan düzlemleri (Gribb & Hartmann): çizim uzayında sınır küresi.
        const double* R = m_rotation;   // gövde → dünya
        const DVec3 world = center + DVec3(R[0] * d.center.x + R[1] * d.center.y + R[2] * d.center.z,
            R[3] * d.center.x + R[4] * d.center.y + R[5] * d.center.z, R[6] * d.center.x + R[7] * d.center.y + R[8] * d.center.z);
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
        // Ufuk (Cozzi & Ring, "3D Engine Design for Virtual Globes" §12.4.3): öbek ancak sınır küresinin tamamı ufuk
        // düzleminin arkasındaysa (C·E + r|E| < ro²) ve köşe yönleri en büyük yarıçapta küre gölgesindeyse görünmez.
        // Yalnız örnek noktalarla sınamak büyük öbeklerde güvenli değildir: 100 km'den bakınca kök öbeğin dört köşesi ve
        // merkezi ufkun arkasında kalırken aracın altındaki iç bölge görünür (öbek atılır, hiç bölünmez, Ay kaybolurdu).
        const DVec3 eyeW = frame.origin - center;   // göz, yerel eksende (ufuk sınaması öbek köşeleriyle aynı eksende)
        const D3 eye{ R[0] * eyeW.x + R[3] * eyeW.y + R[6] * eyeW.z, R[1] * eyeW.x + R[4] * eyeW.y + R[7] * eyeW.z,
            R[2] * eyeW.x + R[5] * eyeW.y + R[8] * eyeW.z };
        const double ro = planet.shape.radius + planet.shape.minHeight;
        const D3 sphereCenter{ d.center.x, d.center.y, d.center.z };
        bool hidden = ro > 0.0 && Dot(sphereCenter, eye) + d.radius * std::sqrt(Dot(eye, eye)) < ro * ro;
        for (int k = 0; k < 5 && hidden; ++k) hidden = Occluded(eye, ro, d.corners[k] * d.maxRadius);
        if (hidden) return;

        // Ekran hatası ρ = ε K / D ve normal haritası tekselinin ekran boyu texel K / D eşiği aştığında bölünür; eşdeğer olarak
        // sınır küresine uzaklık bölünme uzaklığının (D) altına inince.
        const double distance = std::max(Length(rel) - d.radius, 1e-3);
        const double K = frame.viewportHeight / (2.0 * std::tan(std::max(frame.fovYRadians, 1e-3f) * 0.5));
        const double texel = d.cell * N / (T - 1);
        const double splitDistance = node.level < MaxLevel ? std::max(d.error * K / Tau, texel * K / TexelPixels) : 0.0;
        const bool split = distance < splitDistance;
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
                if (!c.mesh) { Request(planet, c, splitDistance / distance); ready = false; }
            }
            if (ready)
            {
                for (int q = 0; q < 4; ++q)
                {
                    const ParentInfo info{ &node, distance, splitDistance, q };
                    Visit(planet, *node.children[q], frame, center, info, out);
                }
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
        Chunk chunk;
        chunk.mesh = node.mesh;
        chunk.normalMap = node.normalMap;
        chunk.colorMap = node.colorMap;
        chunk.center = world;
        chunk.local = DVec3(d.center.x, d.center.y, d.center.z);
        chunk.radius = d.radius;
        std::copy(m_rotation, m_rotation + 9, chunk.rotation);
        if (parent.node)
        {
            chunk.parentNormalMap = parent.node->normalMap;
            chunk.parentColorMap = parent.node->colorMap;
            chunk.morph = MorphFactor(parent.distance, parent.split, splitDistance);
            chunk.quadrant = parent.quadrant;
        }
        out.push_back(std::move(chunk));
    }

    void PlanetRenderer::Select(const std::string& meshName, const Nebula::Entity& body, const FrameContext& frame, std::vector<Chunk>& out,
        const std::string& imagery, const std::string& nightImagery)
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
        mix(collider.reliefPatch.data(), collider.reliefPatch.size());
        mix(collider.reliefPatchWindow, sizeof collider.reliefPatchWindow);
        mix(&collider.reliefPatchBlend, sizeof collider.reliefPatchBlend);
        for (const Nebula::CraterFeature& c : collider.craters) { mix(c.direction, sizeof c.direction); mix(&c.radius, sizeof c.radius); }
        mix(imagery.data(), imagery.size());
        mix(nightImagery.data(), nightImagery.size());
        for (const Nebula::TerrainPad& p : collider.pads)
        {
            mix(p.direction, sizeof p.direction); mix(&p.radius, sizeof p.radius); mix(&p.blend, sizeof p.blend); mix(&p.height, sizeof p.height);
        }

        std::unique_ptr<Planet>& slot = m_planets[meshName];
        if (!slot || slot->fingerprint != h)
        {
            if (slot) m_inFlight -= std::min(m_inFlight, slot->pending.size());
            slot.reset();
            auto planet = std::make_unique<Planet>();
            planet->fingerprint = h;
            planet->collider = collider;
            planet->shape = Nebula::CraterTerrain::MakeShape(planet->collider, radius, &planet->error);
            if (!imagery.empty())
            {
                auto pyramid = std::make_shared<Nebula::ImageryPyramid>();
                std::string imageryError;
                if (pyramid->Open(imagery, &imageryError)) planet->imagery = std::move(pyramid);
                else planet->error = imageryError;
            }
            if (!nightImagery.empty() && planet->imagery)
            {
                auto pyramid = std::make_shared<Nebula::ImageryPyramid>();
                std::string nightError;
                if (pyramid->Open(nightImagery, &nightError)) planet->night = std::move(pyramid);
                else planet->error = nightError;
            }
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
                if (!n->data->colorPixels.empty())
                {
                    Nebula::TextureDescription cd;
                    cd.width = cd.height = uint32_t(n->data->colorTexels);
                    cd.format = m_renderer->SupportsCompute() ? Nebula::TextureFormat::BC7_SRGB : Nebula::TextureFormat::RGBA8_SRGB;
                    cd.pixels = std::move(n->data->colorPixels);
                    cd.generateMips = true;
                    cd.clampToEdge = true;
                    cd.debugName = "Planet chunk imagery";
                    n->colorMap = m_renderer->CreateTexture(cd);
                }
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
        Nebula::RotationMatrix(body.transform, m_rotation);
        const size_t before = out.size();
        for (auto& root : planet.roots) Visit(planet, *root, frame, center, ParentInfo{}, out);
        for (size_t i = before; i < out.size(); ++i) out[i].nightInAlpha = planet.night != nullptr;
        StartRequests();   // istekler yalnız bu gezegenin düğümlerine işaret eder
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
