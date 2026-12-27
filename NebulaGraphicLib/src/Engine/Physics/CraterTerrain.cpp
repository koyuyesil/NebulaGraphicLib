#include "CraterTerrain.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Nebula
{
    namespace CraterTerrain
    {
        namespace
        {
            double Dot(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
            double Length(const double* a) { return std::sqrt(Dot(a, a)); }

            // Teğet düzlem tabanı: u'ya dik iki birim vektör (Frisvad 2012 yerine basit eksen seçimi; u birim).
            void TangentBasis(const double u[3], double e1[3], double e2[3])
            {
                const double a[3] = { std::fabs(u[0]) < 0.6 ? 1.0 : 0.0, std::fabs(u[0]) < 0.6 ? 0.0 : 1.0, 0.0 };
                e1[0] = a[1] * u[2] - a[2] * u[1];
                e1[1] = a[2] * u[0] - a[0] * u[2];
                e1[2] = a[0] * u[1] - a[1] * u[0];
                const double l = Length(e1);
                for (int k = 0; k < 3; ++k) e1[k] /= l;
                e2[0] = u[1] * e1[2] - u[2] * e1[1];
                e2[1] = u[2] * e1[0] - u[0] * e1[2];
                e2[2] = u[0] * e1[1] - u[1] * e1[0];
            }

            // Kübik yumuşak minimum (Quílez): m − k w³/6, w = max(k − |a − b|, 0)/k. C² süreklidir.
            double SmoothMin(double a, double b, double da, double db, double k, double& slope)
            {
                const bool aMin = a < b;
                const double m = aMin ? a : b, dm = aMin ? da : db, dOther = aMin ? db : da;
                const double w = std::max(k - std::fabs(a - b), 0.0) / k;
                slope = dm + 0.5 * w * w * (dOther - dm);
                return m - k * w * w * w / 6.0;
            }
        }

        double Profile(double x, double* slope)
        {
            if (slope) *slope = 0.0;
            if (x >= Reach) return 0.0;
            // İç çanak (parabol) ve dış örtü; x < 0,5'te dış eğri çok büyüktür, minimum parabolün kendisidir.
            const double inner = FloorHeight + (RimHeight - FloorHeight) * x * x;
            const double innerSlope = 2.0 * (RimHeight - FloorHeight) * x;
            if (x < 0.5)
            {
                if (slope) *slope = innerSlope;
                return inner;
            }
            constexpr double Scale = RimHeight * 27.0 / 24.0;
            const double x3 = x * x * x;
            const double outer = Scale * (1.0 / x3 - 1.0 / 27.0 + (x - 3.0) / 27.0);
            const double outerSlope = Scale * (-3.0 / (x3 * x) + 1.0 / 27.0);
            double s = 0.0;
            const double h = SmoothMin(inner, outer, innerSlope, outerSlope, RimRounding, s);
            if (slope) *slope = s;
            return h;
        }

        Shape MakeShape(const std::vector<CraterFeature>& craters, double radius)
        {
            Shape shape;
            shape.craters = &craters;
            shape.radius = radius;
            if (craters.empty() || radius <= 0.0) return shape;
            // Şekil her fizik adımında yeniden kurulur (kare içinde düzenlenebilir), sınırlar ise yalnız kraterlere bağlıdır.
            // O(n²) hesap içerik değişmedikçe yinelenmez: önbellek kaydı kraterlerin tamamıyla karşılaştırılır (işaretçiye
            // güvenilmez), sonuç bit düzeyinde aynıdır. İş parçacığı başına ayrı olduğundan kilit gerekmez.
            struct Bounds { std::vector<CraterFeature> craters; double radius = 0.0, maxHeight = 0.0, minHeight = 0.0, maxReach = 0.0; };
            thread_local std::array<Bounds, 4> cache;
            thread_local size_t nextSlot = 0;
            const auto same = [](const CraterFeature& x, const CraterFeature& y) {
                return x.radius == y.radius && x.direction[0] == y.direction[0] && x.direction[1] == y.direction[1] && x.direction[2] == y.direction[2];
            };
            for (const Bounds& b : cache)
                if (b.radius == radius && b.craters.size() == craters.size() && std::equal(craters.begin(), craters.end(), b.craters.begin(), same))
                {
                    shape.maxHeight = b.maxHeight;
                    shape.minHeight = b.minHeight;
                    shape.maxReach = b.maxReach;
                    return shape;
                }
            // Bir noktadaki yükseklik, etki bölgesi o noktayı içeren kraterlerin toplamıdır; bu kraterlerin hepsi, etki
            // bölgesi noktayı içeren herhangi birinin bölgesiyle kesişir. Böylece sınırlar O(n²) ile kesin üst/alt sınırdır.
            const size_t n = craters.size();
            for (size_t i = 0; i < n; ++i)
            {
                const CraterFeature& ci = craters[i];
                double hi = 0.0, lo = 0.0;
                for (size_t j = 0; j < n; ++j)
                {
                    const CraterFeature& cj = craters[j];
                    const double angle = (Reach * (ci.radius + cj.radius)) / radius;
                    const double cosine = Dot(ci.direction, cj.direction);
                    if (angle < 3.14159265358979323846 && cosine < std::cos(angle)) continue;
                    hi += RimHeight * cj.radius;
                    lo += FloorHeight * cj.radius;
                }
                shape.maxHeight = std::max(shape.maxHeight, hi);
                shape.minHeight = std::min(shape.minHeight, lo);
                shape.maxReach = std::max(shape.maxReach, Reach * ci.radius);
            }
            cache[nextSlot] = { craters, radius, shape.maxHeight, shape.minHeight, shape.maxReach };
            nextSlot = (nextSlot + 1) % cache.size();
            return shape;
        }

        Shape MakeShape(const ColliderComponent& collider, double radius, std::string* error)
        {
            Shape shape = MakeShape(collider.craters, radius);
            if (!collider.pads.empty())
            {
                shape.pads = &collider.pads;
                for (const TerrainPad& p : collider.pads)
                {
                    shape.maxHeight = std::max(shape.maxHeight, p.height);
                    shape.minHeight = std::min(shape.minHeight, p.height);
                }
            }
            if (collider.reliefMap.empty() || radius <= 0.0) return shape;
            shape.relief = ReliefMap::Get(collider.reliefMap, collider.reliefBase, collider.reliefScale, error);
            if (!shape.relief) return shape;
            std::copy(collider.reliefFrame, collider.reliefFrame + 9, shape.frame);
            double highest = shape.relief->MaxRadius(), lowest = shape.relief->MinRadius();
            shape.patch = ReliefPatch::Get(collider.reliefPatch, collider.reliefBase, collider.reliefScale, collider.reliefPatchWindow,
                collider.reliefPatchBlend, error);
            if (shape.patch)   // karışım iki yarıçapın arasındadır
            {
                highest = std::max(highest, shape.patch->MaxRadius());
                lowest = std::min(lowest, shape.patch->MinRadius());
            }
            // Toplam yükseklik iki katmanın toplamıdır: sınırlar da toplanır (üst/alt sınır, kesin).
            shape.maxHeight += std::max(highest - radius, 0.0);
            shape.minHeight += std::min(lowest - radius, 0.0);
            return shape;
        }

        void SetOrientation(Shape& shape, const double bodyToWorld[9])
        {
            bool identity = true;
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c)
                {
                    shape.orientation[r * 3 + c] = bodyToWorld[c * 3 + r];   // dünya → yerel = devriği
                    if (std::fabs(bodyToWorld[r * 3 + c] - (r == c ? 1.0 : 0.0)) > 1e-15) identity = false;
                }
            shape.oriented = !identity;
        }

        double HeightLocal(const Shape& shape, const double u[3], double grad[3]);

        double Height(const Shape& shape, const double u[3], double grad[3])
        {
            if (!shape.oriented) return HeightLocal(shape, u, grad);
            // Yerel eksende hesapla, eğimi dünya eksenine geri döndür (dik matris: ters = devrik).
            const double* M = shape.orientation;
            const double ul[3] = { M[0] * u[0] + M[1] * u[1] + M[2] * u[2], M[3] * u[0] + M[4] * u[1] + M[5] * u[2],
                M[6] * u[0] + M[7] * u[1] + M[8] * u[2] };
            double gl[3];
            const double h = HeightLocal(shape, ul, grad ? gl : nullptr);
            if (grad)
                for (int k = 0; k < 3; ++k) grad[k] = M[k] * gl[0] + M[3 + k] * gl[1] + M[6 + k] * gl[2];
            return h;
        }

        double HeightLocal(const Shape& shape, const double u[3], double grad[3])
        {
            if (grad) grad[0] = grad[1] = grad[2] = 0.0;
            if (!shape.Valid()) return 0.0;
            const double R = shape.radius;
            double h = 0.0;
            if (shape.relief)
            {
                // Gövde çerçevesine: b = F u. Enlem φ, boylam λ; eğim teğet tabanda: (∂r/∂φ e_φ + ∂r/∂λ / cos φ e_λ) / R
                // (birim yay uzunluğu R dθ başına), yerel çerçeveye Fᵀ ile döner.
                const double* F = shape.frame;
                const double b[3] = { F[0] * u[0] + F[1] * u[1] + F[2] * u[2], F[3] * u[0] + F[4] * u[1] + F[5] * u[2],
                    F[6] * u[0] + F[7] * u[1] + F[8] * u[2] };
                double dLat = 0.0, dLon = 0.0;
                double surface = shape.relief->Radius(b, grad ? &dLat : nullptr, grad ? &dLon : nullptr);
                if (shape.patch) shape.patch->Apply(b, surface, grad ? &dLat : nullptr, grad ? &dLon : nullptr);
                h += surface - R;
                if (grad)
                {
                    const double rho = std::sqrt(b[0] * b[0] + b[1] * b[1]);   // cos φ
                    const double cl = rho > 1e-12 ? b[0] / rho : 1.0, sl = rho > 1e-12 ? b[1] / rho : 0.0;
                    const double north[3] = { -b[2] * cl, -b[2] * sl, rho }, east[3] = { -sl, cl, 0.0 };
                    const double gl = rho > 1e-6 ? dLon / rho : 0.0;
                    double gb[3];
                    for (int k = 0; k < 3; ++k) gb[k] = (dLat * north[k] + gl * east[k]) / R;
                    for (int k = 0; k < 3; ++k) grad[k] += F[k] * gb[0] + F[3 + k] * gb[1] + F[6 + k] * gb[2];
                }
            }
            if (shape.craters)
            for (const CraterFeature& c : *shape.craters)
            {
                // Kiriş |u − c| ≤ açı: kiriş etki açısını aşıyorsa açı da aşar (hızlı eleme).
                const double reachAngle = Reach * c.radius / R;
                const double dx = u[0] - c.direction[0], dy = u[1] - c.direction[1], dz = u[2] - c.direction[2];
                if (dx * dx + dy * dy + dz * dz >= reachAngle * reachAngle) continue;
                // Açı θ = atan2(|u × c|, u·c) (küçük açılarda acos'tan duyarlı).
                const double* cd = c.direction;
                const double cx = u[1] * cd[2] - u[2] * cd[1], cy = u[2] * cd[0] - u[0] * cd[2], cz = u[0] * cd[1] - u[1] * cd[0];
                const double sinTheta = std::sqrt(cx * cx + cy * cy + cz * cz);
                const double cosTheta = Dot(u, cd);
                const double theta = std::atan2(sinTheta, cosTheta);
                const double x = R * theta / c.radius;
                double slope = 0.0;
                h += c.radius * Profile(x, grad ? &slope : nullptr);
                if (grad && slope != 0.0 && sinTheta > 1e-300)
                {
                    // ∂h/∂s = f'(x) (h = Rc f, s = Rc x); artan s yönü teğette (u·c) u − c, boyu sin θ.
                    const double scale = slope / sinTheta;
                    for (int k = 0; k < 3; ++k) grad[k] += scale * (cosTheta * u[k] - cd[k]);
                }
            }
            if (shape.pads)
            for (const TerrainPad& p : *shape.pads)
            {
                const double* pd = p.direction;
                const double cx = u[1] * pd[2] - u[2] * pd[1], cy = u[2] * pd[0] - u[0] * pd[2], cz = u[0] * pd[1] - u[1] * pd[0];
                const double sinTheta = std::sqrt(cx * cx + cy * cy + cz * cz);
                const double cosTheta = Dot(u, pd);
                const double s = R * std::atan2(sinTheta, cosTheta);
                if (s >= p.radius + p.blend) continue;
                double w = 1.0, dw = 0.0;
                if (s > p.radius && p.blend > 0.0)
                {
                    const double t = (s - p.radius) / p.blend;
                    w = 1.0 - t * t * (3.0 - 2.0 * t);
                    dw = -6.0 * t * (1.0 - t) / p.blend;
                }
                const double diff = p.height - h;
                if (grad)
                {
                    const double scale = sinTheta > 1e-300 ? diff * dw / sinTheta : 0.0;
                    for (int k = 0; k < 3; ++k) grad[k] = (1.0 - w) * grad[k] + scale * (cosTheta * u[k] - pd[k]);
                }
                h += w * diff;
            }
            return h;
        }

        void SurfaceNormal(const Shape& shape, const double u[3], double h, const double grad[3], double n[3])
        {
            // q(u) = (R + h) u; teğet t_e = (R + h) e + R (g·e) u  →  normal ∝ (R + h) u − R g.
            const double R = shape.radius;
            for (int k = 0; k < 3; ++k) n[k] = (R + h) * u[k] - R * grad[k];
            const double l = Length(n);
            for (int k = 0; k < 3; ++k) n[k] /= l;
        }

        double SignedDistance(const Shape& shape, const double p[3], double n[3], double q[3], double farFrom, bool* exact)
        {
            const double R = shape.radius;
            const double r = Length(p);
            if (exact) *exact = true;
            if (r <= 0.0)
            {
                n[0] = 0.0; n[1] = 1.0; n[2] = 0.0;
                if (q) { q[0] = 0.0; q[1] = R; q[2] = 0.0; }
                return -R;
            }
            double u[3] = { p[0] / r, p[1] / r, p[2] / r };
            if (!shape.Valid())
            {
                for (int k = 0; k < 3; ++k) { n[k] = u[k]; if (q) q[k] = R * u[k]; }
                return r - R;
            }
            const double lowerBound = r - (R + shape.maxHeight);
            if (farFrom >= 0.0 && lowerBound > farFrom)
            {
                for (int k = 0; k < 3; ++k) { n[k] = u[k]; if (q) q[k] = (R + shape.maxHeight) * u[k]; }
                if (exact) *exact = false;
                return lowerBound;
            }

            // Gauss-Newton: artık r(u) = q(u) − p, değişkenler teğet düzlemdeki iki açı.
            // İptalsiz biçim: p = ρ p̂ için r = (R − ρ + h) p̂ + (R + h)(u − p̂). R ölçeğindeki (10⁶ m) sayıların farkı
            // alınmaz; maliyet ve artık metre altı duyarlıkla hesaplanır (aksi halde geri izleme 10⁻⁹ m² gürültüde durur).
            const double pu[3] = { u[0], u[1], u[2] };
            const double radialOffset = R - r;
            auto residual = [&](const double* uu, double hh, double res[3]) {
                for (int k = 0; k < 3; ++k) res[k] = (radialOffset + hh) * pu[k] + (R + hh) * (uu[k] - pu[k]);
            };
            auto cost = [&](const double* uu, double hh) {
                double res[3];
                residual(uu, hh, res);
                return Dot(res, res);
            };
            // φ(δ) = |r(normalize(u + δ₁e₁ + δ₂e₂))|² için eğim F = Jᵀr (kesin, analitik J) ve Hessiyen (F'nin merkezi farkı).
            // Gauss-Newton yalnız JᵀJ kullanır; keskin dışbükey sırtta (eğrilik yarıçapı ≪ uzaklık) adımı onlarca kat büyük
            // çıkar ve yakınsama yavaşlar. Tam Newton (Nocedal & Wright §3.3) artık-eğrilik terimini içerir: ikinci
            // dereceden yakınsar; Hessiyen pozitif tanımlı değilse Gauss-Newton adımına dönülür. Adım, maliyet ya da
            // durağanlık artığı |F| azalınca kabul edilir (çözüme yakın maliyet farkı yuvarlama düzeyindedir).
            // Aramanın bütün örnekleri birkaç metrelik bir bölgededir; her örnekte bütün kraterleri taramak yerine bölgeyi
            // etkileyebilecekler bir kez süzülür. Kiriş uzaklığı üçgen eşitsizliğini sağlar: |u − u₀| ≤ m ve |u − c| < etki ise
            // |u₀ − c| < etki + m. Süzgeç yalnız etkisiz kraterleri atar ve sırayı korur: toplam bit düzeyinde aynıdır.
            // Örnek bölgeden çıkarsa süzgeç o nokta çevresinde yeniden kurulur.
            thread_local std::vector<CraterFeature> nearby;
            Shape local = shape;
            double regionCenter[3] = { 0.0, 0.0, 0.0 };
            const double margin = 100.0 / R;   // rad: 100 m yay
            const bool filtered = shape.craters && shape.craters->size() > 8;
            const auto heightAt = [&](const double uu[3], double gradient[3]) {
                if (!filtered) return Height(shape, uu, gradient);
                const double dx = uu[0] - regionCenter[0], dy = uu[1] - regionCenter[1], dz = uu[2] - regionCenter[2];
                if (local.craters != &nearby || dx * dx + dy * dy + dz * dz > margin * margin)
                {
                    const double* M = shape.orientation;
                    double c0[3] = { uu[0], uu[1], uu[2] };
                    if (shape.oriented)
                        for (int row = 0; row < 3; ++row) c0[row] = M[row * 3] * uu[0] + M[row * 3 + 1] * uu[1] + M[row * 3 + 2] * uu[2];
                    nearby.clear();
                    for (const CraterFeature& c : *shape.craters)
                    {
                        // 1 + 1e-9: yuvarlama payı (sınırdaki krater elenmez, HeightLocal kesin denetimi yapar).
                        const double limit = (Reach * c.radius / R + margin) * (1.0 + 1e-9);
                        const double x = c0[0] - c.direction[0], y = c0[1] - c.direction[1], z = c0[2] - c.direction[2];
                        if (x * x + y * y + z * z <= limit * limit) nearby.push_back(c);
                    }
                    // Boş liste "krater yok" demektir ve topoğrafyasız şekilde tesviye bölgelerini de kapatır (Shape::Valid).
                    if (nearby.empty()) nearby.push_back(shape.craters->front());
                    local.craters = &nearby;
                    std::copy(uu, uu + 3, regionCenter);
                }
                return Height(local, uu, gradient);
            };
            double grad[3];
            double h = heightAt( u, grad);
            // gradientAt: δ noktasındaki φ eğimi (u0, e1, e2 sabit); hh, uu çıktıları o noktadaki yükseklik ve yön.
            auto gradientAt = [&](const double u0[3], const double e1[3], const double e2[3], double d1, double d2,
                double F[2], double& hh, double uu[3], double gg[3], double JtJ[3]) {
                double v[3];
                for (int k = 0; k < 3; ++k) v[k] = u0[k] + d1 * e1[k] + d2 * e2[k];
                const double l = Length(v);
                for (int k = 0; k < 3; ++k) uu[k] = v[k] / l;
                hh = heightAt( uu, gg);
                double res[3];
                residual(uu, hh, res);
                double J[2][3];
                const double* e[2] = { e1, e2 };
                for (int c = 0; c < 2; ++c)
                {
                    const double eu = Dot(e[c], uu);
                    double t[3];
                    for (int k = 0; k < 3; ++k) t[k] = (e[c][k] - eu * uu[k]) / l;   // d normalize(v) / dδ
                    const double gt = Dot(gg, t);
                    for (int k = 0; k < 3; ++k) J[c][k] = (R + hh) * t[k] + R * gt * uu[k];
                    F[c] = Dot(J[c], res);
                }
                if (JtJ) { JtJ[0] = Dot(J[0], J[0]); JtJ[1] = Dot(J[0], J[1]); JtJ[2] = Dot(J[1], J[1]); }
            };
            const double fdStep = std::max(1e-3 / R, 1e-12);   // rad: ~1 mm (Hessiyenin değiştiği ölçekten çok küçük)
            double f = cost(u, h);
            // Duyarlık tabanı: birim u'nun gösterim hatası (~1 ulp) yüzey noktasını R·ε kadar kaydırır. Maliyet bu kadar
            // gürültülüdür; durağanlık (teğet artık) en iyi ~R·ε'a iner (Ay'da ~10⁻¹⁰ m).
            const double positionNoise = 4.0 * 2.220446049250313e-16 * R;
            for (int iteration = 0; iteration < 60; ++iteration)
            {
                double e1[3], e2[3];
                TangentBasis(u, e1, e2);
                double F[2], JtJ[3], uu[3], gg[3], hh = 0.0;
                gradientAt(u, e1, e2, 0.0, 0.0, F, hh, uu, gg, JtJ);
                const double fNorm = std::sqrt(F[0] * F[0] + F[1] * F[1]);
                // Durağanlık: teğet artık |F| / R, gösterim duyarlığına inince dur.
                if (fNorm <= R * (positionNoise + 1e-13 * std::sqrt(f) + 1e-14)) break;
                double Fp[2], Fm[2], H[2][2];
                for (int c = 0; c < 2; ++c)
                {
                    gradientAt(u, e1, e2, c == 0 ? fdStep : 0.0, c == 1 ? fdStep : 0.0, Fp, hh, uu, gg, nullptr);
                    gradientAt(u, e1, e2, c == 0 ? -fdStep : 0.0, c == 1 ? -fdStep : 0.0, Fm, hh, uu, gg, nullptr);
                    H[0][c] = (Fp[0] - Fm[0]) / (2.0 * fdStep);
                    H[1][c] = (Fp[1] - Fm[1]) / (2.0 * fdStep);
                }
                const double h12 = 0.5 * (H[0][1] + H[1][0]);
                double a11 = H[0][0], a12 = h12, a22 = H[1][1];
                if (!(a11 > 0.0 && a11 * a22 - a12 * a12 > 0.0)) { a11 = JtJ[0]; a12 = JtJ[1]; a22 = JtJ[2]; } // Gauss-Newton
                const double det = a11 * a22 - a12 * a12;
                if (!(det > 0.0)) break;
                double d1 = -(a22 * F[0] - a12 * F[1]) / det, d2 = -(a11 * F[1] - a12 * F[0]) / det;
                bool improved = false;
                double un[3], gn[3], hn = 0.0, fn = f;
                for (int halving = 0; halving < 40; ++halving)
                {
                    double Fn[2];
                    gradientAt(u, e1, e2, d1, d2, Fn, hn, un, gn, nullptr);
                    fn = cost(un, hn);
                    const double costNoise = 4.0 * positionNoise * (std::sqrt(f) + positionNoise);
                    if (fn < f || (fn <= f + costNoise && std::sqrt(Fn[0] * Fn[0] + Fn[1] * Fn[1]) < fNorm)) { improved = true; break; }
                    d1 *= 0.5; d2 *= 0.5;
                }
                if (!improved) break;
                for (int k = 0; k < 3; ++k) { u[k] = un[k]; grad[k] = gn[k]; }
                h = hn;
                f = fn;
            }
            SurfaceNormal(shape, u, h, grad, n);
            double res[3];
            residual(u, h, res);
            if (q) for (int k = 0; k < 3; ++k) q[k] = p[k] + res[k];
            return -Dot(res, n);
        }

        bool Raycast(const Shape& shape, const double origin[3], const double dir[3], double maxDistance, double& t)
        {
            const double R = shape.radius;
            const double bound = R + shape.maxHeight;
            // Sınır küresine giriş: |o + t d|² = bound²
            const double b = Dot(origin, dir);
            const double c = Dot(origin, origin) - bound * bound;
            double t0 = 0.0;
            if (c > 0.0)
            {
                if (b > 0.0) return false;
                const double disc = b * b - c;
                if (disc < 0.0) return false;
                t0 = -b - std::sqrt(disc);
                if (t0 > maxDistance) return false;
            }
            double n[3];
            double p[3] = { origin[0] + t0 * dir[0], origin[1] + t0 * dir[1], origin[2] + t0 * dir[2] };
            if (t0 == 0.0 && SignedDistance(shape, p, n) < 0.0) return false; // başlangıç yüzeyin içinde
            t = t0;
            const double epsilon = 1e-6 * std::max(1.0, shape.maxReach * 1e-3);
            for (int iteration = 0; iteration < 1000 && t <= maxDistance; ++iteration)
            {
                for (int k = 0; k < 3; ++k) p[k] = origin[k] + t * dir[k];
                // Sınır küresinin dışında alt sınır |p| − (R + hmax) yeterlidir (güvenli adım); içeride kesin uzaklık.
                bool exact = true;
                const double D = SignedDistance(shape, p, n, nullptr, 0.0, &exact);
                if (exact && D < epsilon) return true;
                // Sınır küresinden dışarı çıkıyorsa kesişim yok.
                if (Dot(p, p) > bound * bound * (1.0 + 1e-12) && Dot(p, dir) > 0.0) return false;
                t += exact ? D : std::max(D, epsilon);
            }
            return false;
        }
    }
}
